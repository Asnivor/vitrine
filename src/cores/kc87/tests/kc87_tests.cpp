// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Robotron Z 9001, KC 85/1 and KC 87: every model boots and reads its keyboard, programs load from tape at both
// speeds of the wait, recordings read back, the boards and modules answer, and states replay.

#include "cores/kc87/plotter.h"
#include "cores/kc87/video.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kMedia = cores::testing::kLocalData / "handhelds/kc87";

std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 40; ++column) {
      const std::uint8_t code = machine.peek(static_cast<std::uint16_t>(0xEC00 + row * 40 + column));
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : code == 0 ? ' ' : '.';
    }
    text += '\n';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, const std::string& text) {
  static const std::string kShifted = "_!\"#$%&'()*+<->/";
  static const std::string kPlain = "0123456789:;,=.?";
  for (const char c : text) {
    if (const auto at = kShifted.find(c); at != std::string::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kPlain[at], 4, 4);
    } else {
      machine.press({c == '\n' ? "Key Enter" : c == ' ' ? "Key Space" : std::string("Key ") + c}, 4, 4);
    }
  }
}

// A program for the operating system: named GO, it fills a line of the screen and returns.
std::vector<std::uint8_t> test_program() {
  std::vector<std::uint8_t> file(128 + 256, 0);
  const std::string name = "GO";
  std::copy(name.begin(), name.end(), file.begin());
  const std::string type = "COM";
  std::copy(type.begin(), type.end(), file.begin() + 8);
  const std::vector<std::uint8_t> addresses = {3, 0x00, 0x10, 0xFF, 0x10, 0x00, 0x10};
  std::copy(addresses.begin(), addresses.end(), file.begin() + 16);
  // the name again in front of the code, as the operating system finds commands in memory
  const std::vector<std::uint8_t> code = {0xC3, 0x20, 0x10, 'G', 'O', ' ', ' ', ' ', ' ', ' ', ' ', 0};
  std::copy(code.begin(), code.end(), file.begin() + 128);
  const std::vector<std::uint8_t> routine = {0x3E, 0x5A, 0x32, 0x00, 0x20, 0xC9}; // LD A,5A; LD (2000),A; RET
  std::copy(routine.begin(), routine.end(), file.begin() + 128 + 0x20);
  for (std::size_t index = 0x40; index < 0x100; ++index) {
    file[128 + index] = static_cast<std::uint8_t>(index * 37 + 11);
  }
  return file;
}

} // namespace

TEST_CASE("KC 87: the beam draws the text, the border and the colours where the counters put them", "[kc87]") {
  std::vector<std::uint8_t> font(2048, 0);
  font[0x41 * 8] = 0x80; // A: its first dot
  std::fill_n(font.begin() + 0x42 * 8, 8, std::uint8_t{0xFF}); // B: all
  cores::kc87::Video::Setup setup;
  setup.colour = true;
  cores::kc87::Video video(font, setup);
  video.power_on();
  std::ranges::fill(video.screen(), std::uint8_t{0x20});
  std::ranges::fill(video.colours(), std::uint8_t{0x70});
  video.poke(0xEC00, 0x41);
  video.poke(0xEC00 + 39, 0x42);
  video.poke(0xE800 + 39, 0x14); // red on blue
  video.write_port_a(0x10);      // a green border
  video.begin_frame();
  video.draw_until(cores::kc87::kFrameCycles);
  const auto at = [&](int x, int y) {
    return video.pixels()[static_cast<std::ptrdiff_t>(y) * cores::kc87::kVisibleWidth + x];
  };
  constexpr int kLeft = cores::kc87::kLeftBorder;
  constexpr int kTop = cores::kc87::kTopBorder;
  CHECK(at(kLeft, kTop) == 0xFFFFFFFF);
  CHECK(at(kLeft + 1, kTop) == 0xFF000000);
  CHECK(at(kLeft - 1, kTop) == 0xFF00FF00);
  CHECK(at(kLeft, kTop - 1) == 0xFF00FF00);
  CHECK(at(kLeft + 319, kTop + 7) == 0xFFFF0000);
  CHECK(at(kLeft + 319, kTop + 8) == 0xFF000000);
  CHECK(at(kLeft + 320, kTop) == 0xFF00FF00);
  // the CPU waits for the text's 107 cycles of a line, not for the borders
  CHECK(video.wait(kTop * cores::kc87::kLineCycles) == 107);
  CHECK(video.wait(kTop * cores::kc87::kLineCycles + 100) == 7);
  CHECK(video.wait(kTop * cores::kc87::kLineCycles + 107) == 0);
  CHECK(video.wait(0) == 0);
  // twenty rows of ten lines, the last two of each in the border's colour
  video.write_port_a(0x14);
  video.poke(0xEC00 + 40, 0x42);
  video.begin_frame();
  video.draw_until(cores::kc87::kFrameCycles);
  CHECK(at(kLeft, kTop + 8) == 0xFF00FF00);
  CHECK(at(kLeft, kTop + 10) == 0xFFFFFFFF);
  CHECK(video.wait((kTop + 9) * cores::kc87::kLineCycles) == 0);
}

TEST_CASE("KC 87: the plotter's steps become HP-GL", "[kc87]") {
  cores::kc87::Plotter plotter;
  const auto steps = [&](std::uint8_t lines, int count) {
    for (int step = 0; step < count; ++step) {
      plotter.write(lines);
      plotter.write(static_cast<std::uint8_t>(lines | 0x04));
    }
  };
  steps(0x01, 100); // right, the pen up
  steps(0x83, 50);  // up the page, the pen down
  steps(0x00, 100); // back left, the pen up
  plotter.end_frame();
  plotter.end_frame();
  const auto sent = plotter.printed();
  CHECK(std::string(sent.begin(), sent.end()) == "IN;SP1;\nPU400,0;PD;PD400,200;PU0,200;");
}

TEST_CASE("KC 87: every model starts, types and answers (local)", "[kc87][local]") {
  for (const char* model : {"Z9001", "KC85-1", "KC87.1", "KC87.2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("kc87", model);
      cores::testing::check_controls(machine);
      machine.run(200);
      INFO(screen(machine));
      CHECK(shows(machine, "robotron"));
      CHECK(shows(machine, "OS"));
      type(machine, "TIME\n");
      machine.run(20);
      INFO(screen(machine));
      CHECK(shows(machine, "TIME"));
      CHECK(shows(machine, "00:00:0"));
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(49.23).margin(0.01));
    }
  }
}

TEST_CASE("KC 87: BASIC in ROM calculates (local)", "[kc87][local]") {
  for (const char* model : {"KC87.1", "KC87.2"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("kc87", model);
      machine.run(200);
      type(machine, "BASIC\n");
      machine.run(60);
      type(machine, "\n");
      machine.run(200); // it counts its memory
      INFO(screen(machine));
      type(machine, "PRINT 6*7\n");
      machine.run(20);
      INFO(screen(machine));
      CHECK(shows(machine, " 42 "));
    }
  }
}

TEST_CASE("KC 87: a program loads from tape the same at both speeds (local)", "[kc87][local]") {
  const auto file = test_program();
  std::vector<int> frames;
  for (const bool accelerate : {true, false}) {
    TestMachine machine("kc87", "KC87.1", {{"accelerate", accelerate}});
    machine.run(200);
    machine.insert("tape", file, "go.kcc");
    type(machine, "GO\n");
    machine.run(20);
    machine.press({"Play Tape"}, 2, 2);
    type(machine, "\n");
    int count = 0;
    while (count < 2000 && machine.peek(0x2000) != 0x5A) {
      machine.run(1);
      ++count;
    }
    INFO("accelerate " << accelerate << "\n" << screen(machine));
    CHECK(machine.peek(0x2000) == 0x5A);
    CHECK(machine.memory(0x1000, 256) == std::vector<std::uint8_t>(file.begin() + 128, file.end()));
    frames.push_back(count);
  }
  CHECK(frames[0] * 2 < frames[1]);
}

TEST_CASE("KC 87: states replay with every board fitted (local)", "[kc87][local]") {
  TestMachine machine("kc87", "KC87.2",
                      {{"ram", std::string("64")}, {"graphics", std::string("krt")}, {"plotter", true}, {"floppy", true}});
  machine.run(60);
  cores::testing::check_replay(machine, 240, [](int frame) -> std::vector<std::string> {
    static const char* const kKeys[] = {"Key B", "Key A", "Key S", "Key I", "Key C", "Key Enter", "Key Enter", "P1 Left"};
    return frame % 20 < 6 ? std::vector<std::string>{kKeys[(frame / 20) % 8]} : std::vector<std::string>{};
  });
}
