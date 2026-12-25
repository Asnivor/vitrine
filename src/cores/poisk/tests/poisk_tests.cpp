// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kDisks = kLocalData / "pcrel/disks";

// A line of the text screen, without its colours. The Poisk's ROM keeps no such thing: it draws the letters.
std::string text_line(TestMachine& machine, int line, int columns) {
  std::string text;
  for (int column = 0; column < columns; ++column) {
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>((line * columns + column) * 2), "Video RAM"));
  }
  return text;
}

bool on_screen(TestMachine& machine, std::string_view words, int columns = 80) {
  constexpr int kTextLines = 25;
  for (int line = 0; line < kTextLines; ++line) {
    if (text_line(machine, line, columns).find(words) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool in_memory(TestMachine& machine, std::string_view words, std::uint16_t from, std::size_t length) {
  const std::vector<std::uint8_t> memory = machine.memory(from, length);
  return std::ranges::search(memory, words).begin() != memory.end();
}

// The test machine's keys, and three marks that are shifted on them.
void type(TestMachine& machine, std::string_view text) {
  for (const char mark : text) {
    const char* key = mark == '"' ? "Key '" : mark == ':' ? "Key ;" : mark == '+' ? "Key =" : nullptr;
    if (key != nullptr) {
      machine.press({"Key Left Shift", key});
    } else {
      machine.type(std::string_view(&mark, 1));
    }
  }
}

} // namespace

TEST_CASE("Poisk: the ROM starts and offers a tape or a cartridge", "[poisk][local]") {
  TestMachine machine("poisk", "poisk1");
  machine.run(700);
  CHECK(machine.lit_pixels() > 1000);
  check_controls(machine);
}

TEST_CASE("Poisk: the maker's test cartridge finds its input and output right", "[poisk][local]") {
  TestMachine passed("poisk", "poisk1", {{"test_cartridge", std::string("io")}});
  // Seven pictures say what was tested, and a paw follows each that passed; the last test draws numbers.
  passed.run(600);
  const int early = passed.lit_pixels();
  passed.run(2400);
  CHECK(passed.lit_pixels() > early + 5000);
}

TEST_CASE("Poisk: a disk of its own starts, and a PC's in a drive of 40 tracks", "[poisk][local]") {
  TestMachine own("poisk", "poisk1");
  own.insert_file("drive_a", kDisks / "poisk-ots14.imd");
  own.run(700);
  CHECK(own.lit_pixels() > 15000);

  TestMachine dos("poisk", "poisk1", {{"drives", std::string("360")}});
  dos.insert_file("drive_a", kDisks / "msdos211.img");
  dos.run(1100);
  CHECK(in_memory(dos, "Command v. 2.11", 0x500, 0xFB00));
}

TEST_CASE("Poisk: a run goes on from a savestate as it went", "[poisk][local]") {
  TestMachine machine("poisk", "poisk1");
  machine.insert_file("drive_a", kDisks / "poisk-ots14.imd");
  check_replay(machine, 1000, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key Space"} : std::vector<std::string>{};
  });
}

TEST_CASE("MS 1502: the maker's ROM and its BASIC", "[poisk][local]") {
  TestMachine machine("poisk", "ms1502", {{"rom_ms1502", std::string("5.2")}, {"ram_ms1502", std::string("96")}});
  machine.run(700);
  machine.press({"Key Enter"}); // its memory test is over; a picture with music follows
  machine.run(200);
  machine.press({"Key Enter"});
  machine.run(200);
  type(machine, "B\n");
  machine.run(120);
  type(machine, "PRINT 1300+37\n");
  machine.run(60);
  CHECK(on_screen(machine, " 1337", 40));
  check_controls(machine);
}

TEST_CASE("MS 1502: SF-DOS starts by itself", "[poisk][local]") {
  TestMachine machine("poisk", "ms1502", {{"ram_ms1502", std::string("608")}});
  machine.insert_file("drive_a", kDisks / "ms1502-sfdos.ima");
  CHECK(machine.run_until([&] { return on_screen(machine, "SF_SHELL.COM"); }, 4000));
}

TEST_CASE("MS 1502: a BASIC program saved to tape loads into a fresh machine and runs", "[poisk][local]") {
  const auto basic = [](TestMachine& machine) {
    REQUIRE(machine.run_until([&] { return on_screen(machine, "BIOS(R)"); }, 1500));
    machine.run(900); // it gives up looking for a disk
    type(machine, "B\n");
    machine.run(120);
  };
  std::vector<std::uint8_t> tape;
  {
    TestMachine machine("poisk", "ms1502", {{"ram_ms1502", std::string("96")}});
    machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
    basic(machine);
    type(machine, "10 PRINT 1300+37\n");
    machine.press({"Record Tape"});
    type(machine, "SAVE \"T\"\n");
    machine.run(900);
    machine.press({"Stop Tape"});
    machine.run(5);
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
    REQUIRE(written.has_value());
    tape = written->image;
  }
  TestMachine machine("poisk", "ms1502", {{"ram_ms1502", std::string("96")}});
  machine.insert("tape", tape, "t.csw");
  basic(machine);
  type(machine, "LOAD \"CAS1:\",R\n");
  machine.press({"Play Tape"});
  CHECK(machine.run_until([&] { return on_screen(machine, " 1337"); }, 2000));
}

TEST_CASE("MS 1502: a run goes on from a savestate as it went", "[poisk][local]") {
  TestMachine machine("poisk", "ms1502", {{"ram_ms1502", std::string("96")}});
  machine.insert_file("drive_a", kDisks / "ms1502-ots14.imd");
  check_replay(machine, 1500, [](int frame) -> std::vector<std::string> {
    return frame % 60 < 5 ? std::vector<std::string>{"Key Space"} : std::vector<std::string>{};
  });
}
