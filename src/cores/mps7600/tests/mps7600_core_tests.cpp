// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

// The chip's registers, by the "Registers" domain.
constexpr std::uint16_t kScoreB = 1;
constexpr std::uint16_t kPhase = 2;
constexpr std::uint8_t kPlaying = 1;

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 500 || value < -500; });
}

} // namespace

TEST_CASE("MPS 7600: each console plays, is heard and has its own lines", "[mps7600]") {
  struct Expected {
    const char* model;
    int height;
  };
  for (const auto& [model, height] :
       {Expected{"sc8000", 236}, Expected{"vs7", 236}, Expected{"tvg2000k", 288}, Expected{"tvg3000h", 288}}) {
    INFO(model);
    TestMachine machine("mps7600", model);
    machine.run(2);
    CHECK(machine.session().core().video().height == height);
    CHECK(machine.lit_pixels() > 1000);
    bool heard = false;
    CHECK(machine.run_until(
        [&] {
          heard = heard || audible(machine);
          return heard;
        },
        900));
  }
}

TEST_CASE("MPS 7600: the switches choose the game and how it is played", "[mps7600]") {
  TestMachine machine("mps7600", "tvg2000k");
  machine.run(2);
  const auto tennis = machine.picture();
  machine.press({"Game Select"});
  CHECK(machine.rows_changed(tennis) > 200); // another colour
  machine.press({"Manual Serve"});
  machine.run(300);
  CHECK(machine.peek(kPhase, "Registers") == 0);
  machine.press({"Serve"});
  CHECK(machine.peek(kPhase, "Registers") == kPlaying);
}

TEST_CASE("MPS 7600: a paddle turns with the buttons and with the axis", "[mps7600]") {
  TestMachine machine("mps7600", "sc8000");
  machine.run(1);
  const auto before = machine.picture();
  machine.press({"P1 Down"}, 20, 0);
  CHECK(machine.rows_changed(before) >= 32); // the bat's sixteen lines, here and there
  auto input = machine.session().make_input();
  const auto axis = machine.session().controller().find_axis("P1 Paddle Y");
  REQUIRE(axis.has_value());
  const auto low = machine.picture();
  input.set_axis(*axis, 10);
  machine.session().run_frame(input);
  CHECK(machine.rows_changed(low) >= 24);
}

TEST_CASE("MPS 7600: the light gun is aimed with the pointer", "[mps7600]") {
  TestMachine machine("mps7600", "sc8000", {{"game", std::string("target")}});
  auto& session = machine.session();
  REQUIRE(machine.run_until([&] { return machine.peek(kPhase, "Registers") == kPlaying; }, 200));
  // where the lit square is
  const auto video = session.core().video();
  int left = video.width;
  int top = video.height;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      if (video.row(y)[static_cast<std::size_t>(x)] != 0xFF000000u) {
        left = std::min(left, x);
        top = std::min(top, y);
      }
    }
  }
  REQUIRE(left < video.width);
  auto input = session.make_input();
  input.set_axis(*session.controller().find_axis("Gun X"), (left + 6) * 1024 / video.width);
  input.set_axis(*session.controller().find_axis("Gun Y"), (top + 10) * 1024 / video.height);
  input.set_pressed(*session.controller().find_button("Gun Trigger"), true);
  session.run_frame(input);
  CHECK(machine.peek(kScoreB, "Registers") == 1);
}

TEST_CASE("MPS 7600: a state in the middle of a volley plays on the same", "[mps7600]") {
  TestMachine machine("mps7600", "tvg3000h", {{"game", std::string("hockey")}});
  check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    return {frame / 40 % 2 == 0 ? "P1 Down" : "P1 Up", frame / 25 % 2 == 0 ? "P2 Up" : "P2 Down"};
  });
}
