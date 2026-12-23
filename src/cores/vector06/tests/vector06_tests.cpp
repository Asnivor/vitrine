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
#include <set>
#include <string>
#include <string_view>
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
  machine.type("POKE 32000,6*7\n", 5, 5);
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
  TestMachine machine("vector06", "vector-06c");
  // The palette's entries 1 and 2 are set through the border colour; then, each frame, the border goes to 2 a fixed
  // number of clocks after the interrupt and back to 1 a line (192 clocks) later.
  std::vector<std::uint8_t> code = {
      0x3E, 0x88, 0xD3, 0x00,             // MVI A,&88; OUT &00: ports A and B out
      0x3E, 0x01, 0xD3, 0x02,             // border 1
      0x3E, 0x07, 0xD3, 0x0C, 0xD3, 0x0C, // red
      0x3E, 0x02, 0xD3, 0x02,             // border 2
      0x3E, 0x38, 0xD3, 0x0C, 0xD3, 0x0C, // green
      0x3E, 0x01, 0xD3, 0x02,             // border 1
      0x76,                               // HLT
      0x01, 0x90, 0x01,                   // LXI B,400
  };
  const auto wait = static_cast<std::uint16_t>(0x0100 + 15 + code.size());
  const auto halt = static_cast<std::uint16_t>(wait - 4);
  // DCX B; MOV A,B; ORA C; JNZ: 8 + 8 + 4 + 12 clocks
  code.insert(code.end(), {0x0B, 0x78, 0xB1, 0xC2, static_cast<std::uint8_t>(wait & 0xFF),
                           static_cast<std::uint8_t>(wait >> 8)});
  code.insert(code.end(), {0x3E, 0x02, 0xD3, 0x02}); // MVI A,2; OUT &02
  code.insert(code.end(), {0x3E, 0x01});             // 8 clocks
  code.insert(code.end(), 43, 0x00);                 // 172 clocks of NOPs; the OUT has 12: 192 in all
  code.insert(code.end(), {0xD3, 0x02, 0xC3, static_cast<std::uint8_t>(halt & 0xFF),
                           static_cast<std::uint8_t>(halt >> 8)});
  machine.insert("program", program(code), "border.rom");
  machine.run(kProgramFrames + 5);
  constexpr std::uint32_t kRed = 0xFFFF0000;
  constexpr std::uint32_t kGreen = 0xFF00FF00;
  // RST 7: 16 clocks; EI 4; RET 12; LXI 12; the loop 400 x 32; MVI 8; and the OUT's third cycle starts 8 in. The CPU
  // leaves HLT up to four clocks after the interrupt.
  constexpr int kClocks = 16 + 4 + 12 + 12 + 400 * 32 + 8 + 8;
  constexpr int kDot = kClocks * 4 + 189 + 16;
  constexpr int kRow = kDot / 768 - 24;
  constexpr int kColumn = kDot % 768 - 125;
  const auto first = [&](int row, std::uint32_t colour) {
    for (int x = 0; x < 624; ++x) {
      if (pixel(machine, x, row) == colour) {
        return x;
      }
    }
    return -1;
  };
  INFO("row " << kRow << " column " << kColumn << " first green " << first(kRow, kGreen));
  CHECK(pixel(machine, 0, kRow - 2) == kRed);
  const int count = static_cast<int>(std::ranges::count(
      machine.session().core().video().pixels + static_cast<std::ptrdiff_t>(kRow) * 624,
      machine.session().core().video().pixels + static_cast<std::ptrdiff_t>(kRow + 2) * 624, kGreen));
  CHECK(count > 0);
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
    CHECK(loaded == image);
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

TEST_CASE("Vector-06C states round-trip and replay (local)", "[vector06][local]") {
  TestMachine machine("vector06", "vector-06c");
  start_basic(machine);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    const bool down = (frame / 6) % 3 == 0;
    return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"} : std::vector<std::string>{};
  });
}
