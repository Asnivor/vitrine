// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/storage.h"

#include "cores/atari030/clocks.h"
#include "cores/falcon030/falcon_scsi.h"
#include "cores/falcon030/pads.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace vitrine::cores::falcon030 {
namespace {
using atari030::kMasterClock;

constexpr std::size_t kIdeSlot = 3;
constexpr std::size_t kScsiSlot = 5;

// A disk of 1 MB as a program sees it: Atari's partition table in its first sector, and a count in its second.
std::vector<std::uint8_t> plain_disk() {
  std::vector<std::uint8_t> image(1024 * 1024);
  image[0x1c6] = 1;
  image[0x1c7] = 'B';
  image[0x1c8] = 'G';
  image[0x1c9] = 'M';
  for (std::size_t i = 0; i < 512; ++i) {
    image[512 + i] = static_cast<std::uint8_t>(i / 2 + (i & 1) * 100);
  }
  return image;
}

std::vector<std::uint8_t> turned(std::vector<std::uint8_t> image) {
  for (std::size_t i = 0; i < image.size(); i += 2) {
    std::swap(image[i], image[i + 1]);
  }
  return image;
}

// READ SECTORS of block 1, as the processor has the words.
std::vector<std::uint8_t> read_second_sector(Storage& storage) {
  auto& ide = storage.ide();
  ide.reset(0);
  std::int64_t now = kMasterClock;
  ide.run_to(now);
  ide.write(2, 1, now);
  ide.write(3, 1, now);
  ide.write(4, 0, now);
  ide.write(5, 0, now);
  ide.write(6, 0xe0, now);
  ide.write(7, 0x20, now);
  now += kMasterClock;
  ide.run_to(now);
  CHECK(ide.interrupt());
  CHECK((ide.read(7) & devices::IdeChannel::kDataRequest) != 0);
  std::vector<std::uint8_t> bytes;
  for (int i = 0; i < 256; ++i) {
    const auto word = ide.read_data(now);
    bytes.push_back(static_cast<std::uint8_t>(word >> 8));
    bytes.push_back(static_cast<std::uint8_t>(word));
  }
  return bytes;
}
} // namespace

TEST_CASE("Falcon IDE: an image reads the same in either order of its bytes", "[falcon030]") {
  const auto disk = plain_disk();
  const std::vector<std::uint8_t> expected(disk.begin() + 512, disk.begin() + 1024);
  for (const bool drive_order : {false, true}) {
    CAPTURE(drive_order);
    Storage storage;
    storage.add(kIdeSlot, drive_order ? turned(disk) : disk, "disk.img");
    CHECK(read_second_sector(storage) == expected);
  }
}

TEST_CASE("Falcon SCSI: a block comes through the floppy's DMA chip", "[falcon030]") {
  Storage storage;
  storage.add(kScsiSlot, plain_disk(), "disk.img");
  FalconScsi port(storage.chip());
  port.connect(0, &storage.scsi_disk(0));
  port.reset(0);
  auto& dma = storage.chip();
  std::vector<std::uint8_t> ram(64 * 1024);
  std::int64_t now = 0;
  const auto mode = [&](int value) {
    (void)dma.access(2, true, static_cast<std::uint8_t>(value >> 8));
    (void)dma.access(3, true, static_cast<std::uint8_t>(value));
  };
  const auto pass = [&](int ticks) {
    now += ticks;
    port.advance(now, ram);
  };
  const auto read = [&](int reg) {
    pass(32);
    mode(0x88 + reg);
    REQUIRE(port.selected());
    return static_cast<int>(port.read(1, now));
  };
  const auto write = [&](int reg, int value) {
    pass(32);
    mode(0x88 + reg);
    port.write(1, static_cast<std::uint8_t>(value), now);
  };
  const auto wait_request = [&](bool on) {
    for (int i = 0; i < 200000; ++i) {
      if (((read(4) & 0x20) != 0) == on) {
        return true;
      }
    }
    return false;
  };
  // the disk is chosen and has the command READ(6) of block 1 by hand
  write(3, 0);
  write(0, 0x80);
  write(2, 1);
  write(1, 0x04);
  write(2, 0);
  write(0, 0x81);
  write(1, 0x05);
  REQUIRE((read(4) & 0x40) != 0);
  write(1, 0);
  write(3, 2);
  for (const int byte : {0x08, 0, 0, 1, 1, 0}) {
    REQUIRE(wait_request(true));
    write(0, byte);
    write(1, 0x01);
    write(1, 0x11);
    REQUIRE(wait_request(false));
    write(1, 0x01);
  }
  write(1, 0);
  // and the data by DMA, to 1000h
  dma.set_dma_address(0x1000);
  mode(0x190); // turning the direction round clears the chip
  mode(0x90);
  port.write_count(1, 1);
  write(3, 1);
  (void)read(7);
  write(2, 2);
  write(7, 0);
  mode(0x00);
  for (int i = 0; i < 1000000 && !port.interrupt(); ++i) {
    pass(32);
  }
  CHECK(port.interrupt());
  const auto disk = plain_disk();
  CHECK(std::equal(disk.begin() + 512, disk.begin() + 1024, ram.begin() + 0x1000));
}

TEST_CASE("Falcon pads: a row at a time, two ports", "[falcon030]") {
  emu::ControllerDefinition controller{"Test"};
  Pads pads(controller);
  emu::InputFrame input(controller);
  const auto press = [&](const char* name) { input.set_pressed(controller.find_button(name).value(), true); };
  press("Pad A Left");
  press("Pad A Fire B");
  press("Pad B Pause");
  press("Pad B 9");
  pads.update(input);
  CHECK(pads.buttons() == 0xff);
  CHECK(pads.directions() == 0xff);
  pads.select(0xfe); // port A's first row
  CHECK(pads.directions() == 0xfb);
  CHECK(pads.buttons() == 0xff);
  pads.select(0xfd); // its second
  CHECK(pads.directions() == 0xff);
  CHECK(pads.buttons() == 0xfd);
  pads.select(0xef); // port B's first
  CHECK(pads.buttons() == 0xfb);
  pads.select(0x7f); // its last, with the Hash column
  CHECK(pads.directions() == 0xdf);
}

} // namespace vitrine::cores::falcon030
