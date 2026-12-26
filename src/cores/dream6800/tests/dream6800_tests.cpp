// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DREAM 6800: its monitor takes bytes, CHIP-8 and machine code programs run, a tape that it saves loads again, and
// states replay.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::testing;

namespace {

const std::filesystem::path kPrograms = kLocalData / "m6800/dream";

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "dream6800");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

int loudest(TestMachine& machine, int frames) {
  int loudest = 0;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    for (const int sample : machine.session().core().audio().samples) {
      loudest = std::max(loudest, std::abs(sample));
    }
  }
  return loudest;
}

std::vector<std::string> keys(int frame) {
  return frame % 20 < 10 ? std::vector<std::string>{"Key 4"} : std::vector<std::string>{"Key 6"};
}

// Where a tape begins and ends, which the monitor wants at 0002 to 0005 before it saves or loads. After a reset it
// takes an address before any command.
// (A digit after a wait would be read as part of the wait, so the keys are named.)
constexpr std::string_view kTapeBounds =
    "{Key 0}002{Key FN}~6{Key 0}~6{Key 0}{Key 3}{Key 0}{Key 0}{Key 0}{Key 3}{Key 4}{Key 0}~6{Reset}~20{Key 0}000";

constexpr int kBoundsFrames = 280; // the typing takes 220

} // namespace

TEST_CASE("DREAM 6800: every ROM starts, and the monitor puts bytes into the memory", "[dream6800][local]") {
  for (const char* model : {"chipos", "dreamsoft2", "dreamsoft2m"}) {
    INFO(model);
    TestMachine machine("dream6800", model);
    machine.run(30);
    CHECK(machine.lit_pixels() > 20);
    type(machine, "0300{Key FN}~6{Key 0}~6A5{Key 3}{Key C}", 120);
    CHECK(machine.peek(0x0300) == 0xA5);
    CHECK(machine.peek(0x0301) == 0x3C);
  }
  TestMachine machine("dream6800", "chipos");
  check_controls(machine);
}

TEST_CASE("DREAM 6800: Brix plays in CHIP-8, with its bat and its sound", "[dream6800][local]") {
  TestMachine machine("dream6800", "chipos");
  machine.insert_file("program", kPrograms / "brix.c8");
  type(machine, "~30C000{Key FN}~6{Key 3}", 150);
  CHECK(machine.lit_pixels() > 300); // the wall
  const auto before = machine.picture();
  type(machine, "{Key 4*20}", 30);
  CHECK(machine.rows_changed(before) >= 1);
  CHECK(loudest(machine, 600) > 1000); // the ball meets something
  check_replay(machine, 80, keys);
}

TEST_CASE("DREAM 6800: a program in machine code runs from 0200", "[dream6800][local]") {
  TestMachine machine("dream6800", "chipos");
  machine.insert_file("program", kPrograms / "dreaminvaders.bin");
  type(machine, "~30{Key 0}{Key 2}{Key 0}{Key 0}{Key FN}~6{Key 3}", 300);
  CHECK(machine.lit_pixels() > 150);
  const auto before = machine.picture();
  machine.run(200);
  CHECK(machine.rows_changed(before) >= 2); // they march
}

TEST_CASE("DREAM 6800: a program that doesn't fit is refused", "[dream6800][local]") {
  TestMachine machine("dream6800", "chipos", {{"ram", std::string("1")}});
  CHECK_THROWS(machine.insert("program", std::vector<std::uint8_t>(600), "long.c8"));
  machine.insert("program", std::vector<std::uint8_t>(500, 0xEE), "short.c8");
  CHECK(machine.peek(0x0200) == 0xEE);
}

TEST_CASE("DREAM 6800: what is saved to a tape loads into another machine", "[dream6800][local]") {
  std::vector<std::uint8_t> tape;
  std::vector<std::uint8_t> saved;
  {
    TestMachine machine("dream6800", "chipos");
    machine.insert_file("program", kPrograms / "brix.c8");
    machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
    saved = machine.memory(0x0300, 0x40);
    type(machine, "~30" + std::string(kTapeBounds), kBoundsFrames);
    machine.press({"Record Tape"});
    type(machine, "{Key FN}~6{Key 2}", 450);
    machine.press({"Stop Tape"});
    machine.run(5);
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
    REQUIRE(written.has_value());
    tape = written->image;
    CHECK(tape.size() > 2000);
    CHECK(machine.peek(0x0003) == 0x00);
    CHECK(machine.peek(0x0005) == 0x40);
  }
  TestMachine machine("dream6800", "chipos");
  machine.insert("tape", tape, "saved.csw");
  type(machine, "~30" + std::string(kTapeBounds), kBoundsFrames);
  CHECK(machine.memory(0x0300, 0x40) != saved);
  machine.press({"Play Tape"});
  type(machine, "{Key FN}~6{Key 1}", 550);
  CHECK(machine.memory(0x0300, 0x40) == saved);
}
