// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PMD 85 family: every monitor starts, BASIC answers the keyboard, the memory maps switch as documented, the
// machine cycles wait as they should, tapes load the same with and without acceleration, and states replay.

#include "cores/pmd85/memory.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::pmd85::Memory;
using cores::pmd85::MemoryMap;
using cores::testing::TestMachine;

const std::filesystem::path kLocal = cores::testing::kLocalData / "pmd85";
constexpr int kBootFrames = 450; // the PMD 85-3 and the Alfa 2 test their memory first
constexpr const char* kModels[] = {"pmd85-1",       "pmd85-2",         "pmd85-2a", "pmd85-3",
                                   "didaktik-alfa", "didaktik-alfa-2", "mato"};

std::uint8_t sum(const std::vector<std::uint8_t>& bytes, std::size_t from) {
  return static_cast<std::uint8_t>(std::accumulate(bytes.begin() + static_cast<std::ptrdiff_t>(from), bytes.end(), 0u));
}

// A tape file (.pmd) with one block of memory as its program number 5.
std::vector<std::uint8_t> tape_of(const std::vector<std::uint8_t>& data, std::uint16_t address) {
  std::vector<std::uint8_t> out(16, 0xFF);
  out.insert(out.end(), 16, 0x00);
  out.insert(out.end(), 16, 0x55);
  const auto last = static_cast<std::uint16_t>(data.size() - 1);
  out.insert(out.end(), {0x05, '?', static_cast<std::uint8_t>(address & 0xFF), static_cast<std::uint8_t>(address >> 8),
                         static_cast<std::uint8_t>(last & 0xFF), static_cast<std::uint8_t>(last >> 8)});
  for (const char character : std::string_view("VITRINE ")) {
    out.push_back(static_cast<std::uint8_t>(character));
  }
  out.push_back(sum(out, 48));
  out.insert(out.end(), data.begin(), data.end());
  out.push_back(sum(data, 0));
  return out;
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

std::vector<std::uint8_t> marked_rom(std::size_t size) {
  std::vector<std::uint8_t> rom(size);
  for (std::size_t index = 0; index < size; ++index) {
    rom[index] = static_cast<std::uint8_t>(0x80 | (index >> 10));
  }
  return rom;
}

} // namespace

TEST_CASE("PMD 85 memory after a reset and after the first write to the 8255", "[pmd85]") {
  constexpr std::uint8_t kRomIn = 0xF0;
  SECTION("48K") {
    Memory memory(MemoryMap::k48K, marked_rom(0x1000), false);
    CHECK(memory.read(0x0000) == 0x80);
    CHECK(memory.read(0x2C00) == 0x83);
    memory.write(0x4000, 0x12); // the picture
    CHECK(memory.read(0xC000) == 0x12);
    memory.set_lines(kRomIn);
    CHECK(memory.read(0x0000) == 0x00);
    CHECK(memory.read(0x4000) == 0x00);
    CHECK(memory.read(0x8000) == 0x80);
    CHECK(memory.read(0xA400) == 0x81);
    CHECK(memory.read(0x9000) == 0xFF);
    memory.write(0x8000, 0x34);
    CHECK(memory.read(0x8000) == 0x80);
    memory.reset();
    CHECK(memory.read(0x0000) == 0x80);
  }
  SECTION("PMD 85-2A") {
    Memory memory(MemoryMap::k2A, marked_rom(0x1000), false);
    memory.write(0x0000, 0x11); // under the ROM
    CHECK(memory.read(0x0000) == 0x80);
    memory.set_lines(kRomIn);
    CHECK(memory.read(0x0000) == 0x11);
    memory.write(0x8000, 0x22);
    CHECK(memory.read(0x8000) == 0x80);
    memory.set_lines(0x00);
    CHECK(memory.read(0x8000) == 0x22);
  }
  SECTION("PMD 85-3") {
    Memory memory(MemoryMap::k3, marked_rom(0x2000), false);
    CHECK(memory.read(0x4400) == 0x81);
    memory.write(0x4400, 0x33);
    memory.set_lines(0x10);
    CHECK(memory.read(0x4400) == 0x33);
    CHECK(memory.read(0xE400) == 0x81);
    memory.set_lines(0x00);
    CHECK(memory.read(0xE400) == 0x00);
    memory.set_lines(0x20);
    CHECK(memory.read(0x4400) == 0x81);
  }
  SECTION("256K") {
    Memory memory(MemoryMap::k2A, marked_rom(0x1000), true);
    memory.set_lines(0x00);
    memory.write_bank(0x17); // bank 7 at &4000
    memory.write(0x4000, 0x44);
    memory.write_bank(0x47); // bank 7 at 0, and in the picture
    CHECK(memory.read(0x0000) == 0x44);
    CHECK(memory.picture()[0] == 0x44);
    CHECK(memory.in_picture(0x0000));
    CHECK_FALSE(memory.in_picture(0xC000));
    memory.write_bank(0x00);
    CHECK(memory.read(0x4000) == 0x00);
  }
}

TEST_CASE("PMD 85 monitors start (local)", "[pmd85][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pmd85", model);
      machine.run(kBootFrames);
      CHECK(machine.lit_pixels() > 100);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.0));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("PMD 85 BASIC answers the keyboard (local)", "[pmd85][local]") {
  struct Start {
    const char* model;
    const char* command; // that enters BASIC
  };
  for (const Start& start : {Start{"pmd85-1", "BASIC G\n"}, Start{"pmd85-2", ""}, Start{"pmd85-2a", ""},
                             Start{"pmd85-3", ""}, Start{"didaktik-alfa", "BASIC G\n"},
                             Start{"didaktik-alfa-2", ""}, Start{"mato", "BASIC\n"}}) {
    DYNAMIC_SECTION(start.model) {
      TestMachine machine("pmd85", start.model);
      machine.run(kBootFrames);
      if (std::string_view(start.model) == "didaktik-alfa-2") {
        // its ROM looks at the shift key as it starts, and puts BASIC into memory when it is down
        machine.press({"Reset", "Key Shift"}, 4, 0);
        machine.press({"Key Shift"}, 60, kBootFrames);
      }
      machine.type(start.command, 5, 5);
      machine.run(100);
      machine.type("POKE 28000,42\n", 5, 5);
      machine.run(30);
      CHECK(machine.peek(28000) == 42);
    }
  }
}

TEST_CASE("PMD 85 machine cycles wait for their half of the memory's pair (local)", "[pmd85][local]") {
  TestMachine machine("pmd85", "pmd85-2a", {{"basic_module", false}});
  // The monitor loads the program from tape and is told to run it. Between its two marks it makes 8 x 65536 passes of
  // DCR; JNZ, whose 15 states come to 18 clocks.
  std::vector<std::uint8_t> code = {
      0x01, 0x00, 0x00,             // LXI B,0
      0x16, 0x08,                   // MVI D,8
      0x3E, 0x01, 0x32, 0x00, 0x60, // mark 1
      0x0D, 0xC2, 0x0A, 0x50,       // inner: DCR C; JNZ inner
      0x05, 0xC2, 0x0A, 0x50,       // DCR B; JNZ inner
      0x15, 0xC2, 0x0A, 0x50,       // DCR D; JNZ inner
      0x3E, 0x02, 0x32, 0x00, 0x60, // mark 2
      0x76,                         // HLT
  };
  machine.run(kBootFrames);
  machine.type("MGLD 05\n", 5, 5);
  machine.insert("tape", tape_of(code, 0x5000), "loop.pmd");
  machine.press({"Play Tape"}, 1, 0);
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
  machine.run(30);
  REQUIRE(machine.memory(0x5000, code.size()) == code);
  machine.type("JUMP 5000", 5, 5);
  machine.press({"Key Enter"}, 4, 0);
  REQUIRE(machine.run_until([&] { return machine.peek(0x6000) == 1; }, 100));
  const auto start = machine.session().core().counters().frame;
  REQUIRE(machine.run_until([&] { return machine.peek(0x6000) == 2; }, 400));
  const auto frames = static_cast<int>(machine.session().core().counters().frame - start);
  constexpr int kExpected = 8 * 65536 * 18 / 40960; // 230 frames; without the waits it would be 192
  CHECK(frames >= kExpected - 5); // the key's own frames
  CHECK(frames <= kExpected + 3);
}

TEST_CASE("PMD 85 programs load from tape, accelerated or not (local)", "[pmd85][local]") {
  std::vector<std::uint8_t> data(700);
  for (std::size_t index = 0; index < data.size(); ++index) {
    data[index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
  }
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      std::uint64_t frames[2] = {};
      for (const bool accelerate : {false, true}) {
        INFO((accelerate ? "accelerated" : "in real time"));
        TestMachine machine("pmd85", model, {{"accelerate", accelerate}, {"basic_module", false}});
        machine.run(kBootFrames);
        machine.type("MGLD 05\n", 5, 5);
        machine.insert("tape", tape_of(data, 0x5000), "test.pmd");
        machine.press({"Play Tape"}, 1, 0);
        const auto start = machine.session().core().counters().frame;
        REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
        frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
        machine.run(10);
        CHECK((machine.memory(0x5000, data.size()) == data));
      }
      CHECK(frames[1] < frames[0]);
    }
  }
}

TEST_CASE("PMD 85 games start from tape (local)", "[pmd85][local]") {
  struct Game {
    const char* folder;
    const char* file;
    const char* command;
    const char* model;
  };
  for (const Game& game : {Game{"galaxia", "galaxia (1988)(ceres soft).ptp", "MGLD 00\n", "pmd85-2a"},
                           Game{"fred", "fred (1988)(vbg software).ptp", "MGLD 03\n", "pmd85-2a"},
                           Game{"manicmin", "manic miner (1987)(vbg software).ptp", "MGLD 00\n", "pmd85-1"}}) {
    DYNAMIC_SECTION(game.folder) {
      TestMachine machine("pmd85", game.model, {{"basic_module", false}});
      machine.run(kBootFrames);
      const int prompt = machine.lit_pixels();
      machine.type(game.command, 5, 5);
      machine.insert_file("tape", kLocal / "tapes" / game.folder / game.file);
      machine.press({"Play Tape"}, 1, 0);
      REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 20000));
      machine.run(200);
      CHECK(machine.lit_pixels() > 2 * prompt);
    }
  }
}

TEST_CASE("PMD 85 module slots take the place of BASIC, and go behind it (local)", "[pmd85][local]") {
  TestMachine machine("pmd85", "pmd85-2a");
  auto* module = machine.session().core().service<emu::MemoryDomains>()->find("ROM module");
  REQUIRE(module != nullptr);
  CHECK(module->peek(0) != 0xFF);
  CHECK(module->peek(0x2400) == 0xFF);
  machine.insert("extension", {0x12, 0x34}, "small.rmm");
  machine.insert("module", {0x56}, "own.rmm");
  machine.run(2);
  CHECK(module->peek(0) == 0x56);
  CHECK(module->peek(1) == 0xFF);
  CHECK(module->peek(0x2401) == 0x34);
  CHECK_THROWS(machine.insert("module", std::vector<std::uint8_t>(0x8001), "long.rmm"));
  CHECK_THROWS(machine.insert("extension", std::vector<std::uint8_t>(0x8000), "long.rmm"));
}

TEST_CASE("PMD 85 states round-trip and replay (local)", "[pmd85][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("pmd85", model);
      machine.run(kBootFrames);
      cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
        const bool down = (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}
