// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/controller.h"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>

using namespace vitrine::emu;

TEST_CASE("player_number follows BizHawk's P<n> prefix", "[emu][controller]") {
  CHECK(player_number("P1 Up") == 1);
  CHECK(player_number("P12 Fire") == 12);
  CHECK(player_number("Reset") == 0);
  CHECK(player_number("Key Space") == 0);
  CHECK(player_number("P1") == 0);       // no trailing space
  CHECK(player_number("Play Tape") == 0);
  CHECK(player_number("PX Up") == 0);
}

TEST_CASE("ControllerDefinition indexes controls and rejects duplicates", "[emu][controller]") {
  ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  const auto paddle = def.add_axis("P1 Paddle", {0, 255, 128});
  CHECK(up == 0);
  CHECK(fire == 1);
  CHECK(paddle == 0);
  CHECK(def.find_button("P1 Fire") == fire);
  CHECK(def.find_axis("P1 Paddle") == paddle);
  CHECK_FALSE(def.find_button("P1 Paddle").has_value());
  CHECK_THROWS_AS(def.add_button("P1 Up"), std::invalid_argument);
  CHECK_THROWS_AS(def.add_axis("P1 Fire", {}), std::invalid_argument);
}

TEST_CASE("log_groups orders console first, then players, axes before buttons", "[emu][controller]") {
  ControllerDefinition def("Test");
  def.add_button("P2 Fire");    // button 0
  def.add_button("P1 Up");      // button 1
  def.add_button("Reset");      // button 2
  def.add_axis("P1 Paddle", {});  // axis 0
  def.add_button("Key A");      // button 3

  const auto groups = def.log_groups();
  REQUIRE(groups.size() == 3);
  // console: Reset, Key A
  REQUIRE(groups[0].size() == 2);
  CHECK((!groups[0][0].is_axis && groups[0][0].index == 2));
  CHECK((!groups[0][1].is_axis && groups[0][1].index == 3));
  // player 1: the paddle axis first, then Up
  REQUIRE(groups[1].size() == 2);
  CHECK((groups[1][0].is_axis && groups[1][0].index == 0));
  CHECK((!groups[1][1].is_axis && groups[1][1].index == 1));
  // player 2
  REQUIRE(groups[2].size() == 1);
  CHECK(groups[2][0].index == 0);
}

TEST_CASE("InputFrame holds buttons beyond one word and resets axes to neutral", "[emu][controller]") {
  ControllerDefinition def("Keyboard");
  for (int i = 0; i < 90; ++i) {
    def.add_button("Key " + std::to_string(i));
  }
  def.add_axis("P1 X", {-100, 100, 7});

  InputFrame in(def);
  CHECK(in.button_count() == 90);
  CHECK(in.axis(0) == 7);
  in.set_pressed(0, true);
  in.set_pressed(64, true);
  in.set_pressed(89, true);
  in.set_axis(0, -50);
  CHECK(in.pressed(0));
  CHECK(in.pressed(64));
  CHECK(in.pressed(89));
  CHECK_FALSE(in.pressed(63));
  in.set_pressed(64, false);
  CHECK_FALSE(in.pressed(64));

  in.clear();
  CHECK_FALSE(in.pressed(0));
  CHECK(in.axis(0) == 7);
  CHECK(in == InputFrame(def));
}
