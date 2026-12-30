// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/handhelds/running_order.h"
#include "cores/handhelds/shapes.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::cores::handhelds;

namespace {

constexpr int kFrame = 1000;

std::uint32_t pixel(const Panel& panel, int x, int y) {
  const auto view = panel.view();
  return view.pixels[static_cast<std::ptrdiff_t>(y) * view.pitch + x];
}
int red(std::uint32_t colour) { return static_cast<int>((colour >> 16) & 0xFF); }

} // namespace

TEST_CASE("Handhelds: a light glows by the time it is on, and buttons and switches move", "[handhelds]") {
  const std::vector<Light> lights = {disc(0, 0, 40, 40, 20), disc(1, 0, 100, 40, 20)};
  const std::vector<Button> buttons = {key("Fire", "Space", 0, 1, 20, 100, 60, 40, "")};
  const std::vector<Switch> switches = {
      slide("Skill Switch", "1", "Skill level", {{"1", 1, 1}, {"2", 1, 2}}, 100, 110, 40, 12)};
  Panel panel(160, 160, {40, 40, 40});
  panel.finish(lights, buttons, switches);
  LightMeter meter(2, 1);
  meter.show(0, 1, 1);           // the first for the whole frame but its last twentieth
  meter.show(kFrame - 50, 2, 1); // and there the second
  meter.end_frame(kFrame, kFrame);
  const std::array<bool, 1> up = {false};
  const std::array<bool, 1> down = {true};
  const std::array<std::size_t, 1> first = {0};
  const std::array<std::size_t, 1> second = {1};
  panel.draw(meter, up, first);
  CHECK(red(pixel(panel, 40, 40)) > 240);
  CHECK(red(pixel(panel, 100, 40)) > 60);
  CHECK(red(pixel(panel, 100, 40)) < 160);
  const std::uint32_t knob = pixel(panel, 106, 113);
  const std::uint32_t cap = pixel(panel, 50, 104);
  panel.draw(meter, down, second);
  CHECK(pixel(panel, 106, 113) != knob);
  CHECK(pixel(panel, 50, 104) != cap);
  panel.draw(meter, up, first);
  CHECK(pixel(panel, 106, 113) == knob);
  CHECK(pixel(panel, 50, 104) == cap);

  const auto places = panel.picture_keys();
  REQUIRE(places.size() == 2);
  CHECK(places[0].control == "Skill Switch");
  CHECK(places[1].control == "Fire");
  CHECK(places[1].x == 0.125f);
}

TEST_CASE("Handhelds: the debugger's order and the chip's lead back to each other", "[handhelds]") {
  const RunningOrder order(8, [](std::uint16_t place) { return static_cast<std::uint16_t>((place + 3) % 8); });
  CHECK(order.address(9) == 11);
  for (std::uint32_t address = 0; address < 32; ++address) {
    CHECK(order.address(order.order(address)) == address);
  }
}
