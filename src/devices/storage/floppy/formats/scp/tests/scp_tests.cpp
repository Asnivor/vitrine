// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

std::vector<std::uint8_t> make_scp_revolutions(const std::vector<std::shared_ptr<const MfmTrack>>& tracks) {
  std::vector<std::vector<std::uint8_t>> flux;
  std::size_t flux_size = 0;
  for (const auto& track : tracks) {
    std::vector<std::uint8_t> intervals;
    int prev = -1;
    for (int i = 0; i < track->cell_count(); ++i) {
      if (!track->cell(i)) {
        continue;
      }
      const auto ticks = static_cast<std::uint32_t>((i - prev) * 2000 / 25);
      prev = i;
      intervals.push_back(static_cast<std::uint8_t>(ticks >> 8));
      intervals.push_back(static_cast<std::uint8_t>(ticks));
    }
    flux_size += intervals.size();
    flux.push_back(std::move(intervals));
  }

  constexpr std::size_t kTrackHeader = 16;
  const std::size_t tdh = 0x10 + 168 * 4;
  std::vector<std::uint8_t> image(tdh + kTrackHeader + flux_size, 0);
  image[0] = 'S';
  image[1] = 'C';
  image[2] = 'P';
  image[0x05] = static_cast<std::uint8_t>(tracks.size());
  image[0x06] = 0;
  image[0x07] = 0;
  image[0x0A] = 1;
  for (int k = 0; k < 4; ++k) {
    image[0x10 + k] = static_cast<std::uint8_t>(tdh >> (8 * k));
  }
  image[tdh] = 'T';
  image[tdh + 1] = 'R';
  image[tdh + 2] = 'K';

  std::size_t offset = kTrackHeader;
  for (std::size_t rev = 0; rev < flux.size(); ++rev) {
    const std::size_t triplet = tdh + 4 + rev * 12;
    const auto count = static_cast<std::uint32_t>(flux[rev].size() / 2);
    for (int k = 0; k < 4; ++k) {
      image[triplet + 4 + k] = static_cast<std::uint8_t>(count >> (8 * k));
      image[triplet + 8 + k] = static_cast<std::uint8_t>(offset >> (8 * k));
    }
    std::ranges::copy(flux[rev], image.begin() + static_cast<std::ptrdiff_t>(tdh + offset));
    offset += flux[rev].size();
  }
  return image;
}

std::shared_ptr<const MfmTrack> corrupt_cell(const std::shared_ptr<const MfmTrack>& track, int cell) {
  auto packed = track->packed_cells();
  packed[static_cast<std::size_t>(cell >> 3)] ^= static_cast<std::uint8_t>(1 << (cell & 7));
  return std::make_shared<const MfmTrack>(std::move(packed), track->cell_count());
}

} // namespace

TEST_CASE("Flux revolution: FM sectors choose the better revolution", "[scp][revolution][fm]") {
  std::vector<TrackSector> spoiled;
  spoiled.push_back({0, 0, 1, 2, std::vector<std::uint8_t>(256, 1)});
  spoiled.push_back({0, 0, 2, 2, std::vector<std::uint8_t>(256, 2)});
  spoiled[0].data_crc_error = true;
  const auto first = fm_format::build_standard_track(spoiled);

  std::vector<TrackSector> clean;
  clean.push_back({0, 0, 1, 2, std::vector<std::uint8_t>(256, 1)});
  clean.push_back({0, 0, 2, 2, std::vector<std::uint8_t>(256, 2)});
  const auto second = fm_format::build_standard_track(clean);

  const std::vector<std::shared_ptr<const MfmTrack>> revolutions{first, second};
  CHECK(best_revolution(revolutions) == 1);

  const auto disk = load_disk_image(make_scp_revolutions(revolutions));
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  WeakBitRng rng;
  int good = 0;
  for (const auto& loc : fm_format::decode_sector_locations(*track, rng)) {
    good += loc.sector.id_crc_ok && loc.sector.data_crc_ok ? 1 : 0;
  }
  CHECK(good == 2);
}

TEST_CASE("Flux revolution: Amiga sectors choose the better revolution", "[scp][revolution][amiga]") {
  std::vector<std::uint8_t> data(amiga_format::kSectorBytes * 11);
  const auto clean = amiga_format::build_track(0, 0, data);
  const auto spoiled = corrupt_cell(clean, amiga_format::kHeaderCells + 17); // a data cell: a clock is ignored

  const std::vector<std::shared_ptr<const MfmTrack>> revolutions{spoiled, clean};
  CHECK(best_revolution(revolutions) == 1);

  const auto disk = load_disk_image(make_scp_revolutions(revolutions));
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  int good = 0;
  for (const auto& loc : amiga_format::decode_sector_locations(*track)) {
    good += loc.sector.id_crc_ok && loc.sector.data_crc_ok ? 1 : 0;
  }
  CHECK(good == 11);
}

TEST_CASE("Flux revolution: MFM keeps equal-tie and no-sector behaviour", "[scp][revolution][mfm]") {
  std::vector<TrackSector> sectors;
  for (int i = 0; i < 9; ++i) {
    TrackSector sector;
    sector.c = 0;
    sector.r = static_cast<std::uint8_t>(i + 1);
    sector.n = 2;
    sector.data.resize(512);
    sectors.push_back(std::move(sector));
  }
  sectors[0].data_crc_error = true;
  const auto first = mfm_format::build_standard_track(sectors);
  sectors[0].data_crc_error = false;
  const auto second = mfm_format::build_standard_track(sectors);

  const std::vector<std::shared_ptr<const MfmTrack>> mfm_revolutions{first, second};
  CHECK(best_revolution(mfm_revolutions) == 1);
  CHECK(best_revolution(std::span<const std::shared_ptr<const MfmTrack>>{mfm_revolutions.data(), 1}) == 0);

  sectors[0].data_crc_error = false;
  const auto equal = mfm_format::build_standard_track(sectors);
  const std::vector<std::shared_ptr<const MfmTrack>> equal_revolutions{equal, equal};
  CHECK(best_revolution(equal_revolutions) == 0);

  const std::vector<std::uint8_t> empty_cells(100);
  const auto unknown_first = std::make_shared<const MfmTrack>(empty_cells, 800);
  const auto unknown_second = std::make_shared<const MfmTrack>(empty_cells, 800);
  const std::vector<std::shared_ptr<const MfmTrack>> unknown_revolutions{unknown_first, unknown_second};
  CHECK(best_revolution(unknown_revolutions) == 0);
}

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
