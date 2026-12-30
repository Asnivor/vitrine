// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LaserActive's player by its registers, with compact discs and with the LaserDisc of tests/roms/megadrive, and the
// console with its own ROM (local). Its test ROMs are laser.asm and laserdisc.asm there.

#include "cores/megadrive/cd_drive.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"
#include "devices/storage/optical/laserdisc/laser_player.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::megadrive::CdDrive;
using cores::testing::TestMachine;
using devices::optical::CdImage;
using devices::optical::LaserPlayer;

namespace {

enum Input : std::uint8_t { kControl = 0, kMixing = 1, kDrive = 2, kPlayback = 3, kInquiry = 5, kSeekMode = 6 };
enum Input2 : std::uint8_t {
  kTrack = 7,
  kHigh = 8,
  kMinute = 9,
  kSecond = 10,
  kFrame = 11,
  kMemory = 12,
  kSides = 13,
  kAnalogueSides = 14,
  kLevel = 15
};

struct Player {
  explicit Player(std::size_t sectors) : disc(CdImage::from_iso(std::vector<std::uint8_t>(sectors * 2048))) {
    start(&disc, nullptr);
  }
  explicit Player(const CdImage& tracks) { start(&tracks, nullptr); }
  explicit Player(const devices::optical::LaserSide& side) { start(&side.sectors(), &side); }
  void start(const CdImage* tracks, const devices::optical::LaserSide* side) {
    drive.insert(tracks, false);
    drive.power_on();
    player.power_on();
    player.change_disc(side, false);
    set(kControl, 0x80);
  }
  void insert(const devices::optical::LaserSide& side) {
    drive.insert(&side.sectors(), false);
    player.change_disc(&side, false);
  }
  void set(std::uint32_t reg, std::uint8_t value) { player.write(0xFDFE41 + reg * 2, value); }
  std::uint8_t get(std::uint32_t reg) { return player.read(0xFDFE81 + reg * 2); }
  void wait(int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
      static_cast<void>(drive.tick());
      for (int sample = 0; sample < 588; ++sample) { // what turns the disc where it has sound
        static_cast<void>(player.sample());
      }
      player.tick();
    }
  }

  CdImage disc;
  CdDrive drive;
  LaserPlayer player{drive};
};

std::filesystem::path test_disc_path() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/megadrive/laserdisc.mmi";
}
devices::optical::LaserDisc test_disc() {
  return devices::optical::LaserDisc(devices::optical::DiscFile::open(test_disc_path()));
}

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
  machine.player.change_disc(nullptr, false);
  CHECK(machine.get(2) == 0x00);
  machine.set(kDrive, 0x02);
  CHECK(machine.get(2) == 0x10);
  machine.set(kDrive, 0x04);
  CHECK(machine.get(9) == 0x12);
}

TEST_CASE("LaserActive: the sound's way", "[megacd][laseractive]") {
  const auto tone = [](std::string_view) {
    constexpr std::array<std::uint8_t, 4> kLevels{0xE8, 0x03, 0x0C, 0xFE}; // 1000 and -500
    std::vector<std::uint8_t> bytes(std::size_t{300} * 2352);
    for (std::size_t at = 0; at < bytes.size(); ++at) {
      bytes[at] = kLevels[at % kLevels.size()];
    }
    return devices::optical::DiscFile::of(std::move(bytes));
  };
  const CdImage disc = CdImage::from_cue_streams("FILE \"tone\" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n", tone);
  Player machine(disc);
  machine.set(kDrive, 0x05);
  machine.wait(100);
  const auto is = [&](int left, int right) {
    const auto out = machine.player.sample();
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

TEST_CASE("LaserActive: a LaserDisc's pictures by their numbers", "[megacd][laseractive]") {
  const auto disc = test_disc();
  Player machine(disc.sides()[0]);
  CHECK(machine.get(2) == 0x80); // a LaserDisc, not known better yet
  CHECK_FALSE(machine.player.picture().mixed);
  machine.set(kMixing, 0xC0);
  machine.set(kMemory, 0x02);
  machine.set(kDrive, 0x05);
  machine.wait(100);
  CHECK(machine.get(2) == 0xC5); // 30 cm, numbered pictures
  CHECK(machine.get(3) == 0x48);
  CHECK(machine.get(8) == 0xC1);

  machine.set(kSeekMode, 0x06);
  machine.set(kHigh, 0x00);
  machine.set(kMinute, 0x00);
  machine.set(kSecond, 0x40);
  machine.set(kDrive, 0x35);
  CHECK((machine.get(6) & 0xA0) == 0xA0);
  machine.wait(100);
  CHECK(machine.get(6) == 0x15);
  CHECK(machine.get(23) == 0x00);
  CHECK(machine.get(24) == 0x40);

  // One step at a time, forwards and back, and each picture is there to see.
  machine.set(kDrive, 0x05);
  machine.set(kPlayback, 0x21);
  machine.wait(20);
  CHECK(machine.get(7) == 0x20);
  CHECK(machine.get(24) == 0x41);
  machine.player.begin_picture();
  const auto picture = machine.player.picture();
  REQUIRE(picture.mixed);
  REQUIRE(picture.dots.size() == std::size_t{910} * 525 * 3);
  CHECK(picture.dots[0] == 40); // its number from 0
  CHECK_FALSE(picture.woven);

  machine.set(kPlayback, 0x00); // on, to the code on the disc
  machine.wait(400);
  CHECK(machine.get(9) == 0x01);
  CHECK(machine.get(7) == 0x20);
  CHECK(machine.get(23) == 0x01);
  CHECK(machine.get(24) == 0x01);
}

TEST_CASE("LaserActive: a LaserDisc's codes to stop can be left alone", "[megacd][laseractive]") {
  const auto disc = test_disc();
  Player machine(disc.sides()[0]);
  machine.set(kMixing, 0xC0);
  machine.set(kMemory, 0x82);
  machine.set(kDrive, 0x05);
  machine.wait(100 + 330);
  CHECK(machine.get(9) == 0x00);
  CHECK(machine.get(23) == 0x01);
  CHECK(machine.get(24) > 0x01);
}

TEST_CASE("LaserActive: a LaserDisc's other side goes by time", "[megacd][laseractive]") {
  const auto disc = test_disc();
  Player machine(disc.sides()[0]);
  machine.insert(disc.sides()[1]);
  machine.set(kDrive, 0x05);
  machine.wait(100);
  CHECK(machine.get(2) == 0xC6);
  CHECK(machine.get(3) == 0x88);
  machine.set(kSeekMode, 0x06);
  machine.set(kHigh, 0x00);
  machine.set(kMinute, 0x00);
  machine.set(kSecond, 0x03);
  machine.set(kFrame, 0x10);
  machine.set(kDrive, 0x35);
  machine.wait(100);
  CHECK(machine.get(24) == 0x03);
  CHECK(machine.get(25) >= 0x10);
  CHECK(machine.get(25) <= 0x11);
}

TEST_CASE("LaserActive: a LaserDisc's analogue sound", "[megacd][laseractive]") {
  const auto disc = test_disc();
  Player machine(disc.sides()[1]); // the one without digital tracks
  machine.set(kMixing, 0xC0);
  machine.set(kDrive, 0x05);
  machine.wait(160);
  REQUIRE(machine.drive.playing());
  CHECK_FALSE(machine.player.silent());
  const int picture = devices::optical::LaserSide::frame_at(machine.drive.place() + 150);
  const auto heard = machine.player.sample();
  CHECK(heard.left >= (picture + 1) * 100); // the third before the first is 0
  CHECK(heard.left <= (picture + 5) * 100);
  CHECK(heard.right == -heard.left);
  machine.set(kAnalogueSides, 0x80);
  CHECK(machine.player.sample().left == 0);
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

TEST_CASE("LaserActive: a LaserDisc is turned, and is the same after going back (local)",
          "[megacd][laseractive][determinism]") {
  TestMachine machine("megadrive", "laseractive");
  machine.insert_file("cdrom", test_disc_path());
  machine.run(300);
  cores::testing::check_replay(machine, 700, [](int frame) {
    return frame % 200 < 6    ? std::vector<std::string>{"P1 Start"}
           : frame % 300 < 10 ? std::vector<std::string>{"Disc Side"}
                              : std::vector<std::string>{};
  });
}

TEST_CASE("LaserActive: a Mega LD game starts (local)", "[megacd][laseractive]") {
  constexpr std::uintmax_t kWhole = 34'177'132'868;
  const auto game = cores::testing::kLocalData / "consoles/laseractive/Ghost Rush! (U) - PEASU1018 [2026-07-31].mmi";
  std::error_code none;
  if (std::filesystem::file_size(game, none) != kWhole) {
    SKIP("the LaserDisc isn't here, or not all of it");
  }
  TestMachine machine("megadrive", "laseractive");
  machine.session().insert_media_file(machine.slot("cdrom"), game, game.filename().string());
  machine.run(700);
  const auto before = machine.picture();
  machine.press({"P1 Start"}, 8, 2500);
  CHECK(machine.rows_changed(before) > 30);
}
