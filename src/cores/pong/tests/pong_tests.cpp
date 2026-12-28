// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The pong core: each model's raster and picture, the console switches and paddles, the tones and their timing,
// the colour console, and the replay of a state.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_replay;
using cores::testing::TestMachine;

constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kBlack = 0xFF000000u;

std::uint32_t pixel(TestMachine& machine, int x, int y) {
  const auto view = machine.session().core().video();
  REQUIRE(x >= 0);
  REQUIRE(y >= 0);
  REQUIRE(x < view.width);
  REQUIRE(y < view.height);
  return view.pixels[static_cast<std::ptrdiff_t>(y) * view.pitch + x];
}

bool lit(TestMachine& machine, int x, int y) { return pixel(machine, x, y) == kWhite; }

int lit_count(TestMachine& machine, int x, int y0, int y1) {
  int count = 0;
  for (int y = y0; y < y1; ++y) {
    count += lit(machine, x, y) ? 1 : 0;
  }
  return count;
}

int first_lit(TestMachine& machine, int x, int y0, int y1) {
  for (int y = y0; y < y1; ++y) {
    if (lit(machine, x, y)) {
      return y;
    }
  }
  return -1;
}

void hold(TestMachine& machine, std::initializer_list<const char*> names, int frames, int gap = 2) {
  auto& session = machine.session();
  auto input = session.make_input();
  for (const char* name : names) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
  if (gap > 0) {
    machine.run(gap);
  }
}

void set_axis(TestMachine& machine, const char* name, std::int32_t value, int frames) {
  auto& session = machine.session();
  const auto index = session.controller().find_axis(name);
  INFO(name);
  REQUIRE(index.has_value());
  auto input = session.make_input();
  input.set_axis(*index, value);
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

// Runs the machine with the paddles parked at the top (so the ball is usually missed) until `done`.
bool run_until(TestMachine& machine, const std::function<bool()>& done, int frames) {
  const auto index = std::array<std::size_t, 2>{
      *machine.session().controller().find_axis("P1 Paddle"),
      *machine.session().controller().find_axis("P2 Paddle"),
  };
  for (int frame = 0; frame < frames; ++frame) {
    if (done()) {
      return true;
    }
    auto input = machine.session().make_input();
    input.set_axis(index[0], 1000);
    input.set_axis(index[1], 1000);
    machine.session().run_frame(input);
  }
  return done();
}

} // namespace

TEST_CASE("Pong: the models, their raster and their controls", "[pong]") {
  struct Expect {
    const char* model;
    int height;
    int virtual_width;
    bool two_axis;
    bool rifle;
    bool skill;
  };
  const std::array<Expect, 6> kModels = {{
      {"six625", 306, 377, false, true, false},
      {"six525", 258, 316, false, true, false},
      {"telstar", 258, 316, false, false, true},
      {"colour525", 258, 316, false, false, false},
      {"twaxis525", 258, 316, true, true, false},
      {"twaxis625", 306, 377, true, true, false},
  }};
  for (const auto& expect : kModels) {
    INFO(expect.model);
    TestMachine machine("pong", expect.model);
    machine.run(1);
    const auto view = machine.session().core().video();
    CHECK(view.width == 232); // 116 active clocks, two pixels each
    CHECK(view.height == expect.height);
    CHECK(view.virtual_width == expect.virtual_width);
    CHECK(view.virtual_height == expect.height);
    auto& controller = machine.session().controller();
    CHECK(controller.find_axis("P1 Paddle").has_value());
    CHECK(controller.find_axis("P2 Paddle").has_value());
    CHECK(controller.find_axis("P1 Paddle X").has_value() == expect.two_axis);
    CHECK(controller.find_axis("P2 Paddle X").has_value() == expect.two_axis);
    CHECK(controller.find_button("Game Select").has_value());
    CHECK(controller.find_button("Serve").has_value());
    CHECK(controller.find_button("Serve Mode").has_value());
    CHECK(controller.find_button("Reset").has_value());
    CHECK(controller.find_button("P1 Paddle Up").has_value());
    CHECK(controller.find_button("P2 Paddle Down").has_value());
    CHECK(controller.find_button("Skill Level").has_value() == expect.skill);
    CHECK(controller.find_button("Bat Size").has_value() == !expect.skill);
    CHECK(controller.find_button("Fire").has_value() == expect.rifle);
    CHECK(controller.find_button("Horizontal Motion").has_value() == expect.two_axis);
    CHECK(controller.find_axis("P1 Gun X").has_value() == expect.rifle);
  }
}

TEST_CASE("Pong: the default bindings cover the keys, the gamepads and the mouse", "[pong]") {
  const auto* factory = cores::find_core("pong");
  REQUIRE(factory != nullptr);
  const auto bindings = factory->default_bindings();
  for (const char* control :
       {"P1 Paddle Up", "P1 Paddle Down", "P2 Paddle Up", "P2 Paddle Down", "Game Select", "Serve", "Serve Mode",
        "Bat Size", "Ball Speed", "Ball Angles", "Skill Level", "Horizontal Motion", "Fire", "Reset"}) {
    INFO(control);
    REQUIRE(bindings.contains(control));
    CHECK_FALSE(bindings.at(control).empty());
  }
  CHECK(bindings.at("P1 Paddle Up").find("Pad1") != std::string::npos);
  CHECK(bindings.at("P1 Paddle Up").find("W") != std::string::npos);
  CHECK(bindings.at("P2 Paddle Up").find("Pad2") != std::string::npos);
  CHECK(bindings.at("Serve").find("Mouse Left") != std::string::npos);
}

TEST_CASE("Pong: the 625-line picture, its field, bats and score digits", "[pong]") {
  TestMachine machine("pong", "six625");
  machine.run(1);
  const auto view = machine.session().core().video();
  CHECK(view.height == 306);
  // top boundary lines 44 and 45 from clock 27 (x 54) to clock 99 (x 199)
  CHECK(lit(machine, 54, 44));
  CHECK(lit(machine, 199, 44));
  CHECK_FALSE(lit(machine, 52, 44));
  CHECK(lit(machine, 102, 45));
  CHECK_FALSE(lit(machine, 102, 46));
  // bottom boundary lines 274 and 275, dashed
  CHECK(lit(machine, 102, 274));
  CHECK(lit(machine, 102, 275));
  CHECK_FALSE(lit(machine, 102, 273));
  CHECK_FALSE(lit(machine, 100, 274)); // a clock's gap between the dashes
  // the centre net at clock 63 (x 126, 127)
  CHECK(lit(machine, 126, 100));
  CHECK(lit(machine, 127, 100));
  CHECK_FALSE(lit(machine, 128, 100));
  // the score digits of 0 and 0: the "0" top bars at lines 50 to 55
  CHECK(lit(machine, 106, 51)); // left "0" top bar, clocks 53..57
  CHECK(lit(machine, 115, 51));
  CHECK_FALSE(lit(machine, 100, 51)); // the tens "0" is blank
  CHECK(lit(machine, 142, 51));       // right "0" top bar, clocks 71..75
  // the centre of the "0" is hollow at the upper band
  CHECK_FALSE(lit(machine, 110, 58));
  CHECK(lit(machine, 107, 58)); // left vertical bar
}

TEST_CASE("Pong: the 525-line picture", "[pong]") {
  TestMachine machine("pong", "six525");
  machine.run(1);
  const auto view = machine.session().core().video();
  CHECK(view.height == 258);
  // top boundary lines 42 and 43; bottom boundary 232 and 233
  CHECK(lit(machine, 54, 42));
  CHECK(lit(machine, 102, 43));
  CHECK_FALSE(lit(machine, 102, 44));
  CHECK(lit(machine, 102, 232));
  CHECK(lit(machine, 102, 233));
  CHECK_FALSE(lit(machine, 102, 234));
  // score rows start at line 48, four lines each: band 0 is lines 48 to 51, band 1 is 52 to 55
  CHECK(lit(machine, 106, 49)); // left "0" top bar
  CHECK(lit(machine, 106, 53)); // band 1: the left vertical bar, clocks 53 and 54 (x 106..109)
  CHECK_FALSE(lit(machine, 110, 53)); // the hollow middle: clock 55 is x 110, 111
}

TEST_CASE("Pong: the paddles move the bats from the start", "[pong]") {
  TestMachine machine("pong", "six625");
  machine.run(2);
  // left bat at centre: 28 lines from 146 at clock 29 (x 58, 59)
  CHECK(first_lit(machine, 58, 46, 272) == 146);
  CHECK(lit_count(machine, 58, 46, 272) == 28);
  // the analogue axis places the bat anywhere over its range: 0 is the bottom, 1000 the top
  set_axis(machine, "P1 Paddle", 1000, 2);
  CHECK(first_lit(machine, 58, 46, 272) == 46);
  set_axis(machine, "P1 Paddle", 0, 2);
  CHECK(first_lit(machine, 58, 46, 272) == 248);
  // the buttons move it too: P1 Paddle Up from the middle
  TestMachine keys("pong", "six625");
  keys.run(2);
  const int before = first_lit(keys, 58, 46, 272);
  hold(keys, {"P1 Paddle Up"}, 4, 0);
  const int after = first_lit(keys, 58, 46, 272);
  CHECK(after < before);
  CHECK(lit_count(keys, 58, 46, 272) == 28);
  // P2's paddle is the right player's bat at clock 97 (x 194)
  set_axis(keys, "P2 Paddle", 1000, 2);
  CHECK(lit(keys, 194, 50));
  CHECK_FALSE(lit(keys, 194, 250));
}

TEST_CASE("Pong: bat size, ball speed and angles switches change the chip", "[pong]") {
  TestMachine machine("pong", "six625");
  machine.run(2);
  CHECK(lit_count(machine, 58, 60, 260) == 28); // large bats
  hold(machine, {"Bat Size"}, 2);
  CHECK(lit_count(machine, 58, 60, 260) == 14); // small bats
  hold(machine, {"Bat Size"}, 2);
  CHECK(lit_count(machine, 58, 60, 260) == 28);
  // Serve Mode and Reset: with manual serve the picture holds still until Serve is pressed
  hold(machine, {"Serve Mode"}, 2, 0);
  hold(machine, {"Reset"}, 2, 0);
  machine.run(2);
  const auto still = machine.picture();
  machine.run(3);
  CHECK(machine.picture() == still);
  hold(machine, {"Serve"}, 2, 0);
  const auto served = machine.picture();
  machine.run(3);
  CHECK(machine.picture() != served);
}

TEST_CASE("Pong: the game select and the Telstar's three games and skill levels", "[pong]") {
  TestMachine machine("pong", "telstar");
  hold(machine, {"Serve Mode"}, 2, 0); // manual serve
  hold(machine, {"Reset"}, 2, 0);      // the ball waits out of the picture
  machine.run(1);
  // tennis: the centre net is at clock 63 (x 126), no side boundaries
  CHECK(lit(machine, 126, 100));
  CHECK_FALSE(lit(machine, 54, 70));
  // one press: hockey (soccer), with its side boundaries outside the goal opening (525: goal 82 to 192)
  hold(machine, {"Game Select"}, 2);
  CHECK(lit(machine, 126, 100)); // soccer still has the centre line
  CHECK(lit(machine, 54, 70));
  CHECK_FALSE(lit(machine, 54, 100)); // the goal opening at line 100
  // two presses: handball (squash): the solid left wall, no centre net
  hold(machine, {"Game Select"}, 2);
  CHECK_FALSE(lit(machine, 126, 100));
  CHECK(lit(machine, 54, 100));
  // three presses: back to tennis
  hold(machine, {"Game Select"}, 2);
  CHECK(lit(machine, 126, 100));

  // the skill switch: level 1 has large bats, level 2 small bats, level 3 small and fast
  TestMachine skills("pong", "telstar");
  hold(skills, {"Serve Mode"}, 2, 0);
  hold(skills, {"Reset"}, 2, 0);
  skills.run(1);
  CHECK(lit_count(skills, 58, 46, 230) == 28);
  hold(skills, {"Skill Level"}, 2);
  CHECK(lit_count(skills, 58, 46, 230) == 14);
  hold(skills, {"Skill Level"}, 2);
  CHECK(lit_count(skills, 58, 46, 230) == 14);
  hold(skills, {"Skill Level"}, 2);
  CHECK(lit_count(skills, 58, 46, 230) == 28);
}

TEST_CASE("Pong: only the generic consoles have the rifle", "[pong]") {
  TestMachine machine("pong", "six625");
  machine.run(1);
  // three presses of Game Select reach Practice, then Rifle 1: no field, only the target and the score (hidden)
  hold(machine, {"Game Select"}, 2);
  hold(machine, {"Game Select"}, 2);
  hold(machine, {"Game Select"}, 2);
  CHECK_FALSE(lit(machine, 126, 100)); // squash has no net
  hold(machine, {"Game Select"}, 2);
  // rifle 1: no field at all
  CHECK_FALSE(lit(machine, 100, 44)); // no top boundary
  CHECK_FALSE(lit(machine, 100, 274));
  CHECK_FALSE(lit(machine, 54, 100));
  // the target is a 2.5 us by 14 lines block: find its lit pixels
  const auto view = machine.session().core().video();
  int target_pixels = 0;
  for (int y = 46; y < 260; ++y) {
    for (int x = 0; x < view.width; ++x) {
      target_pixels += lit(machine, x, y) ? 1 : 0;
    }
  }
  CHECK(target_pixels > 0);
  // Fire: the shots are counted, but the score stays hidden until 15 shots
  hold(machine, {"Fire"}, 2);
  // a shot increments the counter; hidden score: the score digits' area stays black
  int score_pixels = 0;
  for (int y = 50; y < 80; ++y) {
    for (int x = 96; x < 152; ++x) {
      score_pixels += lit(machine, x, y) ? 1 : 0;
    }
  }
  CHECK(score_pixels == 0);
}

TEST_CASE("Pong: the colour console shows the AY-3-8515's colours", "[pong]") {
  TestMachine machine("pong", "colour525");
  machine.run(1);
  // tennis: background green, field yellow, right player magenta, left player blue, ball white
  CHECK(pixel(machine, 10, 10) == 0xFF00C000u); // green background
  CHECK(pixel(machine, 54, 42) == 0xFFF0E000u); // yellow top boundary
  CHECK(pixel(machine, 58, 130) == 0xFF0040D0u); // blue left bat
  CHECK(pixel(machine, 194, 130) == 0xFFD000C0u); // magenta right bat
  CHECK(pixel(machine, 106, 49) == 0xFFF0E000u); // the score is the field's colour
  // the ball is white
  const auto view = machine.session().core().video();
  int white_pixels = 0;
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x < view.width; ++x) {
      white_pixels += pixel(machine, x, y) == kWhite ? 1 : 0;
    }
  }
  CHECK(white_pixels >= 10); // the ball: 1 us by 5 lines = 4 by 5 pixels
  // soccer: blue background, cyan field, dark blue right player, red left player
  hold(machine, {"Game Select"}, 2);
  CHECK(pixel(machine, 10, 10) == 0xFF0040D0u); // blue background
  CHECK(pixel(machine, 54, 70) == 0xFF00C8E0u); // cyan side boundary
  CHECK(pixel(machine, 58, 130) == 0xFFE02020u); // red left goalkeeper
  CHECK(pixel(machine, 194, 130) == 0xFF1010A0u); // dark blue right goalkeeper
}

TEST_CASE("Pong: the two-axis console moves the bats sideways", "[pong]") {
  TestMachine machine("pong", "twaxis525");
  machine.run(2);
  set_axis(machine, "P1 Paddle", 1000, 2); // put the bat near the top, clear of the ball
  set_axis(machine, "P1 Paddle X", 0, 2);
  CHECK(lit(machine, 56, 55)); // clock 28: the left edge of the left half
  set_axis(machine, "P1 Paddle X", 1000, 2);
  CHECK(lit(machine, 124, 55)); // clock 62: next to the centre line
  CHECK_FALSE(lit(machine, 56, 55));
  set_axis(machine, "P1 Paddle X", 500, 2);
  CHECK(lit(machine, 90, 55)); // middle of the left half: clock 45, x 90
  // the horizontal motion switch turns the sideways movement off: back to the fixed baseline at 14.5 us
  hold(machine, {"Horizontal Motion"}, 2);
  CHECK(lit(machine, 58, 55));
  CHECK_FALSE(lit(machine, 90, 55));
}

TEST_CASE("Pong: a score is drawn, and Reset clears it", "[pong]") {
  TestMachine machine("pong", "six625");
  machine.run(1);
  auto score_pixels = [&] {
    int count = 0;
    for (int y = 50; y < 80; ++y) {
      for (int x = 96; x < 152; ++x) {
        count += lit(machine, x, y) ? 1 : 0;
      }
    }
    return count;
  };
  const int initial = score_pixels(); // the two "0"s
  CHECK(initial > 0);
  const bool scored = run_until(machine, [&] { return score_pixels() != initial; }, 600);
  REQUIRE(scored);
  machine.run(1);
  CHECK(score_pixels() != initial);
  hold(machine, {"Reset"}, 2);
  machine.run(1);
  CHECK(score_pixels() == initial); // scores cleared, back to 0 and 0
}

TEST_CASE("Pong: 600 frames give 10 seconds at 60 Hz and 12 at 50 Hz", "[pong]") {
  const auto audio_frames = [](TestMachine& machine, int frames) {
    const auto idle = machine.session().make_input();
    std::size_t total = 0;
    int peak = 0;
    for (int frame = 0; frame < frames; ++frame) {
      machine.session().run_frame(idle);
      const auto audio = machine.session().core().audio();
      total += audio.frames();
      for (const std::int16_t sample : audio.samples) {
        peak = std::max(peak, std::abs(static_cast<int>(sample)));
      }
    }
    return std::pair{total, peak};
  };
  {
    TestMachine pal("pong", "six625");
    const auto [frames, peak] = audio_frames(pal, 600);
    // 600 * 39,936 / 2,012,160 = 11.91 s
    CHECK(frames > 11 * 48000);
    CHECK(frames < 13 * 48000);
    CHECK(std::abs(static_cast<int>(frames) - 571604) < 2000);
    CHECK(peak > 500); // the tones are heard
  }
  {
    TestMachine ntsc("pong", "six525");
    const auto [frames, peak] = audio_frames(ntsc, 600);
    // 600 * 33,536 / 2,012,160 = 10.00 s
    CHECK(std::abs(static_cast<int>(frames) - 480000) < 500);
    CHECK(peak > 500);
  }
}

TEST_CASE("Pong: a saved state replays the same", "[pong]") {
  TestMachine machine("pong", "six625");
  check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    std::vector<std::string> buttons;
    if (frame % 17 == 0) {
      buttons.emplace_back("P1 Paddle Up");
    }
    if (frame % 23 == 0) {
      buttons.emplace_back("P2 Paddle Down");
    }
    if (frame == 60) {
      buttons.emplace_back("Game Select");
    }
    return buttons;
  });
  // and every model boots and runs a few frames
  for (const char* model : {"telstar", "six625", "six525", "colour525", "twaxis525", "twaxis625"}) {
    TestMachine other("pong", model);
    other.run(4);
    CHECK(other.picture().size() > 0);
  }
}
