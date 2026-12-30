// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/machine.h"
#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine::cores::thomson;
constexpr int kSystem1 = 0xe7e7, kDataPage = 0xe7e5, kCartPage = 0xe7e6;
constexpr int kColour = 0xe7da, kPalette = 0xe7db, kMode = 0xe7dc, kSystem2 = 0xe7dd;

TEST_CASE("TO8 page aliases and cartridge write protection", "[thomson][thomson2]") {
  Machine machine(Model::To8, true);
  CHECK(machine.installed_ram().size() == 512 * 1024);
  machine.write(kSystem1, 0x10);
  machine.write(kDataPage, 31);
  machine.write(kCartPage, 0x7f);
  machine.write(0, 0x55);
  machine.write(0x2000, 0xaa);
  CHECK(machine.read(0xc000) == 0x55);
  CHECK(machine.read(0xa000) == 0xaa);
  machine.write(kCartPage, 0x3f);
  machine.write(0, 0x77);
  CHECK(machine.read(0) == 0x55);
  machine.write(kDataPage, 1);
  machine.write(0x6000, 0x88);
  CHECK(machine.read(0xa000) == 0x88);
  machine.write(kDataPage, 0);
  machine.write(0x4000, 0x42);
  CHECK(machine.read(0xa000) == 0x42);
}

TEST_CASE("TO8 palette wrap, visible page, border and 80-column dots", "[thomson][thomson2]") {
  Machine machine(Model::To8, true);
  const int vectors = Machine::kMonitor + 0x1ffe;
  machine.rom_[vectors] = 0xe8;
  machine.rom_[vectors + 1] = 0;
  machine.rom_[Machine::kMonitor + 0x800] = 0x20; // BRA *
  machine.rom_[Machine::kMonitor + 0x801] = 0xfe;
  machine.write(kPalette, 31);
  machine.write(kColour, 15);
  CHECK(machine.read(kPalette) == 0);
  machine.write(kPalette, 2);
  machine.write(kColour, 15);
  machine.write(kPalette, 2);
  CHECK(machine.peek(kColour) == 15);
  CHECK(machine.read(kColour) == 15);
  CHECK(machine.read(kPalette) == 3);
  machine.write(kMode, 0x2a);
  machine.write(kSystem2, 0xcf);
  CHECK(machine.read(0xe7e4) == 0xc0);
  std::fill_n(machine.ram_.begin() + 0xc000, 8000, std::uint8_t{0xaa});
  machine.execute_frame(true);
  machine.execute_frame(true);
  const auto picture = machine.monitor_.picture();
  const int width = machine.monitor_.width();
  REQUIRE(width == 768);
  CHECK(picture[0] == 0xff0000ff);
  const auto red = std::find(picture.begin(), picture.end(), 0xffff0000);
  REQUIRE(red != picture.end());
  CHECK(red[1] == 0xff000000);
  CHECK(red[2] == 0xffff0000);
  CHECK(red[8] == 0xff000000);

  // Give each palette entry a distinct red level. The first pixel of
  // A3/D5 distinguishes pastel inversion, packed nibble and plane order.
  machine.write(kPalette, 0);
  for (int i = 0; i < 16; ++i) {
    machine.write(kColour, static_cast<std::uint8_t>(i));
    machine.write(kColour, 0);
  }
  machine.write(kSystem2, 0xc0);
  std::fill_n(machine.ram_.begin() + 0xc000, 8000, std::uint8_t{0xa3});
  std::fill_n(machine.ram_.begin() + 0xe000, 8000, std::uint8_t{0xd5});
  struct Example {
    std::uint8_t mode;
    std::uint32_t red;
  };
  constexpr Example kModes[] = {{0x00, 124}, {0x20, 172}, {0x21, 143}, {0x41, 124}, {0x59, 124},
                                {0x2a, 96},  {0x7b, 220}, {0x5b, 242}, {0x24, 96},  {0x25, 124},
                                {0x26, 96},  {0x3e, 96},  {0x3f, 96}};
  for (const auto& example : kModes) {
    CAPTURE(example.mode);
    machine.write(kMode, example.mode);
    machine.execute_frame(true);
    const auto frame = machine.monitor_.picture();
    const auto dot = std::find_if(frame.begin(), frame.end(), [](auto value) { return (value & 0xffffff) != 0; });
    REQUIRE(dot != frame.end());
    CHECK(*dot == (0xff000000u | (example.red << 16)));
  }
}

TEST_CASE("TO9 peripheral packets identify the mouse with parity", "[thomson][thomson2]") {
  KeyLink keyboard;
  KeyLink::Matrix keys;
  keys.fill(0xff);
  vitrine::devices::Mc6846 timer;
  keyboard.write(false, 0x80);
  keyboard.write(true, 0xfd);
  keyboard.mouse_x_ += 5;
  keyboard.mouse_y_ -= 3;
  keyboard.buttons_ = 4;
  for (const int value : {0, 5, 253, 4}) {
    for (int i = 0; i < 301 && !keyboard.irq(); ++i) {
      keyboard.tick(keys, timer, true);
    }
    REQUIRE(keyboard.irq());
    CHECK((keyboard.read(false, true) & 0x40) == (value == 0 ? 0 : 0x40));
    CHECK(keyboard.read(true, true) == value);
    CHECK_FALSE(keyboard.irq());
  }
}

// TO8D $E190 and $E3B6 use CMD0 $19/$1B and service one byte per 32 E clocks.
void transfer(DiskImage& image, bool write, int side = 0) {
  DiskController controller;
  controller.custom_ = true;
  controller.mount(0, image.disk_, image.writes_);
  auto& drive = controller.drives_[0];
  drive.set_profile({80, 2, 300, 200, 6, 0});
  drive.configure_timing(1000000);
  constexpr int kCommand = DiskController::kRegisters;
  constexpr int kDrive = kCommand + 2, kData = kCommand + 3;
  // CMD2 SISELB is active low. The ROM leaves CMD1 SIDE clear for both heads.
  controller.write(kDrive, side == 0 ? 0x45 : 0x05);
  controller.write(kCommand + 1, 0x20);
  controller.write(kCommand + 5, 1);
  controller.write(kCommand + 6, 0);
  controller.write(kCommand, write ? 0x19 : 0x1b);
  int count = 0;
  for (int cycle = 0; cycle < 600000; ++cycle) {
    controller.tick();
    const auto status = controller.read(kCommand, true);
    if ((status & 8) != 0) {
      REQUIRE((status & 4) == 0);
      break;
    }
    if ((status & 0x82) == 0) {
      continue;
    }
    if (write) {
      controller.write(kData, static_cast<std::uint8_t>(count < 2 ? 0xa1 : count == 2 ? 0xfb : count - 3));
    } else {
      const int value = controller.read(kData, true);
      REQUIRE(value == (count < 3 ? 0xa1 : count == 3 ? 0xfb : count - 4));
    }
    ++count;
  }
  REQUIRE(count == (write ? 259 : 260));
}

TEST_CASE("THMFC1 writes and verifies sector one without wrapping before index", "[thomson][thomson2][thmfc1]") {
  std::vector<std::uint8_t> bytes(327680, 0xe5);
  DiskImage disk(bytes, true);
  transfer(disk, true);
  transfer(disk, false);
  for (int i = 0; i < 256; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i);
  }
  CHECK(disk.save() == bytes);
  DiskImage restored(bytes, true);
  transfer(restored, false);
}

TEST_CASE("THMFC1 writes the second FD side without altering the first", "[thomson][thomson2][thmfc1]") {
  constexpr int kSideBytes = 80 * 16 * 256;
  std::vector<std::uint8_t> bytes(2 * kSideBytes, 0xe5);
  DiskImage disk(bytes, true);
  transfer(disk, true, 1);
  transfer(disk, false, 1);
  for (int i = 0; i < 256; ++i) {
    bytes[kSideBytes + i] = static_cast<std::uint8_t>(i);
  }
  const auto saved = disk.save();
  REQUIRE(saved == bytes);
  DiskImage restored(saved, true);
  transfer(restored, false, 1);
}

// The disk as a capture of it: each track begins `shift` cells later, so no byte falls on a 16th cell.
std::vector<std::uint8_t> captured(const vitrine::devices::FluxDisk& disk, int shift) {
  vitrine::devices::FluxDisk moved;
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    for (int side = 0; side < disk.sides(); ++side) {
      const auto track = disk.track(cylinder, side);
      constexpr int kTurn = 100000;
      std::vector<std::uint8_t> cells(kTurn / 8);
      for (int i = 0; i < track->cell_count() && i + shift < kTurn; ++i) {
        const int to = i + shift;
        cells[to >> 3] = static_cast<std::uint8_t>(cells[to >> 3] | (track->cell(i) ? 1 << (to & 7) : 0));
      }
      moved.set_track(cylinder, side, std::make_shared<const vitrine::devices::MfmTrack>(std::move(cells), kTurn));
    }
  }
  return vitrine::devices::hfe_from_flux(moved);
}

TEST_CASE("THMFC1 reads and writes a captured disk whose bytes begin anywhere", "[thomson][thomson2][thmfc1][flux]") {
  std::vector<std::uint8_t> bytes(655360, 0xe5);
  for (int i = 0; i < 256; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i);
  }
  const DiskImage plain(bytes, true);
  for (const int shift : {0, 1, 5, 11, 16}) {
    CAPTURE(shift);
    DiskImage image(captured(*plain.disk_, shift), true);
    CHECK_FALSE(image.written("game.hfe").has_value());
    transfer(image, false);
    transfer(image, true, 1);
    transfer(image, false, 1);
    const auto written = image.written("game.hfe");
    REQUIRE(written.has_value());
    CHECK(written->extension == "hfe");
    DiskImage restored(written->image, true);
    transfer(restored, false);
    transfer(restored, false, 1);
    // Everything else is as it was.
    vitrine::devices::WeakBitRng rng;
    for (const int cylinder : {0, 79}) {
      const auto sectors = vitrine::devices::mfm_format::decode_sectors(*restored.disk_->track(cylinder, 1), rng);
      REQUIRE(sectors.size() == 16);
      for (const auto& sector : sectors) {
        CHECK(sector.data_crc_ok);
      }
      CHECK(sectors[1].data == std::vector<std::uint8_t>(256, 0xe5));
    }
  }
}

TEST_CASE("THMFC1 rewrites SAP records and their checksum (local)", "[thomson][thomson2media][thmfc1]") {
  const std::string title = "MGT & Sapiens & 5eme Axe (19xx)(-)[BASIC 1.0]";
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) /
                    "tests/data/local/thomson/tosec-2025/Thomson/TO8, TO8D, TO9, TO9+/Compilations/Games/[SAP]" /
                    title / (title + ".sap");
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    SKIP("Missing local TO8 SAP");
  }
  DiskImage image(std::vector<std::uint8_t>(std::istreambuf_iterator<char>{input}, {}), true);
  transfer(image, true);
  const auto saved = image.save();
  DiskImage restored(saved, true);
  transfer(restored, false);
  CHECK(restored.save() == saved);
}
} // namespace
