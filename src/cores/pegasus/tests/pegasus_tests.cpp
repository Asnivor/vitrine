// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Aamber Pegasus: each monitor draws its picture with the CPU, ROMs start from the menu, a program comes back from a
// tape, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kRoms = cores::testing::kLocalData / "oddities/software/pegasus_cart";

std::string screen_text(TestMachine& machine) {
  constexpr std::uint16_t kPicture = 0xBE00;
  constexpr int kColumns = 32;
  constexpr int kRows = 16;
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const int code = machine.peek(static_cast<std::uint16_t>(kPicture + row * kColumns + column)) & 0x7F;
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  return screen_text(machine).find(text) != std::string::npos;
}

void type(TestMachine& machine, std::string_view text) {
  for (const char character : text) {
    if (character == '"') {
      machine.press_shifted("Key Shift", "Key '", 6, 6);
    } else if (character == '*') {
      machine.press_shifted("Key Shift", "Key 8", 6, 6);
    } else {
      machine.type(std::string(1, character), 6, 6);
    }
  }
}

} // namespace

TEST_CASE("Pegasus: every monitor draws its menu (local)", "[pegasus]") {
  for (const char* monitor :
       {"1.1-2674", "2.3a-2569", "2.3-2601", "2.2b-2856", "2.2-2856", "1.1-2669", "1.1-2569", "1.0-2569"}) {
    CAPTURE(monitor);
    TestMachine machine("pegasus", "pegasus", {{"monitor", std::string(monitor)}});
    machine.run(150);
    INFO(screen_text(machine));
    CHECK((shows(machine, "Monitor") || shows(machine, "MON 2.2")));

    // white letters, none of them outside the 256x256 dots in the middle
    const auto video = machine.session().core().video();
    int lit = 0;
    int left = video.width;
    int right = 0;
    int top = video.height;
    int bottom = 0;
    for (int y = 0; y < video.height; ++y) {
      for (int x = 0; x < video.width; ++x) {
        if ((video.pixels[static_cast<std::ptrdiff_t>(y) * video.pitch + x] & 0xFFFFFF) != 0) {
          ++lit;
          left = std::min(left, x);
          right = std::max(right, x);
          top = std::min(top, y);
          bottom = std::max(bottom, y);
        }
      }
    }
    CHECK(lit > 500);
    CHECK(left >= 80);
    CHECK(left < 80 + 8);
    CHECK(right < 80 + 256);
    CHECK(top >= 16);
    CHECK(bottom < 16 + 256);
  }
}

TEST_CASE("Pegasus: ROMs start from the menu (local)", "[pegasus]") {
  struct Program {
    const char* file;
    const char* key;
    const char* shows;
  };
  for (const Program& program : {Program{"basic11_2569.bin", "B", "asic"}, Program{"invaders12.bin", "I", ""},
                                 Program{"galaxy_hangman.bin", "G", ""}, Program{"word12_2569.bin", "W", ""}}) {
    CAPTURE(program.file);
    TestMachine machine("pegasus", "pegasus");
    machine.insert_file("rom1", kRoms / program.file);
    machine.run(150);
    const std::string menu = screen_text(machine);
    INFO(menu);
    machine.type(program.key);
    machine.run(100);
    INFO(screen_text(machine));
    CHECK(screen_text(machine) != menu);
    CHECK(shows(machine, program.shows));
  }
}

TEST_CASE("Pegasus: a program in three ROMs is one file (local)", "[pegasus]") {
  std::vector<std::uint8_t> image;
  for (const char* name : {"xbasic10a_2569.bin", "xbasic10b_2569.bin", "xbasic10c_2569.bin"}) {
    const auto rom = cores::testing::read_file(kRoms / name);
    image.insert(image.end(), rom.begin(), rom.end());
  }
  if (image.size() != 0x3000) {
    SKIP("Local ROMs are missing");
  }
  TestMachine machine("pegasus", "pegasus");
  machine.insert("rom1", image, "xbasic.bin");
  machine.run(150);
  CHECK(machine.peek(0x0000) == 0x20);
  INFO(screen_text(machine));
  machine.type("X");
  machine.run(150);
  type(machine, "PRINT 6*7\n");
  machine.run(50);
  INFO(screen_text(machine));
  CHECK(shows(machine, "42"));
}

TEST_CASE("Pegasus: a program goes to tape and comes back (local)", "[pegasus]") {
  TestMachine machine("pegasus", "pegasus");
  machine.insert_file("rom1", kRoms / "basic11_2569.bin");
  machine.run(150);
  type(machine, "B");
  machine.run(150);
  type(machine, "10 PRINT 6*7\n");
  machine.press({"Record Tape"});
  type(machine, "SAVE\n");
  machine.run(20);
  type(machine, "T\n");
  machine.run(900); // the picture is off while the tape moves
  machine.press({"Stop Tape"});
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOAD\n");
  machine.run(20);
  type(machine, "T\n");
  machine.press({"Play Tape"});
  machine.run(1100);
  type(machine, "RUN\n");
  machine.run(50);
  INFO(screen_text(machine));
  CHECK(shows(machine, "T LOADED"));
  CHECK(shows(machine, "42"));
}

TEST_CASE("Pegasus: states replay (local)", "[pegasus]") {
  TestMachine machine("pegasus", "pegasus");
  machine.insert_file("rom1", kRoms / "invaders12.bin");
  machine.run(150);
  machine.type("I");
  machine.run(100);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 10 < 5 ? std::vector<std::string>{frame % 40 < 20 ? "Key Z" : "Key Space"}
                          : std::vector<std::string>{};
  });
}

TEST_CASE("Pegasus: every control answers (local)", "[pegasus]") {
  TestMachine machine("pegasus", "pegasus");
  cores::testing::check_controls(machine);
}
