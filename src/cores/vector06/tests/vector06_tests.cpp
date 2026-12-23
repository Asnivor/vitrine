// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Vector-06C: its boot ROMs start, BASIC answers the keyboard, programs run from memory, tape and disk, the
// picture changes at the right dot, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kLocal = cores::testing::kLocalData / "vector06";
constexpr int kBootFrames = 150;   // the boot ROM has cleared the memory and looks at the tape
constexpr int kProgramFrames = 101; // a program put into memory has just started
constexpr std::uint16_t kRstSeven = 0x38;

// A program as a .rom: `code` at &0100. It gives &0038 a routine that only returns.
std::vector<std::uint8_t> program(const std::vector<std::uint8_t>& code) {
  // DI; LXI SP,&0100; MVI A,&FB; STA &0038; MVI A,&C9; STA &0039; EI
  std::vector<std::uint8_t> out = {0xF3, 0x31, 0x00, 0x01, 0x3E, 0xFB, 0x32, 0x38, 0x00,
                                   0x3E, 0xC9, 0x32, 0x39, 0x00, 0xFB};
  out.insert(out.end(), code.begin(), code.end());
  return out;
}

std::uint32_t pixel(TestMachine& machine, int x, int y) {
  const auto video = machine.session().core().video();
  return video.pixels[static_cast<std::ptrdiff_t>(y) * video.pitch + x];
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// The loudest swing of a frame's sound.
int loudness(TestMachine& machine) {
  const auto samples = machine.session().core().audio().samples;
  REQUIRE_FALSE(samples.empty());
  const auto [low, high] = std::ranges::minmax_element(samples);
  return *high - *low;
}

// ВВОД or СБР with БЛК, as a user holds them.
void press_start_rom(TestMachine& machine) { machine.press({"Key Lock", "Key Load"}, 4, 0); }
void press_start_program(TestMachine& machine) { machine.press({"Key Lock", "Key Reset"}, 4, 1); }

// The universal ROM's BASIC, with F3 held through a reset.
void start_basic(TestMachine& machine) {
  machine.run(20);
  machine.press({"Key F3", "Key Lock", "Key Load"}, 4, 0);
  machine.press({"Key F3"}, 150, 100);
  press_start_program(machine);
  machine.run(150);
}

} // namespace

TEST_CASE("Vector-06C boot ROMs start (local)", "[vector06][local]") {
  for (const char* rom : {"unboot32k", "unboot2k", "coman", "bootbyte", "bootos", "boot512"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("vector06", "vector-06c", {{"rom", std::string(rom)}});
      machine.run(kBootFrames);
      CHECK(machine.lit_pixels() > 500);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Vector-06C picture timing (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  // 312 lines of 768 dots at 12 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.0801));
  const auto video = machine.session().core().video();
  CHECK(video.width == 624);
  CHECK(video.height == 288);
}

TEST_CASE("Vector-06C BASIC answers the keyboard (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  start_basic(machine);
  machine.type("POKE 32000,42\n", 5, 5);
  machine.run(30);
  CHECK(machine.peek(32000) == 42);
}

TEST_CASE("Vector-06C programs go straight into memory (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  // MVI A,&5A; STA &9000; HLT; JMP to the HLT
  machine.insert("program", program({0x3E, 0x5A, 0x32, 0x00, 0x90, 0x76, 0xC3, 0x14, 0x01}), "test.rom");
  machine.run(kProgramFrames + 5);
  CHECK(machine.peek(0x9000) == 0x5A);
  CHECK(machine.peek(kRstSeven) == 0xFB);
  // СБР and БЛК start it again, ВВОД and БЛК the ROM
  machine.session().core().service<emu::MemoryDomains>()->find("RAM")->poke(0x9000, 0);
  press_start_program(machine);
  machine.run(3);
  CHECK(machine.peek(0x9000) == 0x5A);
  press_start_rom(machine);
  machine.run(kBootFrames);
  CHECK(machine.peek(0x9000) != 0x5A);
  CHECK_THROWS(machine.insert("program", std::vector<std::uint8_t>(65400), "long.rom"));
}

TEST_CASE("Vector-06C border changes at the dot its instruction reaches (local)", "[vector06][local]") {
  // BORD2 rewrites the border colour in mid-line, twice, on the sixteen lines above its ruler. The figures are from the
  // picture that its author publishes with it, which is drawn two dots at a time; dots count from the picture's edge.
  TestMachine machine("vector06", "vector-06c");
  machine.insert_file("program", kLocal / "testroms" / "bord2.rom");
  machine.run(600);
  const auto changes = [&](int row) {
    std::vector<int> found;
    for (int x = 1; x < 624; ++x) {
      if (pixel(machine, x, row) != pixel(machine, x - 1, row)) {
        found.push_back(x - 56);
      }
    }
    return found;
  };
  for (int row = 0; row < 16; ++row) {
    INFO("row " << row);
    const auto found = changes(row);
    REQUIRE(found.size() == 2);
    CHECK(std::abs(found[0] - (row % 2 == 0 ? 84 : 106)) <= 2);
    CHECK(std::abs(found[1] - (row % 2 == 0 ? 250 : 228)) <= 2);
  }
}

TEST_CASE("Vector-06C programs load from tape, accelerated or not (local)", "[vector06][local]") {
  std::vector<std::uint8_t> code(700);
  for (std::size_t index = 0; index < code.size(); ++index) {
    code[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
  }
  const auto image = program(code);
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("vector06", "vector-06c", {{"accelerate", accelerate}});
    machine.press({"Key F1", "Key Lock", "Key Load"}, 4, 0); // F1: from tape
    machine.press({"Key F1"}, 100, 20);
    machine.insert("tape", image, "test.rom");
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
    std::vector<std::uint8_t> loaded(image.size());
    for (std::size_t index = 0; index < loaded.size(); ++index) {
      loaded[index] = ram->peek(0x0100 + index);
    }
    CHECK((loaded == image));
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("Vector-06C recordings of the real thing load (local)", "[vector06][local]") {
  const std::string name = "Undefined 2023 (2023-08)(SVO - ivagor)";
  const auto demos = kLocal / "tosec";
  const auto wav =
      demos / "USSR Vector-06C - Demos - [WAV] (TOSEC-v2024-01-15)" / name / (name + ".wav");
  const auto rom = demos / "USSR Vector-06C - Demos - [ROM] (TOSEC-v2024-01-15)" / name / (name + ".rom");
  TestMachine machine("vector06", "vector-06c");
  machine.press({"Key F1", "Key Lock", "Key Load"}, 4, 0);
  machine.press({"Key F1"}, 100, 20);
  machine.insert_file("tape", wav);
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
  const auto image = cores::testing::read_file(rom);
  auto* ram = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  bool same = !image.empty();
  for (std::size_t index = 0; index < image.size(); ++index) {
    same = same && ram->peek(0x0100 + index) == image[index];
  }
  CHECK(same);
  press_start_program(machine);
  machine.run(200);
  CHECK(colours_of(machine).size() > 4);
}

TEST_CASE("Vector-06C games start from disk (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  machine.insert_file("disk1", kLocal / "disks" / "cdpacman.fdd");
  machine.run(300); // the boot ROM finds the disk by itself
  press_start_program(machine);
  REQUIRE(machine.run_until([&] { return colours_of(machine).size() >= 8; }, 1500)); // its title picture
}

TEST_CASE("Vector-06C sound boards are heard when fitted (local)", "[vector06][local]") {
  // a tone on the AY's channel A: registers 7, 0, 1 and 8 through ports &15 and &14
  constexpr std::pair<int, int> kRegisters[] = {{0x07, 0x3E}, {0x00, 0x80}, {0x01, 0x00}, {0x08, 0x0F}};
  std::vector<std::uint8_t> tone;
  for (const auto& [reg, value] : kRegisters) {
    for (const int byte : {0x3E, reg, 0xD3, 0x15, 0x3E, value, 0xD3, 0x14}) {
      tone.push_back(static_cast<std::uint8_t>(byte));
    }
  }
  tone.insert(tone.end(), {0x76, 0xC3, 0x2F, 0x01});
  // the second 8255's port A as an output, and a saw on it: MVI A,&80; OUT 4; then OUT 7; ADI &08; JMP
  const std::vector<std::uint8_t> saw = {0x3E, 0x80, 0xD3, 0x04, 0xD3, 0x07, 0xC6, 0x08, 0xC3, 0x13, 0x01};
  const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> boards = {{"ay", tone}, {"covox", saw}};
  for (const auto& [setting, code] : boards) {
    for (const bool fitted : {true, false}) {
      DYNAMIC_SECTION(setting << (fitted ? " fitted" : " left out")) {
        TestMachine machine("vector06", "vector-06c", {{setting, fitted}});
        machine.insert("program", program(code), "sound.rom");
        machine.run(kProgramFrames + 50);
        CHECK((loudness(machine) > 1000) == fitted);
      }
    }
  }
}

TEST_CASE("Vector-06C ROM modules load with F2 held (local)", "[vector06][local]") {
  std::vector<std::uint8_t> module(0x2000);
  for (std::size_t address = 0x100; address < module.size(); ++address) {
    module[address] = static_cast<std::uint8_t>(address * 7 + (address >> 8));
  }
  module[0x1FFE] = 0x55; // by which the boot ROM knows its size
  module[0x1FFF] = 0xAA;
  TestMachine machine("vector06", "vector-06c");
  machine.insert("rommodule", module, "module.bin");
  machine.press({"Key F2"}, 200, 300);
  bool same = true;
  for (std::uint16_t address = 0x0100; address < 0x1F00; ++address) {
    same = same && machine.peek(address, "RAM") == module[address]; // the boot ROM is still in front of it
  }
  CHECK(same);
}

TEST_CASE("Vector-06C states round-trip and replay (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  start_basic(machine);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    const bool down = (frame / 6) % 3 == 0;
    return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"} : std::vector<std::string>{};
  });
}
