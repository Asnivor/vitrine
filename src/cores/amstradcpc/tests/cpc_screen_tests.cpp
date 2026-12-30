// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcScreenTests (the machine's picture): a normally synchronised machine never
// rolls; a short HSYNC shifts the picture as the Gate Array's C-HSYNC table says (ACCC 14.4); the display
// area is bounded and roughly centred; the green screen is monochrome and the colour monitor colour.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <cstdio>
#include <set>

using namespace cpc_test;
using cores::cpc::Model;

TEST_CASE("CPC screen: normal operation never rolls", "[amstradcpc][screen]") {
  auto m = make_machine(Model::Cpc6128);
  for (int i = 0; i < 120; ++i) {
    frames(*m, 1, false);
    INFO("frame " << i);
    CHECK_FALSE(m->monitor.rolled);
  }
}

TEST_CASE("CPC screen: a short HSYNC shifts the picture as the C-HSYNC table says", "[amstradcpc][screen]") {
  const auto edge = [](int r3) {
    auto s = boot();
    run(*s, 250);
    type(*s, "border 0");
    run(*s, 20);
    char cmd[64];
    std::snprintf(cmd, sizeof cmd, "out &bc00,3:out &bd00,&%02X", 0x80 | r3);
    type(*s, cmd);
    run(*s, 50);
    const auto v = s->core().video();
    const int y = v.height / 2;
    int x = 0;
    while (x < v.width && (v.row(y)[static_cast<std::size_t>(x)] & 0xFF) < 50) {
      ++x;
    }
    return x;
  };
  const int baseline = edge(6);
  CHECK(edge(14) == baseline);  // R3 of 6 and over all give a 4 us C-HSYNC
  const int five = edge(5) - baseline, four = edge(4) - baseline;
  INFO("R3 = 5: " << five << ", R3 = 4: " << four);
  CHECK(five >= 6);
  CHECK(five <= 8);
  CHECK(four - five >= 7);
  CHECK(four - five <= 9);
}

TEST_CASE("CPC screen: the display area is bounded and roughly centred", "[amstradcpc][screen]") {
  auto s = boot();
  run(*s, 250);
  type(*s, "border 26");
  run(*s, 40);
  const auto v = s->core().video();
  const auto border = v.row(0)[0];
  const auto paper_on = [&](int y) {
    for (const auto px : v.row(y)) {
      if (px != border) {
        return true;
      }
    }
    return false;
  };
  int top = -1, bottom = -1;
  for (int y = 0; y < v.height; ++y) {
    if (paper_on(y)) {
      top = top < 0 ? y : top;
      bottom = y;
    }
  }
  REQUIRE(top >= 0);
  CHECK(top > 0);
  CHECK(bottom < v.height - 1);
  const int height = bottom - top + 1;
  CHECK(height > 360);  // 25 rows of 8 scanlines, doubled, is 400
  CHECK(height < 440);
  CHECK(std::abs(top - (v.height - 1 - bottom)) < 40);
}

TEST_CASE("CPC screen: the green screen is monochrome, the colour monitor colour", "[amstradcpc][screen]") {
  {
    auto s = boot("CPC6128", {}, {{"display", "GT65"}});
    run(*s, 200);
    const auto v = s->core().video();
    std::set<std::uint32_t> shades;
    bool only_green = true;
    for (int y = 0; y < v.height; ++y) {
      for (const auto px : v.row(y)) {
        only_green &= (px & 0x00FF00FFu) == 0;
        shades.insert((px >> 8) & 0xFF);
      }
    }
    CHECK(only_green);
    CHECK(shades.size() > 1);
  }
  {
    auto s = boot();
    run(*s, 200);
    const auto v = s->core().video();
    bool colour = false;
    for (int y = 0; y < v.height && !colour; ++y) {
      for (const auto px : v.row(y)) {
        colour |= (px & 0x00FF00FFu) != 0;
      }
    }
    CHECK(colour);
  }
}
