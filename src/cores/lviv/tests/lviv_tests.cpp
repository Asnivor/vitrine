// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PK-01 Lviv: its ROMs boot and answer the keyboard, recordings load in real time and accelerated and read back,
// games start, and states replay.

#include "cores/lviv/lvt.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kTapes = cores::testing::kLocalData / "lviv/tapes";
constexpr int kStartFrames = 400; // the picture BASIC starts with

// Types on the machine's keys, with the shifted characters the tests need.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    switch (character) {
    case '"':
      machine.press_shifted("Key Shift", "Key 2", 5, 5);
      break;
    case '*':
      machine.press_shifted("Key Shift", "Key :", 5, 5);
      break;
    default:
      machine.type(std::string(1, character), 5, 5);
      break;
    }
  }
}

std::vector<std::uint8_t> recording(std::uint8_t kind, std::string_view name, const std::vector<std::uint8_t>& bytes) {
  constexpr std::string_view kSignature = "LVOV/2.0/";
  std::vector<std::uint8_t> file(kSignature.begin(), kSignature.end());
  file.push_back(kind);
  file.insert(file.end(), name.begin(), name.end());
  file.insert(file.end(), bytes.begin(), bytes.end());
  return file;
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("PK-01 Lviv recordings become BASIC's tape signal", "[lviv]") {
  const auto file = recording(cores::lviv::Recording::kMachineCode, "T     ", std::vector<std::uint8_t>(100, 0));
  const auto all = cores::lviv::read_lvt(file);
  REQUIRE(all.size() == 1);
  const auto& read = all.front();
  CHECK(read.name == "T     ");
  CHECK(read.data.size() == 100);
  const auto blocks = cores::lviv::tape_blocks(read);
  REQUIRE(blocks.size() == 2);
  // a leader of 1280 ones, then for each byte nine 0s and two 1s; a bit is 1.26 ms, or 1.22 for a 1
  const auto length = std::accumulate(blocks[1].periods.begin(), blocks[1].periods.end(), std::int64_t{0});
  CHECK(static_cast<double>(length) / 3.5e6 ==
        Catch::Approx(1280 * 0.001224 + 100 * (9 * 0.001258 + 2 * 0.001224)).epsilon(0.01));
  CHECK_THROWS_AS(cores::lviv::read_lvt(std::vector<std::uint8_t>(100)), devices::TapeFormatError);
}

TEST_CASE("PK-01 Lviv: a program's parts make one tape, BASIC's extension first", "[lviv]") {
  using cores::lviv::Recording;
  const std::vector<std::uint8_t> bytes(20, 0);
  const auto first = recording(Recording::kBasic, "GAME  ", bytes);
  const auto second = recording(Recording::kMachineCode, "PART2 ", bytes);
  const auto extension = recording(Recording::kMachineCode, "ras{ir", bytes);
  using Files = std::vector<emu::NamedFile>;
  const auto names = [](const std::optional<std::vector<std::uint8_t>>& tape) {
    std::string list;
    if (tape) {
      for (const auto& part : cores::lviv::read_lvt(*tape)) {
        list += part.name;
      }
    }
    return list;
  };
  CHECK(names(cores::lviv::join_parts(Files{{"game.lv0", second}, {"game.lvt", first}})) == "GAME  PART2 ");
  // the extension that a program wants: the second one if it reads the keyboard with FRE(8)
  const auto other = recording(Recording::kMachineCode, "RAS{IR", bytes);
  const auto reader = recording(Recording::kBasic, "KEYS  ", {'A', 0xCB, 0xD4, '(', '8', ')'});
  const auto with = [&](const std::vector<std::uint8_t>& program) {
    return names(
        cores::lviv::join_parts(Files{{"game.lvr", program}, {"RASHIR.LVT", extension}, {"rashir2.lvt", other}}));
  };
  CHECK(with(first) == "ras{irGAME  ");
  CHECK(with(reader) == "RAS{IRKEYS  ");
  CHECK(names(cores::lviv::join_parts(Files{{"game.lvr", reader}, {"rashir.lvt", extension}})) == "ras{irKEYS  ");
  CHECK_FALSE(cores::lviv::join_parts(Files{{"game.lvt", first}, {"other.lvt", second}}));
  CHECK_FALSE(cores::lviv::join_parts(Files{{"game.lvt", first}}));
}

TEST_CASE("PK-01 Lviv BASIC boots and calculates (local)", "[lviv][local]") {
  for (const char* rom : {"1", "2", "p"}) {
    DYNAMIC_SECTION("ROM " << rom) {
      const bool prototype = std::string_view(rom) == "p";
      TestMachine machine("lviv", prototype ? "prototype" : "pk-01", {{"rom", std::string(rom)}});
      machine.run(kStartFrames);
      if (prototype) {
        machine.press({"Key F3"}); // from its monitor to BASIC
        machine.run(100);
      }
      CHECK(machine.lit_pixels() > 1000);
      type(machine, "POKE 40000,6*7\n");
      machine.run(20);
      CHECK(machine.peek(40000) == 42);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("PK-01 Lviv PPI printer lines send bytes (local)", "[lviv][local]") {
  TestMachine machine("lviv", "pk-01");
  machine.run(kStartFrames);
  constexpr std::uint16_t kProgram = 0x8000;
  constexpr std::array<std::uint8_t, 13> program = {
      0x3E, 0x42,      // MVI A,$42
      0xD3, 0xC0,      // OUT (C0),A
      0x3E, 0x04,      // MVI A,$04
      0xD3, 0xC2,      // OUT (C2),A
      0x3E, 0x00,      // MVI A,$00
      0xD3, 0xC2, 0x76 // OUT (C2),A; HLT
  };
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->main_memory();
  for (std::size_t index = 0; index < program.size(); ++index) {
    memory->poke(kProgram + index, program[index]);
  }
  REQUIRE(machine.session().core().service<emu::Debuggable>()->set_register("PC", kProgram));
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string printed;
  for (int frame = 0; frame < 3; ++frame) {
    machine.run(1);
    printed.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(printed.find('B') != std::string::npos);
}

TEST_CASE("PK-01 Lviv picture timing (local)", "[lviv][local]") {
  TestMachine machine("lviv", "pk-01");
  // 320 lines of 64 us
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(48.828125));
  const auto video = machine.session().core().video();
  CHECK(video.width == 260);
  CHECK(video.height == 288);
}

TEST_CASE("PK-01 Lviv recordings load, accelerated or not (local)", "[lviv][local]") {
  constexpr std::uint16_t kLoad = 0x6000;
  constexpr std::size_t kSize = 600;
  std::vector<std::uint8_t> bytes = {0x00, 0x60, 0x57, 0x62, 0x00, 0x60}; // first, last and start address
  for (std::size_t index = 0; index < kSize; ++index) {
    bytes.push_back(static_cast<std::uint8_t>(index * 37 + (index >> 5)));
  }
  const auto file = recording(cores::lviv::Recording::kMachineCode, "T     ", bytes);
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("lviv", "pk-01", {{"accelerate", accelerate}});
    machine.run(kStartFrames);
    machine.insert("tape", file, "t.lvt");
    type(machine, "BLOAD\"\"");
    machine.press({"Key Enter"}, 5, 5);
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    const int index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(60);
    loaded[index] = machine.memory(kLoad, kSize);
    CHECK(loaded[index] == std::vector<std::uint8_t>(bytes.begin() + 6, bytes.end()));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("PK-01 Lviv programs saved to tape load again (local)", "[lviv][local]") {
  TestMachine machine("lviv", "pk-01");
  machine.run(kStartFrames);
  type(machine, "10 POKE 40000,99\nCSAVE\"T\"");
  machine.press({"Record Tape"}, 1, 0);
  machine.press({"Key Enter"}, 5, 5);
  machine.run(900);
  machine.press({"Stop Tape"}, 1, 1);
  machine.press({"Rewind Tape"}, 1, 1);
  type(machine, "NEW\nCLOAD\"\"");
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"}, 5, 5);
  machine.run(1000);
  REQUIRE(machine.peek(40000) != 99);
  type(machine, "RUN\n");
  machine.run(30);
  CHECK(machine.peek(40000) == 99);
}

TEST_CASE("PK-01 Lviv games start from tape (local)", "[lviv][local]") {
  TestMachine machine("lviv", "pk-01");
  machine.run(kStartFrames);
  machine.insert_file("tape", kTapes / "digger.lvt");
  type(machine, "BLOAD\"\",R");
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"}, 5, 5);
  REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 9000));
  machine.run(200);
  // the field fills the picture's whole width, in four colours
  CHECK(colours_of(machine).size() == 4);
  CHECK(machine.lit_pixels() > 20000);
}

TEST_CASE("PK-01 Lviv states round-trip and replay (local)", "[lviv][local]") {
  for (const char* model : {"pk-01", "prototype"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("lviv", model);
      cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 300 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}
