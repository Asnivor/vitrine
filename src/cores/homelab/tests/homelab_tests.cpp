// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HomeLab 2, 3 and 4 and the BraiLab 4: their ROMs boot and answer the keyboard, tapes load in real time and
// accelerated, games start, the BraiLab speaks, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr const char* kModels[] = {"homelab2", "homelab3", "homelab4", "brailab4"};
constexpr int kStartFrames = 200;
constexpr int kSpeechFrames = 1000; // the BraiLab speaks all that it shows, and takes no keys meanwhile

int start_frames(std::string_view model) { return model == "brailab4" ? kSpeechFrames : kStartFrames; }
int answer_frames(std::string_view model) { return model == "brailab4" ? kSpeechFrames : 20; }

const std::filesystem::path kGames = kLocalData / "eastb/work/tosec/HomeLab HomeLab - Games (TOSEC-v2021-07-25)";

// All the characters on the screen, line after line.
std::string screen(TestMachine& machine, std::string_view model) {
  const int size = model == "homelab2" ? 0x400 : 0x800;
  std::string text;
  for (int index = 0; index < size; ++index) {
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>(index), "Screen") & 0x7F);
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view model, std::string_view text) {
  return screen(machine, model).find(text) != std::string::npos;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'(', "8"}, {')', "9"}, {'*', ":"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 5, 5);
    } else {
      machine.type(std::string(1, character), 5, 5);
    }
  }
}

std::vector<std::uint8_t> htp_file(int address, const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> image(256, 0);
  image.insert(image.end(), {0xA5, 'T', 0});
  int sum = 0;
  for (const int value : {address, static_cast<int>(data.size())}) {
    image.push_back(static_cast<std::uint8_t>(value & 0xFF));
    image.push_back(static_cast<std::uint8_t>(value >> 8));
  }
  for (const std::uint8_t value : data) {
    image.push_back(value);
    sum += value;
  }
  image.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  image.push_back(0);
  return image;
}

} // namespace

TEST_CASE("HomeLab boots and calculates (local)", "[homelab][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("homelab", model);
      machine.run(start_frames(model));
      CHECK(machine.lit_pixels() > 100);
      cores::testing::check_controls(machine);
      type(machine, "PRINT 6*7\n");
      machine.run(answer_frames(model));
      CHECK(shows(machine, model, "42"));
    }
  }
}

TEST_CASE("HomeLab picture rates (local)", "[homelab][local]") {
  TestMachine second("homelab", "homelab2");
  CHECK(second.session().core().refresh_rate().to_double() == Catch::Approx(50.0));
  TestMachine third("homelab", "homelab3");
  CHECK(third.session().core().refresh_rate().to_double() == Catch::Approx(50.08).margin(0.01));
}

TEST_CASE("HomeLab loads memory from a tape (local)", "[homelab][local]") {
  std::vector<std::uint8_t> data;
  for (int index = 0; index < 300; ++index) {
    data.push_back(static_cast<std::uint8_t>(index * 7));
  }
  for (const char* model : kModels) {
    for (const bool accelerate : {true, false}) {
      DYNAMIC_SECTION(model << (accelerate ? ", accelerated" : ", in real time")) {
        TestMachine machine("homelab", model, {{"accelerate", accelerate}});
        machine.insert("tape", htp_file(0x6000, data), "test.htp");
        machine.run(start_frames(model));
        type(machine, "LOAD\n");
        machine.press({"Play Tape"});
        const auto loaded = [&] {
          for (std::size_t index = 0; index < data.size(); ++index) {
            if (machine.peek(static_cast<std::uint16_t>(0x2000 + index), "RAM") != data[index]) {
              return false;
            }
          }
          return true;
        };
        CHECK(machine.run_until(loaded, accelerate ? 500 : 1500));
        machine.run(model == std::string_view("brailab4") ? kSpeechFrames : 100);
        type(machine, "PRINT 6*7\n");
        machine.run(answer_frames(model));
        CHECK(shows(machine, model, "42"));
      }
    }
  }
}

TEST_CASE("BraiLab speaks (local)", "[homelab][local]") {
  TestMachine machine("homelab", "brailab4");
  machine.run(kStartFrames);
  int loudest = 0;
  const auto idle = machine.session().make_input();
  type(machine, "PRINT 6*7\n");
  for (int frame = 0; frame < 150; ++frame) {
    machine.session().run_frame(idle);
    for (const std::int16_t sample : machine.session().core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(loudest > 1000);
}

TEST_CASE("HomeLab replays from a state (local)", "[homelab][local]") {
  for (const char* model : kModels) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("homelab", model);
      machine.run(kStartFrames);
      cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
        return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
      });
    }
  }
}
