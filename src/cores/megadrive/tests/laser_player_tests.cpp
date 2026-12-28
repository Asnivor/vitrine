// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LaserActive's player by its registers, and the console with its own ROM (local). Its test ROM is
// tests/roms/megadrive/laser.asm.

#include "cores/megadrive/laser_player.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine;
using cores::megadrive::CdDrive;
using cores::megadrive::LaserPlayer;
using cores::testing::TestMachine;
using devices::optical::CdImage;

namespace {

enum Input : std::uint8_t { kControl = 0, kMixing = 1, kDrive = 2, kPlayback = 3, kInquiry = 5, kSeekMode = 6 };
enum Input2 : std::uint8_t { kTrack = 7, kMinute = 9, kSecond = 10, kFrame = 11, kSides = 13, kLevel = 15 };

struct Player {
  explicit Player(std::size_t sectors) : disc(CdImage::from_iso(std::vector<std::uint8_t>(sectors * 2048))) {
    drive.insert(&disc, false);
    drive.power_on();
    player.power_on();
    set(kControl, 0x80);
  }
  void set(std::uint32_t reg, std::uint8_t value) { player.write(0xFDFE41 + reg * 2, value); }
  std::uint8_t get(std::uint32_t reg) { return player.read(0xFDFE81 + reg * 2); }
  void wait(int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
      static_cast<void>(drive.tick());
      player.tick();
    }
  }

  CdImage disc;
  CdDrive drive;
  LaserPlayer player{drive};
};

} // namespace

TEST_CASE("LaserActive: inputs wait, and outputs are held", "[megacd][laseractive]") {
  Player machine(100);
  machine.set(kControl, 0x00);
  machine.set(kTrack, 0x07);
  CHECK(machine.player.read(0xFDFE41 + kTrack * 2) == 0x07); // it reads back at once
  CHECK(machine.get(11) == 0x00);
  machine.set(kControl, 0x80);
  CHECK(machine.get(11) == 0x07);

  machine.set(kControl, 0xC0);
  machine.set(kTrack, 0x08);
  CHECK(machine.get(11) == 0x07);
  machine.set(kControl, 0x80);
  CHECK(machine.get(11) == 0x08);

  // What is written into an output is seen for a few reads.
  machine.player.write(0xFDFE81 + 11 * 2, 0x55);
  CHECK(machine.get(11) == 0x55);
  for (int count = 0; count < 8; ++count) {
    static_cast<void>(machine.get(11));
  }
  CHECK(machine.get(11) == 0x08);
}

TEST_CASE("LaserActive: the disc starts, seeks and stops where it is told", "[megacd][laseractive]") {
  Player machine(3000);
  CHECK(machine.get(2) == 0x20);
  machine.set(kDrive, 0x04);
  CHECK(machine.get(6) == 0x92); // busy, and the tray closed
  machine.wait(100);
  CHECK(machine.get(6) == 0x14); // it stands at the start
  CHECK(machine.get(8) == 0x41);

  machine.set(kSeekMode, 0x02);
  machine.set(kSecond, 0x12);
  machine.set(kDrive, 0x25);
  CHECK((machine.get(6) & 0xA0) == 0x80); // the drive's change first
  machine.wait(1);
  CHECK(machine.drive.seeking());
  machine.wait(60);
  CHECK(machine.get(6) == 0x05);
  CHECK(machine.get(19) >= 0x12);
  CHECK(machine.get(19) <= 0x13);

  machine.set(kSeekMode, 0x03);
  machine.set(kSecond, 0x14);
  machine.set(kFrame, 0x10);
  CHECK(machine.get(31) == 1);
  CHECK(machine.get(28) == 0x14);
  machine.wait(400);
  CHECK(machine.get(9) == 0x03);
  CHECK(machine.get(7) == 0x20);
  CHECK(machine.get(31) == 0);
  CHECK(machine.drive.place() == 14 * 75 + 10 - 150);

  machine.set(kControl, 0x81); // on again
  CHECK(machine.get(9) == 0x00);
  machine.set(kSeekMode, 0x00);
  machine.wait(200);
  CHECK(machine.drive.place() > 14 * 75 + 10 - 150);
}

TEST_CASE("LaserActive: the disc by steps, fast and backwards", "[megacd][laseractive]") {
  Player machine(3000);
  machine.set(kDrive, 0x05);
  machine.wait(100);
  std::int32_t place = machine.drive.place();
  machine.set(kPlayback, 0x33); // eight at once
  machine.wait(10);
  CHECK(machine.drive.place() == place + 80);
  machine.set(kPlayback, 0x3A); // back by threes
  place = machine.drive.place();
  machine.wait(10);
  CHECK(machine.drive.place() == place - 30);
  machine.set(kPlayback, 0x23); // each four times
  place = machine.drive.place();
  machine.wait(40);
  CHECK(machine.drive.place() == place + 10);
  CHECK(machine.get(7) == 0x23);
  machine.set(kPlayback, 0x21); // one, and then none
  place = machine.drive.place();
  machine.wait(40);
  CHECK(machine.drive.place() == place + 1);
  CHECK(machine.get(7) == 0x20);
  machine.set(kPlayback, 0x50);
  CHECK(machine.get(9) == 0x10);
}

TEST_CASE("LaserActive: what is on the disc, and errors", "[megacd][laseractive]") {
  Player machine(3000);
  machine.set(kInquiry, 0xA0);
  CHECK(machine.get(18) == 0x01);
  CHECK(machine.get(19) == 0x01);
  machine.set(kInquiry, 0xA1);
  CHECK(machine.get(19) == 0x42);
  machine.set(kInquiry, 0x01);
  CHECK(machine.get(17) == 0x41);
  CHECK(machine.get(19) == 0x02);
  machine.set(kInquiry, 0x02);
  CHECK(machine.get(17) == 0x00);
  CHECK(machine.get(18) == 0xFF);

  machine.set(kDrive, 0x05);
  machine.wait(100);
  machine.set(kSeekMode, 0x01);
  machine.set(kTrack, 0x09); // there is none
  machine.set(kDrive, 0x25);
  CHECK(machine.get(9) == 0x11);

  machine.drive.insert(nullptr, false);
  machine.player.change_disc(false);
  CHECK(machine.get(2) == 0x00);
  machine.set(kDrive, 0x02);
  CHECK(machine.get(2) == 0x10);
  machine.set(kDrive, 0x04);
  CHECK(machine.get(9) == 0x12);
}

TEST_CASE("LaserActive: the sound's way", "[megacd][laseractive]") {
  Player machine(100);
  const CdDrive::Sample in{1000, -500};
  const auto is = [&](int left, int right) {
    const CdDrive::Sample out = machine.player.mix(in);
    return out.left == left && out.right == right;
  };
  CHECK(is(1000, -500));
  machine.set(kSides, 0x01);
  CHECK(is(1000, 1000));
  machine.set(kSides, 0x00);
  machine.set(kMixing, 0x40); // the picture's mixer on: the fader counts
  CHECK(is(0, 0));
  machine.set(kLevel, 0xFF);
  CHECK(is(1000, -500));
  machine.set(kSides, 0x80);
  CHECK(is(0, 0));
}

TEST_CASE("LaserActive: it shows its player, and starts a Mega-CD's disc (local)", "[megacd][laseractive]") {
  TestMachine machine("megadrive", "laseractive");
  machine.run(600);
  CHECK(machine.lit_pixels() > 300);
  machine.insert_file("cdrom", cores::testing::kLocalData / "consoles/megacd/Final Fight CD (USA).chd");
  const auto before = machine.picture();
  machine.run(600);
  machine.press({"P1 Start"}, 8, 1800);
  CHECK(machine.rows_changed(before) > 30);
}

TEST_CASE("LaserActive: the same after going back to a state (local)", "[megacd][laseractive][determinism]") {
  TestMachine machine("megadrive", "laseractive");
  machine.insert_file("cdrom", cores::testing::kLocalData / "consoles/megacd/Final Fight CD (USA).chd");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 200 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{};
  });
}
