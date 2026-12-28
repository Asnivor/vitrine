// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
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

namespace vitrine::devices {
namespace {

void check_scp_read(std::span<const std::uint8_t> image) {
  try {
    (void)flux_from_scp(image);
  } catch (const DiskFormatError&) {
  } catch (const std::bad_alloc&) {
    FAIL("SCP damage allocated without limit");
  } catch (const std::length_error&) {
    FAIL("SCP damage threw std::length_error");
  } catch (const std::out_of_range&) {
    FAIL("SCP damage threw std::out_of_range");
  } catch (const std::runtime_error&) {
    FAIL("SCP damage threw a runtime exception other than DiskFormatError");
  } catch (...) {
    FAIL("SCP damage threw an unrecognised exception");
  }
}

} // namespace

TEST_CASE("SCP prefixes and header bytes are refused or usable", "[scp][damage]") {
  const auto image = make_scp_track(0, 0, 0, 1);
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    if (length < image.size()) {
      check_scp_read(std::span<const std::uint8_t>(image.data(), length));
    }
  }
  for (const std::size_t length : {4u, 5u, 6u, 8u, 16u, 16u + 4u}) {
    CAPTURE(length);
    check_scp_read(std::span<const std::uint8_t>(image.data(), length));
  }
  CHECK_FALSE(is_scp(std::vector<std::uint8_t>{}));
}

TEST_CASE("SCP revolution counts and flux counts stay bounded", "[scp][damage]") {
  for (const std::uint8_t revolutions : {std::uint8_t{0}, std::uint8_t{1}}) {
    auto image = make_scp_track(0, 0, 0, revolutions);
    check_scp_read(image);
  }
  auto maximum = make_scp_track(0, 0, 0, 1);
  maximum[0x05] = 0xFF;
  check_scp_read(maximum);

  auto image = make_scp_track(0, 0, 0, 1);
  for (const std::uint32_t count : {std::uint32_t{0}, std::uint32_t{0xFFFFFFFF}}) {
    image[24] = static_cast<std::uint8_t>(count);
    image[25] = static_cast<std::uint8_t>(count >> 8);
    image[26] = static_cast<std::uint8_t>(count >> 16);
    image[27] = static_cast<std::uint8_t>(count >> 24);
    check_scp_read(image);
  }
}

TEST_CASE("SCP track ranges and offsets never point beyond a block", "[scp][damage]") {
  for (const std::uint8_t start_track : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    for (const std::uint8_t end_track : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
      auto image = make_scp_track(start_track, end_track, 0, 1);
      check_scp_read(image);
    }
  }

  for (const std::uint32_t offset :
       {std::uint32_t{0}, std::uint32_t{4}, std::uint32_t{16}, std::uint32_t{28}, std::uint32_t{0xFFFFFFFF}}) {
    auto image = make_scp_track(0, 0, 0, 1);
    image[28] = static_cast<std::uint8_t>(offset);
    image[29] = static_cast<std::uint8_t>(offset >> 8);
    image[30] = static_cast<std::uint8_t>(offset >> 16);
    image[31] = static_cast<std::uint8_t>(offset >> 24);
    check_scp_read(image);
  }
}

TEST_CASE("SCP missing track blocks and cut data are contained", "[scp][damage]") {
  auto image = make_scp_track(0, 0, 0, 1);
  for (const std::size_t length : {16u, 19u, 20u, 31u, 43u, 44u, 51u}) {
    CAPTURE(length);
    check_scp_read(std::span<const std::uint8_t>(image.data(), length));
  }
  for (const std::size_t pointer : {0u, 16u, 20u, 0xFFFFFFFFu}) {
    auto cut = make_scp_track(0, 0, 0, 1);
    cut[16] = 'T';
    cut[17] = 'R';
    cut[18] = 'K';
    const std::uint32_t value = static_cast<std::uint32_t>(pointer);
    cut[16] = static_cast<std::uint8_t>(value);
    check_scp_read(cut);
  }
}

TEST_CASE("Empty, all zero and all FF SCP files are contained", "[scp][damage]") {
  check_scp_read({});
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(is_scp(image));
    check_scp_read(image);
  }
}

} // namespace vitrine::devices
