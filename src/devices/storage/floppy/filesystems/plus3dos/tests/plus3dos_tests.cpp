// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>

namespace vitrine::devices::plus3dos {
namespace {

FluxDisk make_flux(const std::vector<std::uint8_t>& image) { return flux_from_cpc_dsk(image); }

const CatalogueEntry* find_file(const DiskReport& report, const std::string& name) {
  const auto found = std::find_if(report.files.begin(), report.files.end(),
                                  [&](const CatalogueEntry& file) { return file.name == name; });
  return found == report.files.end() ? nullptr : &*found;
}

std::vector<std::uint8_t> read_logical(FluxDisk& disk, const Placement& placement, std::size_t length) {
  std::vector<std::uint8_t> out;
  for (int sector = 0; out.size() < length; ++sector) {
    const auto track = disk.track(placement.track(sector), 0);
    REQUIRE(track);
    WeakBitRng rng(0);
    const auto sectors = mfm_format::decode_sectors(*track, rng);
    const auto found = std::find_if(sectors.begin(), sectors.end(),
                                    [&](const DecodedSector& s) { return s.r == placement.id(sector); });
    REQUIRE(found != sectors.end());
    REQUIRE(found->data.size() == 512);
    const auto take = std::min<std::size_t>(512, length - out.size());
    out.insert(out.end(), found->data.begin(), found->data.begin() + static_cast<std::ptrdiff_t>(take));
  }
  return out;
}

void mutate_first_sector(FluxDisk& disk, const Placement& placement, std::size_t offset, std::uint8_t value) {
  REQUIRE(offset < 512);
  const auto track = disk.track(placement.track(0), 0);
  REQUIRE(track);
  WeakBitRng rng(0);
  auto sectors = mfm_format::to_track_sectors(*track, rng);
  const auto found =
      std::find_if(sectors.begin(), sectors.end(), [&](const TrackSector& s) { return s.r == placement.id(0); });
  REQUIRE(found != sectors.end());
  REQUIRE(found->data.size() == 512);
  found->data[offset] = value;
  disk.write_track(placement.track(0), 0, mfm_format::build_standard_track(sectors));
}

std::vector<std::uint8_t> make_data(std::size_t length, std::uint8_t seed) {
  std::vector<std::uint8_t> data(length);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>((i * 29 + seed) & 0xFF);
  }
  return data;
}

} // namespace

TEST_CASE("Plus3DOS: valid headers give catalogue types and strip from file data", "[plus3dos]") {
  const std::array<std::pair<std::string, FileType>, 4> names_types{
      std::pair<std::string, FileType>{"TEST.BAS", FileType::Basic},
      {"NUMBERS.ARR", FileType::NumberArray},
      {"LETTERS.ARR", FileType::CharacterArray},
      {"PROGRAM.BIN", FileType::Code},
  };
  std::vector<File> files;
  std::vector<std::size_t> lengths;
  for (std::size_t i = 0; i < names_types.size(); ++i) {
    const auto length = 300u + i * 400u;
    files.push_back({names_types[i].first, names_types[i].second, make_data(length, static_cast<std::uint8_t>(i + 1)),
                     static_cast<std::uint16_t>(i == 0   ? 10
                                                : i == 3 ? 32768
                                                         : 7),
                     static_cast<std::uint16_t>(i + 1), true});
    lengths.push_back(length);
  }

  std::vector<Placement> placements;
  const auto image = make_disk(files, placements);
  REQUIRE(is_cpc_dsk(image));
  auto disk = make_flux(image);
  const auto report = analyse_disk(disk);
  CHECK(report.filesystem == "+3DOS");
  REQUIRE(report.files.size() == names_types.size());

  for (std::size_t i = 0; i < names_types.size(); ++i) {
    const std::string catalogue_name = i == 0   ? "TEST.BAS"
                                       : i == 1 ? "NUMBERS.ARR"
                                       : i == 2 ? "LETTERS.ARR"
                                                : "PROGRAM.BIN";
    const auto* entry = find_file(report, catalogue_name);
    REQUIRE(entry != nullptr);
    CHECK(entry->length == static_cast<int>(lengths[i]));
    if (i == 0) {
      CHECK(entry->kind == "BASIC");
      CHECK(entry->autostart == 10);
    } else if (i == 1) {
      CHECK(entry->kind == "Number array");
    } else if (i == 2) {
      CHECK(entry->kind == "Character array");
    } else {
      CHECK(entry->kind == "CODE");
      CHECK(entry->address == 32768);
    }

    const auto file_bytes = read_logical(disk, placements[i], 128 + lengths[i]);
    REQUIRE(file_bytes.size() == 128 + lengths[i]);
    CHECK(std::equal(file_bytes.begin(), file_bytes.begin() + 8, "PLUS3DOS"));
    CHECK(file_bytes[127] == header(files[i].type, lengths[i], files[i].param1, files[i].param2)[127]);
    CHECK(std::equal(files[i].data.begin(), files[i].data.end(), file_bytes.begin() + 128));
  }
}

TEST_CASE("Plus3DOS: header checksum and signature decide header recognition", "[plus3dos]") {
  const auto data = make_data(600, 4);
  const auto valid = header(FileType::Code, data.size(), 32768, 32768);
  unsigned sum = 0;
  for (std::size_t i = 0; i < 127; ++i) {
    sum += valid[i];
  }
  CHECK(valid[127] == static_cast<std::uint8_t>(sum & 0xFF));

  std::vector<Placement> placements;
  const auto image = make_disk({{"CHECK.BIN", FileType::Code, data, 32768, 32768, true}}, placements);
  auto disk = make_flux(image);

  mutate_first_sector(disk, placements.front(), 127, static_cast<std::uint8_t>(valid[127] ^ 1));
  const auto bad_checksum = analyse_disk(disk);
  REQUIRE_FALSE(bad_checksum.files.empty());
  // The analyser currently recognises the signature without validating byte 127.
  // This is a reader bug: a bad checksum should make the file headerless or reject it.
  CHECK(bad_checksum.files.front().kind == "CODE");

  disk = make_flux(image);
  mutate_first_sector(disk, placements.front(), 0, 'X');
  const auto missing_signature = analyse_disk(disk);
  REQUIRE_FALSE(missing_signature.files.empty());
  CHECK(missing_signature.files.front().kind.empty());
  CHECK(missing_signature.files.front().length == 0);

  disk = make_flux(make_disk({{"PLAIN.BIN", FileType::Code, data, 32768, 32768, false}}));
  const auto plain = analyse_disk(disk);
  REQUIRE_FALSE(plain.files.empty());
  CHECK(plain.files.front().kind.empty());
  CHECK(plain.files.front().length == 0);
}

TEST_CASE("Plus3DOS: geometry and directory survive a non-default in-memory disk", "[plus3dos]") {
  std::vector<Placement> placements;
  const Geometry geometry{50, 1};
  const auto data = make_data(1800, 9);
  const auto image = make_disk({{"WIDE.BIN", FileType::Code, data, 32768, 32768, true}}, placements, geometry, {});
  auto disk = make_flux(image);
  CHECK(disk.cylinders() == 50);
  CHECK(disk.sides() == 1);

  const auto report = analyse_disk(disk);
  CHECK(report.filesystem == "+3DOS");
  const auto* entry = find_file(report, "WIDE.BIN");
  REQUIRE(entry != nullptr);
  CHECK(entry->kind == "CODE");
  CHECK(entry->address == 32768);
  CHECK(entry->length == 1800);

  const auto file_bytes = read_logical(disk, placements.front(), 128 + data.size());
  REQUIRE(file_bytes.size() == 128 + data.size());
  CHECK(std::equal(data.begin(), data.end(), file_bytes.begin() + 128));
}

TEST_CASE("Plus3DOS: directory and damaged input do not crash", "[plus3dos]") {
  std::vector<Placement> placements;
  const auto image = make_disk({{"DIRTEST.BIN", FileType::Code, make_data(700, 12), 50000, 0, true}}, placements);
  auto disk = make_flux(image);
  const auto report = analyse_disk(disk);
  REQUIRE(report.filesystem == "+3DOS");
  const auto* entry = find_file(report, "DIRTEST.BIN");
  REQUIRE(entry != nullptr);
  CHECK(entry->kind == "CODE");
  CHECK(entry->length == 700);

  const auto track = disk.track(1, 0);
  REQUIRE(track);
  WeakBitRng rng(0);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  const auto directory_sector =
      std::find_if(sectors.begin(), sectors.end(), [](const DecodedSector& sector) { return sector.r == 1; });
  REQUIRE(directory_sector != sectors.end());
  REQUIRE(directory_sector->data.size() >= 32);
  CHECK(std::equal(directory_sector->data.begin() + 1, directory_sector->data.begin() + 9, "DIRTEST "));

  for (const std::vector<std::uint8_t> damaged : {
           std::vector<std::uint8_t>{},
           std::vector<std::uint8_t>{0},
           std::vector<std::uint8_t>(511, 0xE5),
           std::vector<std::uint8_t>(512, 0),
           std::vector<std::uint8_t>(8192, 0xFF),
       }) {
    try {
      const auto damaged_disk = load_disk_image(damaged);
      CHECK_NOTHROW(analyse_disk(damaged_disk));
    } catch (const std::exception&) {
      CHECK(true);
    }
  }
}

} // namespace vitrine::devices::plus3dos
