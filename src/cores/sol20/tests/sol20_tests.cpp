// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sol-20: its monitors boot and answer the keyboard, tapes load through SOLOS in real time and accelerated,
// recordings read back, programs go into memory, the printer prints and states replay.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kTapes = cores::testing::kLocalData / "s100/sol20";

constexpr std::uint16_t kDisplay = 0xCC00;
constexpr std::size_t kDisplaySize = 1024;
constexpr int kBootFrames = 60;

// The display's memory as text, in the order of its addresses.
std::string screen(TestMachine& machine) {
  constexpr std::uint8_t kLowBits = 0x7F;
  std::string text;
  for (const std::uint8_t byte : machine.memory(kDisplay, kDisplaySize)) {
    const auto character = static_cast<char>(byte & kLowBits);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"});
    } else if (character == '+') {
      machine.press({"Key Pad +"});
    } else if (character == '=') {
      machine.press({"Key Shift", "Key -"});
    } else {
      machine.type(std::string_view(&character, 1));
    }
  }
}

std::vector<std::uint8_t> pattern(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t index = 0; index < size; ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
  }
  return bytes;
}

// A tape with one file on it that isn't a program.
std::vector<std::uint8_t> tape(std::string_view name, std::uint16_t load, const std::vector<std::uint8_t>& data) {
  constexpr std::size_t kBlock = 256;
  std::string text = std::format("SVT1:\nB 1200\nC 50\nH {} C4 {:04X} {:04X} {:04X}\n", name, data.size(), load, load);
  const std::span<const std::uint8_t> all(data);
  for (std::size_t at = 0; at < all.size(); at += kBlock) {
    const auto block = all.subspan(at, std::min(kBlock, all.size() - at));
    text += "D ";
    for (const std::uint8_t byte : block) {
      text += std::format("{:02X}", byte);
    }
    text += std::format("{:02X}\n", devices::cuts_tape_check(block));
  }
  text += "C 20\n";
  return {text.begin(), text.end()};
}

std::uint64_t frame(TestMachine& machine) { return machine.session().core().counters().frame; }

} // namespace

TEST_CASE("Sol-20 personality modules boot to a prompt (local)", "[sol20][local]") {
  for (const char* monitor : {"solos", "consol", "dpmon"}) {
    DYNAMIC_SECTION(monitor) {
      TestMachine machine("sol20", "sol-20", {{"monitor", std::string(monitor)}});
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 5; }, 200)); // a prompt, or CONSOL's cursor alone
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Sol-20 SOLOS answers its commands (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  machine.run(kBootFrames);
  type(machine, "EN 1000\n");
  type(machine, "12 34 AB/\n");
  machine.run(20);
  CHECK(machine.memory(0x1000, 3) == std::vector<std::uint8_t>{0x12, 0x34, 0xAB});
  type(machine, "DU 1000 1002\n");
  machine.run(20);
  CHECK(shows(machine, "1000  12 34 AB"));
}

TEST_CASE("Sol-20 keys: cases, latches, repeating and the restart (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  machine.run(kBootFrames);
  machine.press({"Key Q"});
  CHECK(shows(machine, "Q"));
  machine.press({"Key Upper Case"});
  machine.press({"Key Q"});
  CHECK(shows(machine, "Qq"));
  machine.press_shifted("Key Shift", "Key 1");
  CHECK(shows(machine, "Qq!"));
  machine.press({"Key Z"}, 30);
  CHECK_FALSE(shows(machine, "zz"));
  machine.press({"Key Repeat", "Key Z"}, 30);
  CHECK(shows(machine, "zzzzz"));
  auto* keyboard = machine.session().core().service<emu::OnScreenKeyboard>();
  CHECK(keyboard->lit_keys().empty());
  machine.press({"Key Upper Case"});
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key Upper Case"});
  machine.press({"Key Repeat", "Key Upper Case"});
  machine.run(kBootFrames);
  CHECK_FALSE(shows(machine, "Qq!"));
}

TEST_CASE("Sol-20 tapes load through SOLOS, accelerated or not (local)", "[sol20][local]") {
  const auto data = pattern(600);
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("sol20", "sol-20", {{"accelerate", accelerate}});
    machine.run(kBootFrames);
    machine.insert("tape", tape("DATA", 0x2000, data), "t.svt");
    machine.press({"Play Tape"}, 1, 1);
    type(machine, "GE DATA\n");
    const auto start = frame(machine);
    REQUIRE(machine.run_until([&] { return shows(machine, "2000 0258"); }, 2000));
    frames[accelerate ? 1 : 0] = frame(machine) - start;
    CHECK(machine.memory(0x2000, data.size()) == data);
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("Sol-20 recordings read back, on the second recorder too (local)", "[sol20][local]") {
  for (const bool second : {false, true}) {
    INFO((second ? "second" : "first"));
    const std::string number = second ? " 2" : "";
    TestMachine machine("sol20", "sol-20");
    machine.run(kBootFrames);
    machine.press({"Record Tape" + number}, 1, 1);
    // the monitor's own code is as good as any
    type(machine, second ? "SA TEST/2 C000 C1FF\n" : "SA TEST C000 C1FF\n");
    machine.run(1200);
    machine.press({"Stop Tape" + number}, 1, 1);
    machine.press({"Rewind Tape" + number}, 1, 1);
    machine.press({"Play Tape" + number}, 1, 1);
    type(machine, second ? "GE TEST/2 3000\n" : "GE TEST 3000\n");
    machine.run(1200);
    CHECK(machine.memory(0x3000, 0x200) == machine.memory(0xC000, 0x200));
  }
}

TEST_CASE("Sol-20 software from its tapes runs (local)", "[sol20][local]") {
  struct Title {
    const char* file;
    int pixels; // that it lights at least
  };
  for (const Title& title : {Title{"target.wav", 100}, Title{"pacman.wav", 1000}, Title{"trek80.wav", 1000},
                             Title{"chess.wav", 500}, Title{"io_printer_sw.svt", 100}}) {
    DYNAMIC_SECTION(title.file) {
      TestMachine machine("sol20", "sol-20");
      machine.insert_file("tape", kTapes / title.file);
      machine.run(kBootFrames);
      machine.press({"Play Tape"}, 1, 1);
      type(machine, "XE\n");
      auto* deck = machine.session().core().service<emu::TapeDeckStatus>();
      machine.run(60);
      REQUIRE(machine.run_until([&] { return !deck->playing(); }, 4000));
      machine.run(120);
      // (the printer's program finds no printer to drive, and says so)
      CHECK(shows(machine, "ERROR") == shows(machine, "CONTROLER CHECK"));
      CHECK(machine.lit_pixels() > title.pixels);
    }
  }
}

TEST_CASE("Sol-20 programs go straight into memory (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  // LXI H,CC00; MVI M,'*'; INX H; MVI M,'!'; RET
  constexpr std::string_view kProgram = "ENTER 0100\n0100: 21 00 CC 36 2A 23\n0106: 36 21 C9/\n";
  machine.insert("program", {kProgram.begin(), kProgram.end()}, "t.ent");
  machine.run(kBootFrames + 20);
  CHECK(shows(machine, "*!"));
  type(machine, "DU 0100 0101\n");
  machine.run(20);
  CHECK(shows(machine, "0100  21 00"));
}

TEST_CASE("Sol-20 prints on the parallel port (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  machine.run(kBootFrames);
  type(machine, "SE O=2\n");
  auto* printer = machine.session().core().service<emu::Printer>();
  std::string paper;
  const auto idle = machine.session().make_input();
  auto pressed = machine.session().make_input();
  pressed.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  // the line being typed stays on the screen, what the command says is printed
  type(machine, "DU C000 C001");
  for (int count = 0; count < 60; ++count) {
    machine.session().run_frame(count < 4 ? pressed : idle);
    for (const std::uint8_t byte : printer->printed()) {
      paper += static_cast<char>(byte);
    }
  }
  CHECK(paper.find("00 C3") != std::string::npos);
}

TEST_CASE("Sol-20 picture and speed (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.99).margin(0.02));
  CHECK(machine.session().core().video().height == 240);
  TestMachine european("sol20", "sol-20", {{"field_rate", std::string("50")}});
  CHECK(european.session().core().refresh_rate().to_double() == Catch::Approx(49.99).margin(0.02));
  CHECK(european.session().core().video().height == 288);
}

TEST_CASE("Sol-20 states round-trip and replay (local)", "[sol20][local]") {
  TestMachine machine("sol20", "sol-20");
  machine.insert("tape", tape("DATA", 0x2000, pattern(900)), "t.svt");
  machine.run(kBootFrames);
  machine.press({"Play Tape"}, 1, 1);
  type(machine, "GE DATA\n");
  cores::testing::check_replay(machine, 500, [](int number) -> std::vector<std::string> {
    const bool down = number > 300 && (number / 6) % 3 == 0;
    return down ? std::vector<std::string>{(number / 18) % 2 == 0 ? "Key D" : "Key Return"}
                : std::vector<std::string>{};
  });
}
