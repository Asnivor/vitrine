// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hitachi Basic Master Level 3 Mark 5: its ROMs boot and answer the keyboard, tapes load in real time and
// accelerated and read back, disks start and take files, both kinds of picture show, and states replay.

#include "cores/bml3/tape_line.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/io/mc6850/mc6850.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr const char* kModel = "mb6892";
constexpr int kStartFrames = 300;
constexpr std::uint16_t kPicture = 0x0400;
constexpr std::uint16_t kPictureSize = 0x4000;

const TestMachine::Sync kNoDisks = {{"disk", std::string("none")}};

const std::filesystem::path kTapes =
    kLocalData / "japan68/work/tosec/Hitachi Basic Master Jr. Level 3 - Games - [L3] (TOSEC-v2022-06-08)";
const std::filesystem::path kDisks = kLocalData / "japan68/work/bml3_disks";

// Whether some of the picture's memory has the text; the picture moves through it as it scrolls.
bool shows(TestMachine& machine, std::string_view text) {
  const auto codes = machine.memory(kPicture, kPictureSize);
  return std::string(codes.begin(), codes.end()).find(text) != std::string::npos;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'*', ":"}, {'=', "-"}, {'+', ";"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 5, 5);
    } else {
      machine.type(std::string(1, character), 5, 5);
    }
  }
}

int coloured_pixels(TestMachine& machine) {
  const auto video = machine.session().core().video();
  int coloured = 0;
  for (int index = 0; index < video.pitch * video.height; ++index) {
    const std::uint32_t pixel = video.pixels[index];
    const std::uint32_t blue = pixel & 0xFF;
    coloured += blue != ((pixel >> 8) & 0xFF) || blue != ((pixel >> 16) & 0xFF) ? 1 : 0;
  }
  return coloured;
}

} // namespace

TEST_CASE("Level 3 boots and calculates (local)", "[bml3][local]") {
  for (const char* disk : {"none", "mp1802"}) {
    DYNAMIC_SECTION("disk interface " << disk) {
      TestMachine machine("bml3", kModel, {{"disk", std::string(disk)}});
      machine.run(kStartFrames);
      CHECK(shows(machine, "HITACHI LEVEL-3 BASIC Version 1.0"));
      type(machine, "PRINT 6*7\n");
      machine.run(20);
      CHECK(shows(machine, "42"));
      CHECK(machine.lit_pixels() > 300);
      const auto video = machine.session().core().video();
      CHECK(video.height == 240);
      CHECK(video.rows_per_line == 1);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Level 3 interlaces 400 lines (local)", "[bml3][local]") {
  auto sync = kNoDisks;
  sync["columns"] = std::string("80");
  sync["interlace"] = true;
  TestMachine machine("bml3", kModel, sync);
  machine.run(kStartFrames);
  CHECK(shows(machine, "HITACHI LEVEL-3 BASIC"));
  const auto video = machine.session().core().video();
  CHECK(video.height == 480);
  CHECK(video.rows_per_line == 2);
  // A letter's lines come in pairs, one in each field.
  int lit[2] = {0, 0};
  for (int row = 0; row < video.height; ++row) {
    for (const std::uint32_t pixel : video.row(row)) {
      lit[row % 2] += (pixel & 0xFFFFFF) != 0 ? 1 : 0;
    }
  }
  CHECK(lit[0] > 300);
  constexpr int kCursor = 16; // it blinks between the fields
  CHECK(std::abs(lit[0] - lit[1]) <= kCursor);
}

TEST_CASE("Level 3 loads and starts a game (local)", "[bml3][local]") {
  const auto game = kTapes / "Ascend (2022-04-21)(Inufuto)(JP)/Ascend (2022-04-21)(Inufuto)(JP).l3";
  for (const bool accelerate : {true, false}) {
    DYNAMIC_SECTION((accelerate ? "accelerated" : "in real time")) {
      auto sync = kNoDisks;
      sync["accelerate"] = accelerate;
      TestMachine machine("bml3", kModel, sync);
      machine.insert_file("tape", game);
      machine.run(kStartFrames);
      type(machine, "LOADM\n");
      machine.press({"Play Tape"});
      // The first bytes of the program, at 3000h, and the last: the file's own.
      const auto image = cores::testing::read_file(game);
      REQUIRE(image.size() > 0x200);
      const auto loaded = [&] {
        return machine.memory(0x3000, 200) ==
               std::vector<std::uint8_t>(image.begin() + 0xDA, image.begin() + 0xDA + 200);
      };
      CHECK(machine.run_until(loaded, accelerate ? 600 : 3000));
      if (!accelerate) {
        return;
      }
      machine.run(900);
      type(machine, "EXEC\n");
      machine.run(180);
      CHECK_FALSE(shows(machine, "HITACHI"));
      CHECK(coloured_pixels(machine) > 1000);
    }
  }
}

TEST_CASE("Level 3 reads back the tape it writes (local)", "[bml3][local]") {
  TestMachine machine("bml3", kModel, kNoDisks);
  machine.run(kStartFrames);
  type(machine, "10 PRINT 6*7\n");
  machine.press({"Record Tape"});
  type(machine, "SAVE\"A\"\n");
  machine.run(1200);
  machine.press({"Stop Tape"});
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOAD\"A\"\n");
  machine.press({"Play Tape"});
  machine.run(900);
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(shows(machine, "42"));
}

TEST_CASE("Level 3 starts from a disk (local)", "[bml3][local]") {
  TestMachine machine("bml3", kModel);
  machine.insert_file("disk1", kDisks / "insecth.d88");
  machine.run(1200);
  CHECK(shows(machine, "HIT  RETURN Key to START"));
  CHECK(coloured_pixels(machine) > 1000);
}

TEST_CASE("Level 3's Disk BASIC saves and loads (local)", "[bml3][local]") {
  TestMachine machine("bml3", kModel);
  machine.insert_file("disk1", kDisks / "dbu.d88");
  machine.run(900);
  REQUIRE(shows(machine, "LEVEL-3 DISK BASIC"));
  type(machine, "10 PRINT 6*7\nSAVE\"ZZTEST\"\n");
  machine.run(600);
  type(machine, "NEW\nLOAD\"ZZTEST\"\n");
  machine.run(600);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(shows(machine, "42"));
  const auto* bay = machine.session().core().service<emu::MediaBay>();
  const auto written = bay->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "d88");
}

TEST_CASE("Level 3 replays from a state (local)", "[bml3][local]") {
  TestMachine machine("bml3", kModel);
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}

TEST_CASE("Level 3's cassette line", "[bml3]") {
  constexpr int kClock = 1'008'000;
  for (const bool fast : {false, true}) {
    DYNAMIC_SECTION((fast ? "1200 baud" : "600 baud")) {
      devices::Mc6850 sender;
      devices::Mc6850 receiver;
      for (devices::Mc6850* chip : {&sender, &receiver}) {
        chip->write(0, 0x03);
        chip->write(0, 0x51); // a sixteenth of the clock, eight bits and two stop bits
      }
      cores::bml3::TapeWriter writer(kClock);
      cores::bml3::TapeReader reader(kClock);
      writer.set_fast(fast);
      reader.set_fast(fast);
      const std::vector<std::uint8_t> sent = {0x00, 0xFF, 0xA5, 0x3C, 0x01};
      std::vector<std::uint8_t> received;
      std::size_t next = 0;
      std::int64_t clock = 0;
      const std::int64_t end = kClock / (fast ? 1200 : 600) * 11 * 8;
      while (clock < end) {
        clock += 8;
        if (next < sent.size() && !sender.transmit_ready()) {
          sender.write(1, sent[next]);
          ++next;
        }
        writer.run(sender, clock);
        if (const auto bit = reader.run(writer.level(), clock)) {
          receiver.receive_bit(*bit);
        }
        if ((receiver.peek(0) & 1) != 0) {
          received.push_back(receiver.read(1));
        }
      }
      CHECK(received == sent);
    }
  }
}
