// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The FP-1100: its two processors start BASIC together, every kind of tape loads in real time or hurried and either way
// up, a program saved loads again, disks start by themselves, the printer prints and states replay.

#include "cores/fp1100/tape_interface.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "japanz80/fp1100";
constexpr int kBasicFrames = 400;

void type(TestMachine& machine, std::string_view text) {
  struct Shifted {
    char character;
    const char* key;
  };
  constexpr std::array<Shifted, 5> kShifted = {
      {{'"', "Key 2"}, {'&', "Key 6"}, {'*', "Key :"}, {'(', "Key 8"}, {')', "Key 9"}}};
  for (const char character : text) {
    const auto shifted = std::ranges::find(kShifted, character, &Shifted::character);
    if (character == '\n') {
      machine.press({"Key Return"}, 4, 4);
    } else if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", shifted->key);
    } else {
      machine.type(std::string(1, character));
    }
  }
}

std::set<std::uint32_t> colours(TestMachine& machine) {
  const auto video = machine.session().core().video();
  std::set<std::uint32_t> found;
  for (int index = 0; index < video.height * video.pitch; ++index) {
    found.insert(video.pixels[index]);
  }
  return found;
}

bool tape_moves(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// Types a loading command with Play down, and waits until the machine has stopped the tape. Returns the frames it took.
int load(TestMachine& machine, std::string_view command) {
  machine.press({"Play Tape"});
  type(machine, command);
  constexpr int kMostFrames = 12000;
  REQUIRE(machine.run_until([&] { return tape_moves(machine); }, 120));
  int frames = 0;
  int still = 0;
  while (still < 60 && frames < kMostFrames) { // it stops the tape for a moment between blocks
    machine.run(1);
    ++frames;
    still = tape_moves(machine) ? 0 : still + 1;
  }
  REQUIRE(frames < kMostFrames);
  return frames;
}

} // namespace

TEST_CASE("FP-1100 tape interface tells the tones apart", "[fp1100]") {
  cores::fp1100::TapeInterface tape;
  // half periods in its clock: 2400 Hz is 16 and 1200 Hz is 32
  const auto wave = [&tape](int half, int waves) {
    int rises = 0;
    bool clock = tape.clock();
    for (int tick = 0; tick < 2 * half * waves; ++tick) {
      tape.tick(tick / half % 2 == 1);
      rises += tape.clock() && !clock ? 1 : 0;
      clock = tape.clock();
    }
    return rises;
  };
  wave(16, 8);
  CHECK(tape.data());
  CHECK(wave(16, 16) == 8); // a bit is two waves
  wave(32, 2);
  CHECK_FALSE(tape.data());
  CHECK(wave(32, 8) == 8); // and here one
}

TEST_CASE("FP-1100 turns over a tape recorded upside down", "[fp1100]") {
  constexpr int kShort = 729; // half a wave of 2400 Hz in 3.5 MHz
  const auto tape = [](bool upside_down) {
    devices::TapeBlock block;
    for (int bit = 0; bit < 40; ++bit) {
      const bool one = bit % 3 == 0;
      for (int wave = 0; wave < (one ? 2 : 1); ++wave) {
        block.add_period(one ? kShort : 2 * kShort, upside_down);
        block.add_period(one ? kShort : 2 * kShort, !upside_down);
      }
    }
    return std::vector<devices::TapeBlock>{block};
  };
  const auto one_way = tape(false);
  auto turned = tape(true);
  auto kept = one_way;
  cores::fp1100::turn_upright(turned);
  cores::fp1100::turn_upright(kept);
  CHECK(turned.front().levels == kept.front().levels);
}

TEST_CASE("FP-1100 BASIC calculates (local)", "[fp1100][local]") {
  TestMachine machine("fp1100", "fp1100");
  // 261 lines of 256 cycles of 3.9936 MHz
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.77).epsilon(0.0002));
  machine.run(kBasicFrames);
  CHECK(machine.lit_pixels() > 1000);
  type(machine, "POKE &HC000,6*7\n");
  machine.run(30);
  CHECK(machine.peek(0xC000) == 42);
  cores::testing::check_controls(machine);
}

TEST_CASE("FP-1000: a Spanish keyboard and one plane of memory (local)", "[fp1100][local]") {
  TestMachine machine("fp1100", "fp1000");
  machine.run(kBasicFrames);
  CHECK(machine.lit_pixels() > 1000); // the Z80 calls the second processor while that tests itself
  machine.press({"Key Caps"});        // it starts with small letters
  type(machine, "POKE &HC000,6");
  machine.press_shifted("Key Shift", "Key 0"); // "*", which a Japanese one has beside the return key
  type(machine, "7\n");
  machine.run(30);
  CHECK(machine.peek(0xC000) == 42);
  CHECK(machine.session().core().service<emu::MemoryDomains>()->find("Video RAM")->size() == 0x4000);
  const auto video = machine.session().core().video();
  const std::span pixels(video.pixels, static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height));
  CHECK(std::ranges::all_of(pixels, [](std::uint32_t p) { return p == 0xFF000000u || p == 0xFFFFFFFFu; }));
  cores::testing::check_controls(machine);
}

TEST_CASE("FP-1100 switches choose the picture (local)", "[fp1100][local]") {
  for (const char* lines : {"200", "400"}) {
    for (const char* columns : {"40", "80"}) {
      INFO(lines << " lines, " << columns << " columns");
      TestMachine machine("fp1100", "fp1100", {{"lines", std::string(lines)}, {"columns", std::string(columns)}});
      machine.run(kBasicFrames);
      type(machine, "DRAW (100,151)-(200,151)\n");
      machine.run(60);
      const auto video = machine.session().core().video();
      // each of 200 lines is two rows of the picture; of 400 the line drawn is one, though the letters' rows are doubled
      bool rows_differ = false;
      for (int y = 0; y + 1 < video.height; y += 2) {
        const auto* row = video.pixels + static_cast<std::ptrdiff_t>(y) * video.pitch;
        rows_differ = rows_differ || !std::equal(row, row + video.width, row + video.pitch);
      }
      CHECK(rows_differ == (std::string_view(lines) == "400"));
      CHECK(machine.lit_pixels() > 1000);
    }
  }
}

TEST_CASE("FP-1100 tapes load and run (local)", "[fp1100][local]") {
  struct Tape {
    const char* file;
    const char* command;
    std::size_t colours;
  };
  // machine code at 1200 baud and at 300, BASIC, and one recorded upside down
  constexpr std::array<Tape, 4> kTapes = {
      {{"renkuzu__renga_kuzushi.wav", "LOADM \"CAS0:(F)\",R\n", 8},
       {"atkseam__attack_sea_monster.wav", "LOADM \"CAS0:(S)\",R\n", 4},
       {"moo__moo_game.wav", "RUN \"CAS0:(F)\"\n", 2},
       {"FP-1000__Ganbare Keshigomu-kun (1984-12)(Sasaki, Motoki)(JP)[Micom BASIC].wav", "RUN \"CAS0:(F)\"\n", 2}}};
  for (const Tape& tape : kTapes) {
    DYNAMIC_SECTION(tape.file) {
      TestMachine machine("fp1100", "fp1100");
      machine.insert_file("tape", kSoftware / tape.file);
      machine.run(kBasicFrames);
      load(machine, tape.command);
      machine.run(300);
      CHECK(colours(machine).size() >= tape.colours);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("FP-1100 hurried tapes load the same (local)", "[fp1100][local]") {
  std::array<std::vector<std::uint8_t>, 2> memories;
  std::array<int, 2> frames{};
  for (const bool hurried : {false, true}) {
    TestMachine machine("fp1100", "fp1100", {{"accelerate", hurried}});
    machine.insert_file("tape", kSoftware / "kalah__kalah_game.wav");
    machine.run(kBasicFrames);
    frames[hurried ? 1 : 0] = load(machine, "LOAD \"CAS0:(F)\"\n");
    memories[hurried ? 1 : 0] = machine.memory(0x9000, 0x4000);
  }
  CHECK(memories[0] == memories[1]);
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("FP-1100 saves a program to tape (local)", "[fp1100][local]") {
  std::vector<std::uint8_t> image;
  {
    TestMachine machine("fp1100", "fp1100");
    machine.run(kBasicFrames);
    type(machine, "10 POKE &HC000,99\n");
    machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
    machine.press({"Record Tape"});
    type(machine, "SAVE \"CAS0:(F)T\"\n");
    machine.run(1500);
    const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
    REQUIRE(written.has_value());
    image = written->image;
  }
  TestMachine machine("fp1100", "fp1100");
  machine.insert("tape", image, "saved.csw");
  machine.run(kBasicFrames);
  load(machine, "LOAD \"CAS0:(F)\"\n");
  type(machine, "RUN\n");
  machine.run(60);
  CHECK(machine.peek(0xC000) == 99);
}

TEST_CASE("FP-1100 prints (local)", "[fp1100][local]") {
  TestMachine machine("fp1100", "fp1100");
  machine.run(kBasicFrames);
  type(machine, "LPRINT \"ABC\"");
  std::string printed;
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  auto input = machine.session().make_input();
  input.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 60; ++frame) {
    machine.session().run_frame(frame < 4 ? input : machine.session().make_input());
    for (const std::uint8_t byte : printer->printed()) {
      printed += static_cast<char>(byte);
    }
  }
  CHECK(printed.starts_with("ABC"));
}

TEST_CASE("FP-1100 disks start by themselves (local)", "[fp1100][local]") {
  TestMachine machine("fp1100", "fp1100");
  machine.insert_file("disk1", kSoftware / "FP-1000__Cross Chase (2018-10-29)(Caruso, Fabrizio).d88");
  machine.run(1200);
  CHECK(colours(machine).size() >= 4);
  cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 4) {
      return {"Key Space"};
    }
    return {};
  });
}
