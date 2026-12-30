// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/odyssey/odyssey.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>

namespace {

using namespace vitrine;
using namespace cores::odyssey;
using cores::testing::TestMachine;

TEST_CASE("Odyssey spot delays and one-shot sizes", "[odyssey]") {
  Circuit circuit;
  Controls controls;
  controls.knobs[Horizontal1] = controls.knobs[Vertical1] = 0;
  controls.knobs[Horizontal2] = controls.knobs[Vertical2] = 1000;
  const auto card = numbered_card(1);
  const auto spots = circuit.scan(card, controls, 0);
  CHECK(spots[0].x == 90 * 256);
  CHECK(spots[0].y == 16 * 256);
  CHECK(spots[1].x == 620 * 256);
  CHECK(spots[1].y == 259 * 256);
  CHECK(spots[3].x / 256 == spots[2].x / 256);
  CHECK(spots[3].active(0));
  CHECK(spots[3].active(261));
  for (const auto& spot : spots) {
    CHECK(spot.width == 6848);
  }
  for (int i = 0; i < 3; ++i) {
    CHECK(spots[i].height == 3348);
  }
  controls.width = 50;
  controls.height = 15;
  controls.knobs[Centre] = 1000;
  const auto wide = circuit.scan(card, controls, 0);
  CHECK(wide[3].x < spots[3].x);
  CHECK(wide[0].width / 256 == 64);
  CHECK(wide[2].height / 256 == 27);
  CHECK_FALSE(circuit.scan(numbered_card(7), controls, 0)[3].active(0));
}

TEST_CASE("Odyssey card nets control supply and coincidence", "[odyssey]") {
  const int masks[] = {0, 15, 3, 7, 3, 7, 2, 15, 15, 2, 7, 15, 3};
  for (int i = 1; i <= 12; ++i) {
    CAPTURE(i);
    const auto card = numbered_card(i);
    Circuit circuit;
    Controls controls;
    controls.knobs[Horizontal1] = controls.knobs[Horizontal2] = 444;
    circuit.roulette_x = 2800000;
    circuit.roulette_y = 3080000;
    const int initial = circuit.horizontal;
    const auto spots = circuit.scan(card, controls, 0);
    for (int j = 0; j < 4; ++j) {
      CHECK(spots[j].enabled == ((masks[i] & (1 << j)) != 0));
    }
    CHECK((circuit.horizontal != initial) == ((masks[i] & 4) != 0));
    circuit.scan(card, controls, 138);
    CHECK(circuit.crowbar == (i == 4 || i == 5 || i == 7 || i == 12));
    CHECK(circuit.second == ((masks[i] & 4) != 0));
    const auto next = circuit.scan(card, controls, 139);
    if (i == 4 || i == 5 || i == 12) {
      CHECK_FALSE(next[1].enabled);
    }
    if (i == 5 || i == 7) {
      CHECK_FALSE(next[2].enabled);
    }
    circuit.reset(false);
    CHECK_FALSE(circuit.crowbar);
    CHECK_FALSE(circuit.second);
  }
  CHECK(Card("2-4;6-8;8-20").feeds(20));
  CHECK_FALSE(Card("6-8").feeds(8));
  CHECK_THROWS(Card("2-45"));
}

TEST_CASE("Odyssey C1 crossing and English follow the last return", "[odyssey]") {
  const auto card = numbered_card(1);
  for (int speed : {0, 1000}) {
    Controls controls;
    controls.knobs[Speed] = speed;
    Circuit circuit;
    circuit.horizontal = 3600000;
    int lines = 0;
    while (circuit.horizontal > 1800000 && lines < 60000) {
      circuit.scan(card, controls, 0);
      ++lines;
    }
    const int milliseconds = lines * 1000 / 15720;
    CHECK(std::abs(milliseconds - (speed == 0 ? 1540 : 520)) < 25);
    circuit.reset(true);
    lines = 0;
    while (circuit.horizontal < 3600000 && lines < 80000) {
      circuit.scan(card, controls, 0);
      ++lines;
    }
    CHECK(std::abs(lines * 1000 / 15720 - (speed == 0 ? 3600 : 550)) < 45);
    controls.knobs[English2] = 0;
    const int before = circuit.vertical;
    for (int i = 0; i < 15720; ++i) {
      circuit.scan(card, controls, 0);
    }
    CHECK(circuit.vertical > before + 1200000);
    CHECK(circuit.vertical < 4400000);
  }
}

TEST_CASE("Odyssey rifle senses white and reset restores the target", "[odyssey]") {
  TestMachine machine("odyssey", "", {{"card", std::int64_t{9}}});
  auto& session = machine.session();
  auto input = session.make_input();
  input.set_axis(*session.controller().find_axis("P2 Horizontal"), 460);
  auto run = [&](bool trigger) {
    input.set_pressed(*session.controller().find_button("Trigger"), trigger);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input);
    }
    const auto view = session.core().video();
    int white = 0;
    for (int y = 0; y < view.height; ++y) {
      for (auto pixel : view.row(y)) {
        white += (pixel & 255) > 128;
      }
    }
    return white;
  };
  REQUIRE(run(false) > 100);
  input.set_axis(*session.controller().find_axis("Pointer X"), 0);
  CHECK(run(true) > 100);
  run(false);
  input.set_axis(*session.controller().find_axis("Pointer X"), 500);
  CHECK(run(true) == 0);
  input.set_pressed(*session.controller().find_button("P2 Reset"), true);
  CHECK(run(false) > 100);
}

TEST_CASE("Odyssey makes ten seconds of silence", "[odyssey]") {
  TestMachine machine("odyssey", "");
  auto& session = machine.session();
  auto input = session.make_input();
  std::size_t samples = 0;
  for (int i = 0; i < 600; ++i) {
    session.run_frame(input);
    const auto audio = session.core().audio();
    samples += audio.frames();
    REQUIRE(std::ranges::all_of(audio.samples, [](auto value) { return value == 0; }));
  }
  CHECK(samples == 480000);
}

TEST_CASE("Odyssey Table Tennis returns in both directions with untouched knobs", "[odyssey]") {
  const auto card = numbered_card(1);
  Circuit circuit;
  Controls controls;
  int returns = 0;
  for (int line = 0; line < 15720 * 5; ++line) {
    const bool last = circuit.second;
    circuit.scan(card, controls, line % 262);
    if (last != circuit.second) {
      ++returns;
    }
  }
  CHECK(returns >= 4);
}

TEST_CASE("Odyssey handball has a separate wall return", "[odyssey]") {
  Controls controls;
  const auto card = numbered_card(8);
  Circuit circuit;
  circuit.reset(true);
  circuit.horizontal = 3526000; // auxiliary divider at mid-travel, 3.526 V
  circuit.scan(card, controls, 137);
  CHECK(circuit.right);
  CHECK(circuit.second);
  CHECK_FALSE(circuit.crowbar);
}

TEST_CASE("Odyssey overlays change only the displayed picture", "[odyssey]") {
  TestMachine machine("odyssey", "", {{"card", std::int64_t{9}}});
  auto& session = machine.session();
  emu::SettingsValues settings(session.factory().settings_schema());
  auto input = session.make_input();
  input.set_pressed(*session.controller().find_button("Trigger"), true);
  const auto start = session.save_state();
  session.run_frame(input);
  const auto bare = session.digest();
  const auto state = session.save_state();
  for (const auto& option : session.factory().settings_schema().find("overlay")->options) {
    CAPTURE(option.value);
    session.load_state(start);
    settings.set("overlay", option.value);
    session.core().put_settings(settings);
    session.run_frame(input);
    CHECK((session.digest().video == bare.video) == (option.value == "off"));
    CHECK((session.save_state() == state));
  }
}

TEST_CASE("Odyssey live card change and replay", "[odyssey]") {
  for (const std::string model : {"odyssey", "bk12", "odyssee", "overkal"}) {
    CAPTURE(model);
    TestMachine machine("odyssey", model);
    cores::testing::check_replay(machine, 30, [](int frame) {
      if (frame == 17) {
        return std::vector<std::string>{"Card 3"};
      }
      return std::vector<std::string>{frame < 10 ? "P1 English +" : "P2 Vertical -"};
    });
    const auto expected = model == "bk12"      ? 0x8450cf2f0911cc41ULL
                          : model == "overkal" ? 0x69ae6b55b298d31dULL
                                               : 0x1fb67cb6944bce01ULL;
    CHECK(machine.session().digest().video == expected);
  }
}

} // namespace
