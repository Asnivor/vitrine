// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/disk2/disk2.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <vector>

using vitrine::devices::Disk2;
using vitrine::devices::apple_disk::Image;

namespace {

// The 341-0028 sequencer PROM is a ROM: the tests read the local dump, and skip when it isn't there.
const std::optional<std::array<std::uint8_t, 256>>& sequencer() {
  static const auto prom = []() -> std::optional<std::array<std::uint8_t, 256>> {
    const auto path =
        std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/apple2/a2diskii_341-0028-a.rom";
    std::ifstream in(path, std::ios::binary);
    if (!in)
      return std::nullopt;
    std::array<std::uint8_t, 256> bytes{};
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!in || in.gcount() != static_cast<std::streamsize>(bytes.size()))
      return std::nullopt;
    return bytes;
  }();
  return prom;
}

// A NIB track, cell by cell: bit 7 of each byte is the first cell.
struct Cells {
  std::vector<std::uint8_t> raw = std::vector<std::uint8_t>(6656 * 35, 0);
  unsigned count = 0;

  void put(unsigned value, unsigned bits) {
    for (unsigned n = bits; n > 0; --n) {
      if ((value >> (n - 1)) & 1)
        raw[count / 8] = static_cast<std::uint8_t>(raw[count / 8] | (0x80 >> (count % 8)));
      ++count;
    }
  }
  // A sync byte: eight 1 cells and two 0 cells.
  void sync() { put(0x3fc, 10); }
};

constexpr std::array<std::uint8_t, 7> kNibbles{0xd5, 0xaa, 0x96, 0xff, 0xfe, 0xaa, 0xbb};

// Read the data register every fourth CPU cycle, like DOS's LDA $C08C,X / BPL, and keep each new
// value whose high bit is set.
std::vector<std::uint8_t> poll(Disk2& controller, unsigned cycles) {
  std::vector<std::uint8_t> values;
  for (unsigned cycle = 0; cycle < cycles; ++cycle) {
    controller.tick(14);
    if (cycle % 4 != 3)
      continue;
    const auto value = controller.access(12, 0);
    if ((value & 0x80) != 0 && (values.empty() || value != values.back()))
      values.push_back(value);
  }
  return values;
}

} // namespace

TEST_CASE("Disk II reads and writes bit cells and senses its write-protect tab", "[apple2][disk2]") {
  std::vector<std::uint8_t> raw(6656 * 35, 0x96);
  auto image = Image::load(raw, "nib");
  Disk2 controller;
  controller.mount(0, &image);
  controller.access(9, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  CHECK(controller.access(12, 0) == 0x96);

  controller.access(13, 0);
  CHECK(controller.access(14, 0) == 0);
  image.set_write_protected(true);
  CHECK(controller.access(14, 0) == 0x80);
  controller.access(15, 0, true, 0xff);
  controller.access(12, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  CHECK_FALSE(image.export_image());
  image.set_write_protected(false);
  controller.access(13, 0, true, 0xff);
  controller.access(12, 0);
  for (unsigned cell = 0; cell < 8; ++cell)
    controller.tick(56, 4);
  const auto updated = image.export_image();
  REQUIRE(updated);
  CHECK((*updated)[2] == 0xff);
}

TEST_CASE("Disk II steps at quarter tracks and delays motor shutdown", "[apple2][disk2]") {
  Disk2 controller;
  controller.access(9, 0);
  controller.access(1, 0);
  controller.access(3, 0);
  CHECK(controller.drive(0).quarter_track == 1);
  controller.access(0, 0);
  CHECK(controller.drive(0).quarter_track == 2);
  controller.access(5, 0);
  controller.access(2, 0);
  CHECK(controller.drive(0).quarter_track == 4);

  controller.access(11, 0);
  CHECK(controller.drive(1).quarter_track == 0);
  CHECK_FALSE(controller.motor(0));
  CHECK(controller.motor(1));
  controller.access(8, 0);
  for (unsigned i = 0; i < 999; ++i)
    controller.tick(14318);
  CHECK(controller.motor(1));
  controller.tick(15000);
  CHECK_FALSE(controller.motor(1));
}

TEST_CASE("IWM reports its mode and motor bits", "[apple2][disk2]") {
  Disk2 controller(true);
  controller.access(13, 0);
  controller.access(15, 0, true, 0x17);
  CHECK((controller.access(14, 0) & 0x3f) == 0x17);
  controller.access(9, 0);
  CHECK((controller.access(14, 0) & 0x3f) == 0x37);
}

TEST_CASE("Disk II reads a track through the sequencer PROM (local)", "[apple2][disk2]") {
  const auto& prom = sequencer();
  if (!prom)
    SKIP("No local Disk II sequencer PROM");
  Cells cells;
  for (unsigned sync = 0; sync < 8; ++sync)
    cells.sync();
  for (const auto nibble : kNibbles)
    cells.put(nibble, 8);
  auto image = Image::load(cells.raw, "nib");
  Disk2 controller;
  controller.set_sequencer(*prom);
  controller.mount(0, &image);
  controller.access(9, 0);
  const auto values = poll(controller, 4 * 200);
  REQUIRE(values.size() >= 1 + kNibbles.size());
  INFO("read " << values.size() << " values");
  CHECK(values[0] == 0xff); // the sync bytes
  // No extra or missing nibbles: the seven come straight after the sync bytes' 0xFF.
  CHECK(std::equal(kNibbles.begin(), kNibbles.end(), values.begin() + 1));
}

TEST_CASE("Disk II writes nibbles through the sequencer PROM (local)", "[apple2][disk2]") {
  const auto& prom = sequencer();
  if (!prom)
    SKIP("No local Disk II sequencer PROM");
  std::vector<std::uint8_t> raw(6656 * 35, 0);
  auto image = Image::load(raw, "nib");
  Disk2 writer;
  writer.set_sequencer(*prom);
  writer.mount(0, &image);
  writer.access(9, 0);
  writer.access(15, 0); // Q7 high: write mode
  for (const auto nibble : kNibbles) {
    writer.access(13, 0, true, nibble); // Q6 and Q7 high: LOAD the data register
    writer.tick(14);
    writer.access(12, 0, true, nibble); // Q6 low: shift it out
    for (unsigned cycle = 0; cycle < 31; ++cycle)
      writer.tick(14);
  }
  Disk2 reader;
  reader.set_sequencer(*prom);
  reader.mount(0, &image);
  reader.access(9, 0);
  const auto values = poll(reader, 4 * 100);
  REQUIRE(values.size() >= kNibbles.size());
  INFO("read back " << values.size() << " values");
  CHECK(std::equal(kNibbles.begin(), kNibbles.end(), values.begin()));
}

TEST_CASE("Disk II weak bits repeat and survive a savestate (local)", "[apple2][disk2]") {
  const auto& prom = sequencer();
  if (!prom)
    SKIP("No local Disk II sequencer PROM");
  std::vector<std::uint8_t> raw(6656 * 35, 0); // all zeros: every cell past the second is weak
  auto image = Image::load(raw, "nib");
  const auto start = [&] {
    auto controller = std::make_unique<Disk2>();
    controller->set_sequencer(*prom);
    controller->mount(0, &image);
    controller->access(9, 0);
    return controller;
  };
  const auto sample = [](Disk2& controller, unsigned cycles) {
    std::vector<std::uint8_t> values;
    for (unsigned cycle = 0; cycle < cycles; ++cycle) {
      controller.tick(14);
      if (cycle % 4 == 3)
        values.push_back(controller.access(12, 0));
    }
    return values;
  };

  auto first = start();
  auto second = start();
  const auto first_run = sample(*first, 400);
  CHECK(first_run == sample(*second, 400));
  CHECK(std::ranges::any_of(first_run, [](std::uint8_t value) { return value != 0; }));

  std::vector<std::byte> saved;
  {
    auto writer = vitrine::emu::StateArchive::writer(saved);
    first->sync_state(writer);
  }
  auto restored = start();
  {
    auto reader = vitrine::emu::StateArchive::reader(saved);
    restored->sync_state(reader);
  }
  const auto after = sample(*first, 400);
  CHECK(after == sample(*restored, 400));
}

TEST_CASE("Disk II controller with four drives", "[disk2][apple3]") {
  Disk2 controller(false, 4);
  std::array<std::optional<Image>, 4> images;
  for (unsigned drive = 0; drive < images.size(); ++drive) {
    images[drive].emplace(Image::load(std::vector<std::uint8_t>(143'360, 0), "dsk"));
    controller.mount(drive, &*images[drive]);
  }
  controller.access(9, 0xff);
  controller.select(3);
  CHECK(controller.motor(3));
  CHECK_FALSE(controller.motor(0));
  // Phases 1, 2 and 3 in turn move that drive's head and no other's.
  for (const unsigned phase : {1u, 2u, 3u}) {
    controller.access(phase * 2 + 1, 0xff);
    controller.access(phase * 2, 0xff);
  }
  CHECK(controller.drive(3).quarter_track != 0);
  CHECK(controller.drive(0).quarter_track == 0);
  controller.access(10, 0xff);
  CHECK(controller.motor(0));
}
