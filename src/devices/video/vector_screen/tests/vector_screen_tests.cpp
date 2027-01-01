// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vector_screen/vector_screen.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

using vitrine::devices::BeamStroke;
using vitrine::devices::LightFilter;
using vitrine::devices::VectorScreen;

namespace {

constexpr int kWidth = 360;
constexpr int kHeight = 480;
constexpr std::array<int, 3> kWhite = {256, 256, 256};

struct Picture {
  std::vector<std::uint32_t> pixels = std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight);
  // the blue, which has all of the light
  [[nodiscard]] int at(int x, int y) const {
    return static_cast<int>(pixels[static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)] & 0xFF);
  }
  [[nodiscard]] int lit() const {
    int count = 0;
    for (const std::uint32_t pixel : pixels) {
      count += (pixel & 0xFFFFFF) != 0 ? 1 : 0;
    }
    return count;
  }
};

// A unit is a dot.
Picture shown(const std::vector<BeamStroke>& strokes, int glow = 0, std::span<const LightFilter> sheet = {}) {
  VectorScreen screen(kWidth / 2, kHeight / 2);
  screen.set_size(kWidth, kHeight);
  screen.set_glow(glow);
  screen.draw(strokes, kWhite, 100);
  Picture picture;
  screen.develop(picture.pixels.data(), kWidth, sheet);
  return picture;
}

} // namespace

TEST_CASE("Vector screen: lines are where they were drawn, and a slow one is brighter", "[vector_screen]") {
  const Picture fast = shown({{-100, 50, 100, 50, 200 * 40}});
  CHECK(fast.at(180, 190) > 60);
  CHECK(std::abs(fast.at(180, 189) - fast.at(180, 190)) < 12); // it runs between the two rows
  CHECK(fast.at(180, 200) == 0);
  CHECK(fast.at(70, 190) == 0);
  CHECK(fast.at(290, 190) == 0);
  const Picture slow = shown({{-100, 50, 100, 50, 200 * 160}});
  CHECK(slow.at(180, 190) > fast.at(180, 190) + 40);

  // The same line in pieces has the same light all along
  const Picture pieces = shown({{-100, 50, -20, 50, 80 * 40}, {-20, 50, 100, 50, 120 * 40}});
  for (int x = 90; x < 270; ++x) {
    REQUIRE(std::abs(pieces.at(x, 190) - fast.at(x, 190)) < 6);
  }
}

TEST_CASE("Vector screen: all directions are as bright, and a spot is round", "[vector_screen]") {
  // As much light to a dot of length, whichever way
  const Picture level = shown({{-100, 0, 100, 0, 200 * 60}});
  const Picture upright = shown({{0, -100, 0, 100, 200 * 60}});
  const Picture slanting = shown({{-100, -100, 100, 100, 283 * 60}});
  CHECK(std::abs(level.lit() - upright.lit()) < 20);
  CHECK(std::abs(level.at(180, 240) - upright.at(180, 240)) < 8);
  CHECK(slanting.at(180, 239) > level.at(180, 240) - 8);

  const Picture spot = shown({{10, 10, 10, 10, 400}});
  CHECK(spot.at(190, 230) > 100);
  CHECK(spot.at(187, 230) == spot.at(190, 227));
  CHECK(spot.at(190, 220) == 0);
}

TEST_CASE("Vector screen: nothing is drawn outside the tube", "[vector_screen]") {
  const Picture through = shown({{-1000, 0, 1000, 0, 2000 * 60}});
  CHECK(through.at(0, 240) > 60);
  CHECK(through.at(kWidth - 1, 240) > 60);
  CHECK(shown({{500, 500, 900, 900, 100'000}}).lit() == 0);
}

TEST_CASE("Vector screen: what is bright has a halo, which fades with the distance", "[vector_screen]") {
  const std::vector<BeamStroke> spot{{0, 0, 0, 0, 4000}};
  const Picture bare = shown(spot);
  const Picture glowing = shown(spot, 100);
  CHECK(bare.at(190, 240) == 0);
  CHECK(glowing.at(190, 240) > glowing.at(200, 240));
  CHECK(glowing.at(200, 240) > 0);
  CHECK(glowing.at(180, 240) >= bare.at(180, 240));
  // The same on all sides, and none far away. The middle lies between two dots.
  CHECK(std::abs(glowing.at(190, 240) - glowing.at(169, 240)) <= 1);
  CHECK(std::abs(glowing.at(190, 240) - glowing.at(180, 250)) <= 1);
  CHECK(glowing.at(20, 20) == 0);
  CHECK(shown(spot, 300).at(190, 240) > glowing.at(190, 240));
  // Light with colours has a halo of its own colour
  VectorScreen screen(kWidth / 2, kHeight / 2);
  screen.set_size(kWidth, kHeight);
  screen.set_glow(100);
  screen.draw(spot, {256, 0, 0}, 100);
  Picture red;
  screen.develop(red.pixels.data(), kWidth);
  const std::uint32_t beside = red.pixels[240 * kWidth + 190];
  CHECK((beside >> 16 & 0xFF) > 0);
  CHECK((beside & 0xFFFF) == 0);
}

TEST_CASE("Vector screen: a bright line comes through a coloured sheet paler than a faint one", "[vector_screen]") {
  const std::vector<LightFilter> blue(static_cast<std::size_t>(kWidth) * kHeight,
                                      LightFilter{{26, 64, 256}, {0, 10, 40}});
  const auto red_to_blue = [&](int light) {
    const std::uint32_t dot = shown({{-100, 0, 100, 0, light}}, 0, blue).pixels[240 * kWidth + 180];
    return static_cast<int>((dot >> 16 & 0xFF) * 100 / (dot & 0xFF));
  };
  CHECK(red_to_blue(200 * 40) < 25);
  CHECK(red_to_blue(200 * 2000) > 60);
  CHECK(shown({}, 0, blue).pixels[0] == 0xFF000A28); // the sheet itself, where the tube is dark
}
