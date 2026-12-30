// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Ondra: its systems boot, tapes load in real time and accelerated, the picture holds the CPU, and states replay.

#include "cores/ondra/tone.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kData = cores::testing::kLocalData / "ondra";
constexpr int kStartFrames = 100;

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// A program for a ViLi tape: at &8000 it writes &77 to &9000 and stops there; `size` more bytes follow.
std::vector<std::uint8_t> program(std::size_t size) {
  std::vector<std::uint8_t> code = {0xF3, 0x3E, 0x77, 0x32, 0x00, 0x90, 0x18, 0xFE};
  for (std::size_t index = 0; index < size; ++index) {
    code.push_back(static_cast<std::uint8_t>(index * 37 + (index >> 5)));
  }
  std::vector<std::uint8_t> file = {1, 0x00, 0x80, static_cast<std::uint8_t>(code.size()),
                                    static_cast<std::uint8_t>(code.size() >> 8)};
  file.insert(file.end(), code.begin(), code.end());
  file.insert(file.end(), {2, 0x00, 0x80});
  return file;
}

} // namespace

TEST_CASE("Ondra tones are recorded periods", "[ondra]") {
  CHECK(cores::ondra::tone_period(0).empty());
  CHECK(cores::ondra::tone_period(1).size() == 118); // 374 Hz
  CHECK(cores::ondra::tone_period(7).size() == 28);  // 1575 Hz
}

TEST_CASE("Ondra systems boot (local)", "[ondra][local]") {
  for (const char* rom : {"tesla", "basic", "vili", "vili27", "plus"}) {
    DYNAMIC_SECTION("ROM " << rom) {
      TestMachine machine("ondra", "tesla", {{"rom", std::string(rom)}});
      machine.run(kStartFrames);
      CHECK(machine.lit_pixels() > 100);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Ondra picture timing (local)", "[ondra][local]") {
  TestMachine machine("ondra", "tesla");
  // 312 lines of 64 us
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.08).epsilon(0.001));
}

TEST_CASE("Ondra tapes load, accelerated or not (local)", "[ondra][local]") {
  constexpr std::size_t kSize = 600;
  const auto file = program(kSize);
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("ondra", "vili", {{"accelerate", accelerate}});
    machine.run(kStartFrames);
    machine.insert("tape", file, "t.bin");
    machine.press({"Play Tape"}, 1, 0);
    machine.press({"Key Enter"});
    const auto start = machine.session().core().counters().frame;
    CHECK(machine.run_until([&] { return machine.peek(0x9000, "RAM") == 0x77; }, 2000));
    frames[accelerate ? 1 : 0] = machine.session().core().counters().frame - start;
    CHECK(machine.memory(0x8000, kSize + 8) == std::vector<std::uint8_t>(file.begin() + 5, file.end() - 3));
  }
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("Ondra games start from recordings (local)", "[ondra][local]") {
  TestMachine machine("ondra", "vili");
  machine.run(kStartFrames);
  machine.insert_file("tape", kData / "tape/jetpac.wav");
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"});
  CHECK(machine.run_until([&] { return !tape_playing(machine); }, 8000));
  machine.run(200);
  CHECK(machine.lit_pixels() > 1000);
}

// Its first block has a short leader and a pulse half as long again as it should be.
TEST_CASE("Ondra: MIKOS loads Tool 80 whole from a recording at 22 kHz (local)", "[ondra][local]") {
  TestMachine machine("ondra", "tesla");
  machine.run(kStartFrames);
  machine.insert_file("tape", kData / "mikos/Tool_80.wav");
  machine.press({"Key L"});
  machine.press({"Key Enter"});
  machine.run(50);
  machine.press({"Key Enter"});
  machine.run(20);
  machine.press({"Play Tape"}, 1, 0);
  CHECK(machine.run_until([&] { return !tape_playing(machine); }, 4000));
  machine.run(100);
  CHECK(machine.lit_pixels() > 1000); // the program's name and prompt; it is dark while it reads
}

TEST_CASE("Ondra states round-trip and replay (local)", "[ondra][local]") {
  for (const char* socket : {"none", "melodik"}) {
    DYNAMIC_SECTION(socket) {
      TestMachine machine("ondra", "tesla", {{"socket", std::string(socket)}});
      cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 100 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}
