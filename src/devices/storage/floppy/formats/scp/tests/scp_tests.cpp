// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

namespace {

std::vector<std::uint8_t> make_scp_track(int start_track, int end_track, int head_mode, int revolutions) {
  std::vector<std::uint8_t> image(52, 0);
  image[0] = 'S';
  image[1] = 'C';
  image[2] = 'P';
  image[0x05] = static_cast<std::uint8_t>(revolutions);
  image[0x06] = static_cast<std::uint8_t>(start_track);
  image[0x07] = static_cast<std::uint8_t>(end_track);
  image[0x0A] = static_cast<std::uint8_t>(head_mode);
  image[0x10] = 16; // track 0's header starts at byte 16
  image[16] = 'T';
  image[17] = 'R';
  image[18] = 'K';

  // Two revolutions are available; each has four flux intervals of 2,000 ns.
  for (int rev = 0; rev < revolutions; ++rev) {
    const std::size_t triplet = 20 + static_cast<std::size_t>(rev) * 12;
    image[triplet + 4] = 4;
    image[triplet + 8] = 28; // the flux data begins 28 bytes from the track header
  }
  // Resolution byte 0 means 25 ns ticks. 80 ticks is 2,000 ns.
  for (std::size_t at = 44; at < image.size(); at += 2) {
    image[at] = 0;
    image[at + 1] = 80;
  }
  return image;
}

} // namespace

TEST_CASE("SCP: an enormous revolution count does not reserve the file", "[scp][malformed]") {
  std::vector<std::uint8_t> image(44, 0);
  image[0] = 'S';
  image[1] = 'C';
  image[2] = 'P';
  image[0x05] = 1;
  image[0x06] = 0;
  image[0x07] = 0;
  image[0x10] = 16;
  image[16] = 'T';
  image[17] = 'R';
  image[18] = 'K';
  // Triplet: index time, a 0xffffffff flux count, and a zero data offset.
  for (std::size_t i = 20; i + 12 <= image.size(); i += 12) {
    image[i + 4] = 0xFF;
    image[i + 5] = 0xFF;
    image[i + 6] = 0xFF;
    image[i + 7] = 0xFF;
  }
  CHECK_NOTHROW(flux_from_scp(image));
}

TEST_CASE("SCP: the signature and flags describe a readable image", "[scp][header]") {
  CHECK_FALSE(is_scp(std::vector<std::uint8_t>{'S', 'C'}));
  CHECK(is_scp(make_scp_track(0, 0, 0, 1)));

  auto extended = make_scp_track(0, 0, 0, 1);
  extended[0x08] = 0x40;
  CHECK_THROWS_AS(flux_from_scp(extended), DiskFormatError);
}

TEST_CASE("SCP: a written track survives a savestate restore into a second disk", "[scp][state]") {
  const auto disk_image = make_scp_track(0, 0, 0, 1);
  FluxDisk original = flux_from_scp(disk_image);

  MfmTrackWriter writer;
  writer.write_byte(0xA5);
  original.write_track(0, 0, writer.build());

  std::vector<std::byte> state;
  auto out = emu::StateArchive::writer(state);
  original.sync_writes(out);

  FluxDisk restored = flux_from_scp(disk_image);
  auto in = emu::StateArchive::reader(state);
  restored.sync_writes(in);

  const auto track = restored.track(0, 0);
  REQUIRE(track != nullptr);
  CHECK(track->cell_count() == 16);
  CHECK(track->packed_cells() == writer.build()->packed_cells());
  CHECK(track->weak_mask() == writer.build()->weak_mask());
}

} // namespace vitrine::devices
