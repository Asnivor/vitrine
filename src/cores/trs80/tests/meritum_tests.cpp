// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Mera-Elzab's Meritum I and II: the 8255 as its ports are used, the disk unit's side of the ROM's conversation, and
// the machines from their ROMs: BASIC, tape, the printer, the NMI key, and a disk of our own that starts and is
// written.

#include "cores/shared/tests/test_machine.h"
#include "cores/trs80/meritum.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::trs80::MeritumDiskUnit;
using cores::trs80::MeritumPort;

constexpr std::size_t kSectorBytes = 256;
constexpr std::size_t kTrackBytes = 10 * kSectorBytes;

std::string screen(TestMachine& machine) {
  constexpr std::size_t kSize = 64 * 16;
  constexpr std::uint16_t kScreen = 0x3C00;
  std::string text;
  for (const std::uint8_t code : machine.memory(kScreen, kSize)) {
    text += static_cast<char>(code < 0x20 ? code + 0x40 : code); // capitals, whose bit 6 the ROMs leave out
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void wait_for(TestMachine& machine, std::string_view text, int frames = 600) {
  const bool there = machine.run_until([&] { return shows(machine, text); }, frames);
  INFO(screen(machine));
  REQUIRE(there);
  machine.run(10);
}

void to_basic(TestMachine& machine, const std::string& model) {
  wait_for(machine, model == "MeritumI" ? "OBSZAR PAO" : "MEMORY SIZE");
  machine.press({"Key Enter"});
  wait_for(machine, "READY");
}

// A tape as CLOAD reads it: the leader, the sync byte, three D3's, a name and the program's lines.
std::vector<std::uint8_t> basic_tape() {
  constexpr std::uint8_t kSync = 0xA5;
  constexpr std::uint8_t kBasic = 0xD3;
  constexpr std::uint8_t kPrint = 0xB2;
  std::vector<std::uint8_t> tape(256, 0);
  tape.insert(tape.end(), {kSync, kBasic, kBasic, kBasic, 'T'});
  // 10 PRINT "TASMA", at &42E9
  tape.insert(tape.end(), {0xF7, 0x42, 10, 0, kPrint, ' ', '"', 'T', 'A', 'S', 'M', 'A', '"', 0, 0, 0, 0});
  return tape;
}

// Our own disk in single density: its first sector reads the fourth of track 1 onto the screen by the ROM's entry
// &3006, writes that to the first of track 2 by &300C, and puts the two statuses below.
std::vector<std::uint8_t> test_disk() {
  constexpr std::size_t kTracks = 40;
  std::vector<std::uint8_t> disk(kTracks * kTrackBytes, 0xE5);
  constexpr std::uint8_t kBoot[] = {
      0x31, 0x00, 0x42,       // LD SP,4200
      0x01, 0x00, 0x00,       // LD BC,0
      0x11, 0x03, 0x01,       // LD DE,0103: track 1, the fourth sector
      0x21, 0x00, 0x3C,       // LD HL,3C00
      0xCD, 0x06, 0x30,       // CALL 3006
      0xC6, 0x30,             // ADD A,'0'
      0x32, 0x00, 0x3E,       // LD (3E00),A
      0x01, 0x00, 0x00,       // LD BC,0
      0x11, 0x00, 0x02,       // LD DE,0200: track 2, the first
      0x21, 0x00, 0x3C,       // LD HL,3C00
      0xCD, 0x0C, 0x30,       // CALL 300C
      0xC6, 0x30,             // ADD A,'0'
      0x32, 0x01, 0x3E,       // LD (3E01),A
      0x18, 0xFE,             // JR here
  };
  std::copy(std::begin(kBoot), std::end(kBoot), disk.begin());
  constexpr std::string_view kText = "FROM THE DISK";
  const auto sector = disk.begin() + kTrackBytes + 3 * kSectorBytes;
  std::fill_n(sector, kSectorBytes, static_cast<std::uint8_t>(' '));
  std::copy(kText.begin(), kText.end(), sector);
  return disk;
}

std::vector<std::uint8_t> answers(MeritumDiskUnit& unit) {
  constexpr int kLongest = 1'000'000;
  std::vector<std::uint8_t> out;
  for (int cycles = 0; cycles < kLongest; cycles += 100) {
    unit.run(100);
    if (unit.has_byte()) {
      out.push_back(unit.take());
    }
  }
  return out;
}

void send(MeritumDiskUnit& unit, std::initializer_list<std::uint8_t> bytes) {
  for (const std::uint8_t byte : bytes) {
    unit.receive(byte);
  }
}

} // namespace

TEST_CASE("Meritum: the port to the disk unit shakes hands", "[trs80][meritum]") {
  constexpr std::uint8_t kReady = 0x01;
  constexpr std::uint8_t kWaiting = 0x08;
  MeritumPort port;
  for (const std::uint8_t control : std::initializer_list<std::uint8_t>{0xB4, 0x09, 0x05}) { // as the ROM sets it up
    port.write_control(control);
  }
  CHECK((port.read_c() & (kReady | kWaiting)) == kReady);
  port.write_b(0x16);
  CHECK((port.read_c() & kReady) == 0);
  CHECK(port.output_full());
  CHECK(port.acknowledge() == 0x16);
  CHECK((port.read_c() & kReady) != 0);
  port.strobe(0x05);
  CHECK((port.read_c() & kWaiting) != 0);
  CHECK(port.read_a() == 0x05);
  CHECK((port.read_c() & kWaiting) == 0);
}

TEST_CASE("Meritum: the disk unit answers the ROM's commands", "[trs80][meritum]") {
  constexpr std::int64_t kClock = 2'500'000;
  devices::FloppyDrive drive;
  drive.disk = std::make_shared<devices::FluxDisk>(devices::load_trs80_disk(test_disk(), "test.jv1", true));
  MeritumDiskUnit unit(kClock, [&](int number) { return number == 0 ? &drive : nullptr; });

  CHECK(answers(unit) == std::vector<std::uint8_t>{0x05}); // it is there
  send(unit, {0x16, 0x06});
  CHECK(answers(unit).empty());

  send(unit, {0x05});
  CHECK(answers(unit).size() == 1);
  send(unit, {0x06, 0x00, 1, 4}); // unit 0, track 1, the fourth sector
  const auto read = answers(unit);
  REQUIRE(read.size() == kSectorBytes + 1);
  CHECK(std::string(read.begin(), read.begin() + 4) == "FROM");
  CHECK(read.back() == 0);
  CHECK(drive.current_cylinder() == 1);

  send(unit, {0x05, 0x06, 0x01, 1, 4}); // a drive that isn't there: the bytes come all the same
  const auto none = answers(unit);
  REQUIRE(none.size() == kSectorBytes + 1);
  CHECK(none.back() != 0);

  send(unit, {0x07, 0x06, 0x00, 5, 1});
  for (std::size_t index = 0; index < kSectorBytes; ++index) {
    unit.receive(static_cast<std::uint8_t>(index));
  }
  CHECK(answers(unit).back() == 0);
  send(unit, {0x05, 0x06, 0x00, 5, 1});
  const auto back = answers(unit);
  REQUIRE(back.size() == kSectorBytes + 1);
  CHECK(back[200] == 200);

  drive.disk->write_protected = true;
  send(unit, {0x07, 0x06, 0x00, 5, 1});
  for (std::size_t index = 0; index < kSectorBytes; ++index) {
    unit.receive(0);
  }
  CHECK(answers(unit).back() != 0);
}

TEST_CASE("Meritum: BASIC answers a typed line", "[trs80][meritum][local]") {
  for (const std::string model : {"MeritumI", "MeritumII"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("trs80", model);
      to_basic(machine, model);
      CHECK(shows(machine, "MERA ELZAB-ITM"));
      machine.type("PRINT 6000 7\n");
      wait_for(machine, " 60007");
      machine.type("PRINT MEM\n");
      machine.run(20);
      INFO(screen(machine));
      CHECK(shows(machine, model == "MeritumI" ? " 15" : " 48"));
      CHECK(machine.lit_pixels() > 500);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Meritum: CLOAD reads a tape, and a tape of its own", "[trs80][meritum][local]") {
  for (const std::string model : {"MeritumI", "MeritumII"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("trs80", model);
      to_basic(machine, model);
      machine.insert("tape", basic_tape(), "t.cas");
      machine.type("CLOAD\n");
      machine.run(900);
      machine.type("RUN\n");
      wait_for(machine, "TASMA");

      auto* deck = machine.session().core().service<emu::TapeDeckStatus>();
      const auto blank = deck->blank_tape();
      REQUIRE(blank.has_value());
      machine.insert("tape", blank->image, "blank." + blank->extension);
      machine.session().core().service<emu::MediaBay>()->select(machine.slot("tape"), 1);
      machine.press({"Record Tape"});
      machine.type("CSAVE");
      machine.press_shifted("Key Shift", "Key 2");
      machine.type("A");
      machine.press_shifted("Key Shift", "Key 2");
      machine.type("\n");
      machine.run(600);
      machine.press({"Stop Tape"});
      const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 1);
      REQUIRE(written.has_value());

      TestMachine second("trs80", model);
      to_basic(second, model);
      second.insert("tape", written->image, "own." + written->extension);
      second.type("CLOAD\n");
      second.run(900);
      second.type("RUN\n");
      wait_for(second, "TASMA");
    }
  }
}

TEST_CASE("Meritum: programs saved by a real one load (local)", "[trs80][meritum][local]") {
  const auto folder = cores::testing::kLocalData / "meritum/mcbx";
  constexpr std::array<const char*, 2> kPrograms = {"FIGURY/04 - FIGURY.wav", "RUCH/02 - RUCH.wav"};
  for (const char* const file : kPrograms) {
    DYNAMIC_SECTION(file) {
      TestMachine machine("trs80", "MeritumI");
      to_basic(machine, "MeritumI");
      machine.insert_file("tape", folder / file);
      machine.type("CLOAD\n");
      machine.run(1800);
      machine.type("RUN\n");
      wait_for(machine, "N A C I S N I J"); // in wide letters, with a gap after each
    }
  }
}

TEST_CASE("Meritum: LPRINT prints", "[trs80][meritum][local]") {
  for (const std::string model : {"MeritumI", "MeritumII"}) {
    for (const bool parallel : {false, true}) {
      DYNAMIC_SECTION(model << (parallel ? ", parallel" : ", serial")) {
        TestMachine machine("trs80", model, {{"printer", true}});
        if (parallel) {
          if (model == "MeritumI") {
            continue; // its ROM has no key for it
          }
          machine.press({"Key P"}, 30);
        }
        to_basic(machine, model);
        machine.type("LPRINT 6000");
        std::string paper;
        auto* printer = machine.session().core().service<emu::Printer>();
        REQUIRE(printer != nullptr);
        for (int frame = 0; frame < 200; ++frame) { // each frame has its own part of what is printed
          machine.press(frame < 4 ? std::initializer_list<std::string>{"Key Enter"} : std::initializer_list<std::string>{}, 1, 0);
          const auto printed = printer->printed();
          paper.append(printed.begin(), printed.end());
        }
        CHECK(paper.find("6000") != std::string::npos);
      }
    }
  }
}

TEST_CASE("Meritum: the NMI key stops a program, once it has been down for a while", "[trs80][meritum][local]") {
  TestMachine machine("trs80", "MeritumI");
  to_basic(machine, "MeritumI");
  machine.type("CLS\n");
  machine.type("1 GOTO 1\n");
  machine.type("RUN\n");
  machine.run(20);
  const auto prompts = [&] {
    const std::string text = screen(machine);
    int count = 0;
    for (std::size_t at = text.find("READY"); at != std::string::npos; at = text.find("READY", at + 1)) {
      ++count;
    }
    return count;
  };
  const int before = prompts();
  machine.press({"Key NMI"}, 1, 30); // a frame is 20 ms, and the counter takes 26
  CHECK(prompts() == before);
  machine.press({"Key NMI"}, 5, 30);
  INFO(screen(machine));
  CHECK(prompts() != before);
}

TEST_CASE("Meritum II: a disk of our own starts, and is written", "[trs80][meritum][local]") {
  TestMachine machine("trs80", "MeritumII");
  machine.insert("disk", test_disk(), "test.jv1");
  wait_for(machine, "FROM THE DISK");
  machine.run(60);
  constexpr std::uint16_t kStatuses = 0x3E00;
  CHECK(machine.peek(kStatuses) == '0');
  CHECK(machine.peek(kStatuses + 1) == '0');
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk"), 0);
  REQUIRE(written.has_value());
  const auto at = written->image.begin() + 2 * kTrackBytes;
  CHECK(std::string(at, at + 4) == "FROM");
}

TEST_CASE("Meritum: a run replays from a savestate", "[trs80][meritum][local]") {
  for (const std::string model : {"MeritumI", "MeritumII"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("trs80", model);
      if (model == "MeritumII") {
        machine.insert("disk", test_disk(), "test.jv1");
      }
      cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
        return frame % 20 < 5 ? std::vector<std::string>{"Key Enter"} : std::vector<std::string>{};
      });
    }
  }
}
