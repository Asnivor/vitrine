// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Robotron Z 1013: each monitor boots and reads its keyboard, tapes load through the monitor's own routine at both
// speeds of the CPU, recordings read back, programs run, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/z1013/headersave.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kTosec = cores::testing::kLocalData / "z1013/tosec";
const std::filesystem::path kGames = kTosec / "Robotron Z1013 - Games (TOSEC-v2021-07-25)";

std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 32; ++row) {
    for (int column = 0; column < 32; ++column) {
      const std::uint8_t code = machine.peek(static_cast<std::uint16_t>(0xEC00 + row * 32 + column));
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : '.';
    }
    text += '\n';
  }
  return text;
}

// The membrane's characters of S1, by the key they are on.
std::vector<std::string> membrane_keys(char c) {
  static const std::string kFirst = "XYZ[\\]^_01234567"
                                    "89:;<=>?";
  static const std::string kSecond = "   {|}~  !\"#$%&'()*+,-./";
  static const std::string kBase = "@ABCDEFGHIJKLMNOPQRSTUVW";
  if (c == ' ') {
    return {"Key Space"};
  }
  if (c == '\n') {
    return {"Key Enter"};
  }
  if (const auto at = kBase.find(c); at != std::string::npos) {
    return {std::string("Key ") + c};
  }
  if (const auto at = kFirst.find(c); at != std::string::npos) {
    return {"Key S1", std::string("Key ") + kBase[at]};
  }
  return {"Key S2", std::string("Key ") + kBase[kSecond.find(c)]};
}

void type_membrane(TestMachine& machine, const std::string& text) {
  for (const char c : text) {
    const auto keys = membrane_keys(c);
    if (keys.size() == 2) {
      machine.press_shifted(keys[0], keys[1], 6, 6);
    } else {
      machine.press({keys[0]}, 6, 6);
    }
  }
}

void type_plain(TestMachine& machine, const std::string& text) {
  for (const char c : text) {
    const std::string key = c == ' ' ? "Key Space" : c == '\n' ? "Key Enter" : std::string("Key ") + c;
    machine.press({key}, 6, 6);
  }
}

// A program of `size` bytes with a pattern in it, as a Headersave file.
std::vector<std::uint8_t> test_program(std::uint16_t load, std::size_t size) {
  std::vector<std::uint8_t> file(32 + size);
  const auto end = static_cast<std::uint16_t>(load + size - 1);
  file[0] = static_cast<std::uint8_t>(load & 0xFF);
  file[1] = static_cast<std::uint8_t>(load >> 8);
  file[2] = static_cast<std::uint8_t>(end & 0xFF);
  file[3] = static_cast<std::uint8_t>(end >> 8);
  file[12] = 'M';
  file[13] = file[14] = file[15] = 0xD3;
  file[16] = 'T';
  for (std::size_t index = 0; index < size; ++index) {
    file[32 + index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
  }
  return file;
}

struct Boot {
  const char* model;
  const char* monitor;
  const char* prompt;
};

} // namespace

TEST_CASE("Z 1013 programs become the monitor's tape signal", "[z1013]") {
  const auto file = test_program(0x0200, 100);
  REQUIRE(cores::z1013::is_headersave(file));
  const auto program = cores::z1013::read_program(file, "t.z80");
  CHECK(program.load == 0x0200);
  CHECK(program.end == 0x0263);
  CHECK(program.data.size() == 100);
  const auto blocks = cores::z1013::tape_blocks(program, 2);
  REQUIRE(blocks.size() == 2);
  const auto slow = cores::z1013::tape_blocks(program, 1);
  const auto length = [](const devices::TapeBlock& block) {
    return std::accumulate(block.periods.begin(), block.periods.end(), std::int64_t{0});
  };
  // a first leader of 2000 half waves of 0.77 ms and 18 words of 16 bits of about 0.38 ms
  CHECK(static_cast<double>(length(blocks[0])) / 3.5e6 == Catch::Approx(1.54 + 0.11).margin(0.02));
  CHECK(static_cast<double>(length(slow[0])) / static_cast<double>(length(blocks[0])) ==
        Catch::Approx(2.0).margin(0.01));
  CHECK_THROWS(cores::z1013::read_program(std::vector<std::uint8_t>(20), "short.z80"));
}

TEST_CASE("Z 1013 models boot and their keyboards type (local)", "[z1013][local]") {
  const Boot boots[] = {{"Z1013.01", "2.02", "robotron Z 1013/2.02"},
                        {"Z1013.12", "2.02", "robotron Z 1013/2.02"},
                        {"Z1013.16", "2.02", "robotron Z 1013/2.02"},
                        {"Z1013.64", "A.2", "A.2"},
                        {"Z1013.64", "JM", "Z1013-OS"},
                        {"Z1013.64", "K7659", "K7659"},
                        {"Z1013.64", "K7652", "S6009"},
                        {"Z1013.64", "K7669", "ALPHA"},
                        {"Z1013.64", "S6009", "S6009"}};
  for (const Boot& boot : boots) {
    DYNAMIC_SECTION(boot.model << " " << boot.monitor) {
      TestMachine machine("z1013", boot.model, {{"monitor", std::string(boot.monitor)}});
      machine.run(60);
      INFO(screen(machine));
      CHECK(screen(machine).find(boot.prompt) != std::string::npos);
      // D shows memory: the last line must hold what is at &F000 on every monitor
      const bool membrane = std::string(boot.monitor) == "2.02" || std::string(boot.monitor) == "JM";
      const std::string command = "D F000 F007\n";
      if (membrane) {
        type_membrane(machine, command);
      } else {
        type_plain(machine, command);
      }
      machine.run(20);
      const std::string after = screen(machine);
      INFO(after);
      CHECK(after.find("D F000 F007") != std::string::npos);
      char bytes[16];
      std::snprintf(bytes, sizeof bytes, "%02X %02X", machine.peek(0xF000), machine.peek(0xF001));
      const auto address = after.rfind("F000 ");
      REQUIRE(address != std::string::npos);
      CHECK(after.find(bytes, address) != std::string::npos); // (Müller's puts the bytes on the next line)
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("Z 1013 screen timing is the schematic's counters", "[z1013]") {
  const auto* factory = cores::find_core("z1013");
  REQUIRE(factory != nullptr);
  TestMachine machine("z1013", "Z1013.16");
  const auto rate = machine.session().core().refresh_rate();
  // 302 lines of 64 us
  CHECK(rate.to_double() == Catch::Approx(1e6 / (302 * 64)));
  const auto video = machine.session().core().video();
  CHECK(video.width == 416);
  CHECK(video.height == 279);
}

TEST_CASE("Z 1013 tapes load through the monitor, accelerated or not (local)", "[z1013][local]") {
  const std::size_t size = 600;
  const auto file = test_program(0x0200, size);
  for (const char* model : {"Z1013.01", "Z1013.16"}) {
    std::vector<std::uint8_t> loaded[2];
    int frames[2] = {};
    for (const bool accelerate : {false, true}) {
      INFO(model << (accelerate ? " accelerated" : " in real time"));
      TestMachine machine("z1013", model, {{"accelerate", accelerate}});
      machine.run(60);
      machine.insert("tape", file, "t.z80");
      type_membrane(machine, "L E0 FF");
      machine.press({"Play Tape"}, 1, 0);
      machine.press({"Key Enter"}, 6, 6);
      REQUIRE(machine.run_until([&] { return machine.peek(0xF0) == 'T'; }, 1000));
      // the rest of the header: the monitor then asks for the next command
      REQUIRE(machine.run_until(
          [&] {
            const auto text = screen(machine);
            return std::count(text.begin(), text.end(), '#') == 2;
          },
          20));
      machine.press({"Stop Tape"}, 1, 1); // the program follows a leader of its own: time to type
      type_membrane(machine, "L 200 457");
      machine.press({"Play Tape"}, 1, 0);
      machine.press({"Key Enter"}, 6, 0);
      const int index = accelerate ? 1 : 0;
      const auto start = machine.session().core().counters().frame;
      machine.run_until([&] { return !machine.session().core().service<emu::TapeDeckStatus>()->playing(); }, 2000);
      frames[index] = static_cast<int>(machine.session().core().counters().frame - start);
      loaded[index] = machine.memory(0x0200, size);
      INFO(screen(machine));
      CHECK(loaded[index] == std::vector<std::uint8_t>(file.begin() + 32, file.end()));
      CHECK(screen(machine).find("CS<") == std::string::npos);
    }
    CHECK(loaded[0] == loaded[1]);
    CHECK(frames[1] <= frames[0]);
  }
}

TEST_CASE("Z 1013 recordings read back (local)", "[z1013][local]") {
  TestMachine machine("z1013", "Z1013.16");
  machine.run(60);
  const auto expected = machine.memory(0xF000, 256);
  type_membrane(machine, "S F000 F0FF");
  machine.press({"Record Tape"}, 1, 0);
  machine.press({"Key Enter"}, 6, 6);
  machine.run(500);
  machine.press({"Stop Tape"}, 1, 1);
  INFO(screen(machine));
  REQUIRE(machine.session().core().service<emu::TapeDeckStatus>()->loaded());
  machine.press({"Rewind Tape"}, 1, 1);
  type_membrane(machine, "L 1000 10FF");
  machine.press({"Play Tape"}, 1, 0);
  machine.press({"Key Enter"}, 6, 6);
  machine.run(500);
  INFO(screen(machine));
  CHECK(machine.memory(0x1000, 256) == expected);
}

TEST_CASE("Z 1013 states round-trip and replay (local)", "[z1013][local]") {
  for (const char* model : {"Z1013.01", "Z1013.12", "Z1013.16", "Z1013.64"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("z1013", model);
      cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
        return frame > 60 && (frame / 6) % 3 == 0 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
      });
    }
  }
}
