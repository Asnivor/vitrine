// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Elektronika BK: its ROMs boot and answer the keyboard, tapes load in real time and accelerated and read back,
// programs start, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 200; // the ROMs' greeting and prompt

// Types on the machine's keys, with the shifted characters the tests need.
void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    switch (character) {
    case '"':
      machine.press_shifted("Key Shift", "Key 2", 5, 5);
      break;
    case '=':
      machine.press_shifted("Key Shift", "Key -", 5, 5);
      break;
    default:
      machine.type(std::string(1, character), 5, 5);
      break;
    }
  }
}

int word_at(TestMachine& machine, std::uint16_t address) {
  return machine.peek(address) | (machine.peek(static_cast<std::uint16_t>(address + 1)) << 8);
}

std::vector<std::uint8_t> bin_file(std::uint16_t address, const std::vector<std::uint16_t>& words) {
  std::vector<std::uint8_t> file;
  const auto add = [&file](std::uint16_t word) {
    file.push_back(static_cast<std::uint8_t>(word & 0xFF));
    file.push_back(static_cast<std::uint8_t>(word >> 8));
  };
  add(address);
  add(static_cast<std::uint16_t>(words.size() * 2));
  for (const std::uint16_t word : words) {
    add(word);
  }
  return file;
}

std::set<std::uint32_t> colours_of(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::size_t count = static_cast<std::size_t>(video.pitch) * static_cast<std::size_t>(video.height);
  return {video.pixels, video.pixels + count};
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

} // namespace

TEST_CASE("Elektronika BK picture timing (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(48.828125));
      const auto video = machine.session().core().video();
      CHECK(video.width == 624);
      CHECK(video.height == 288);
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Elektronika BK models boot (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      machine.run(kStartFrames);
      const int greeting = machine.lit_pixels();
      CHECK(greeting > 500);
      type(machine, "ABC");
      CHECK(machine.lit_pixels() != greeting);
    }
  }
}

TEST_CASE("BK-0010-01 BASIC calculates (local)", "[bk][local]") {
  TestMachine machine("bk", "bk-0010-01");
  machine.run(kStartFrames);
  type(machine, "POKE 12288,1234\n");
  machine.run(30);
  CHECK(word_at(machine, 12288) == 1234);
}

TEST_CASE("BK programs go straight into memory (local)", "[bk][local]") {
  // MOV #123456, @#2000 ; BR .
  const std::vector<std::uint16_t> program = {0012737, 0123456, 0002000, 0000777};
  for (const char* model : {"bk-0010", "bk-0010-01"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      machine.insert("program", bin_file(01000, program), "test.bin");
      machine.run(kStartFrames);
      CHECK(word_at(machine, 02000) == 0123456);
      CHECK(word_at(machine, 0264) == 01000);
    }
  }
  SECTION("over the stack") {
    TestMachine machine("bk", "bk-0010-01");
    std::vector<std::uint16_t> words(8, 01000); // from 760 to 777, where the loader's return address is
    words.insert(words.end(), program.begin(), program.end());
    machine.insert("program", bin_file(0760, words), "test.bin");
    machine.run(kStartFrames);
    CHECK(word_at(machine, 02000) == 0123456);
  }
}

TEST_CASE("BK tapes load, accelerated or not (local)", "[bk][local]") {
  constexpr std::uint16_t kLoad = 12288;
  std::vector<std::uint16_t> words;
  for (int index = 0; index < 300; ++index) {
    words.push_back(static_cast<std::uint16_t>(index * 9973));
  }
  const auto file = bin_file(kLoad, words);
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("bk", "bk-0010-01", {{"accelerate", accelerate}});
    machine.run(kStartFrames);
    machine.insert("tape", file, "T.bin");
    type(machine, "BLOAD\"T\"");
    machine.press({"Play Tape"}, 1, 0);
    machine.press({"Key Enter"}, 5, 5);
    const auto start = machine.session().core().counters().frame;
    const std::size_t index = accelerate ? 1 : 0;
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    frames[index] = machine.session().core().counters().frame - start;
    machine.run(60);
    loaded[index] = machine.memory(kLoad, words.size() * 2);
    CHECK(loaded[index] == std::vector<std::uint8_t>(file.begin() + 4, file.end()));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("BK-0011M palettes and black and white (local)", "[bk][local]") {
  TestMachine machine("bk", "bk-0011m");
  machine.run(kStartFrames);
  CHECK(colours_of(machine).size() <= 4);
  auto settings = emu::SettingsValues(machine.session().factory().settings_schema());
  settings.set("monitor", std::string("mono"));
  machine.session().put_settings(settings);
  machine.run(1);
  CHECK(colours_of(machine) == std::set<std::uint32_t>{0xFF000000u, 0xFFFFFFFFu});
}

TEST_CASE("BK states round-trip and replay (local)", "[bk][local]") {
  for (const char* model : {"bk-0010", "bk-0010-01", "bk-0011m"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("bk", model);
      cores::testing::check_replay(machine, 500, [](int frame) -> std::vector<std::string> {
        const bool down = frame > 150 && (frame / 6) % 3 == 0;
        return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Key D" : "Key Enter"}
                    : std::vector<std::string>{};
      });
    }
  }
}
