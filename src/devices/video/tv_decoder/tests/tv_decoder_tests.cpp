// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TV decoder: greys stay grey, chroma is band-limited while luma stays sharp, composite decodes a flat
// colour as luma/chroma does, and PAL's delay line averages a line's chroma with the last.

#include "devices/video/tv_decoder/rgb_television.h"
#include "devices/video/tv_decoder/tv_decoder.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

using namespace vitrine::devices;

namespace {

struct Frame {
  int w, h;
  std::vector<float> y, u, v;
  std::vector<std::uint32_t> out;
  Frame(int w_, int h_) : w(w_), h(h_), y(static_cast<std::size_t>(w_ * h_)), u(y.size()), v(y.size()), out(y.size()) {}
  void fill(float yy, float uu, float vv) {
    std::fill(y.begin(), y.end(), yy);
    std::fill(u.begin(), u.end(), uu);
    std::fill(v.begin(), v.end(), vv);
  }
  void decode(TvDecoder& d, double phase = 0.0) {
    d.decode(y.data(), u.data(), v.data(), w, h, w, phase, 0.5, false, out.data(), w);
  }
  [[nodiscard]] int channel(int x, int row, int c) const {
    return static_cast<int>((out[static_cast<std::size_t>(row * w + x)] >> (16 - 8 * c)) & 0xFF);
  }
};

TvDecoder::Params ntsc(TvDecoder::Input input) {
  TvDecoder::Params p;
  p.standard = TvDecoder::Standard::Ntsc;
  p.input = input;
  p.subcarrier_num = 7;
  p.subcarrier_den = 16;
  return p;
}

} // namespace

TEST_CASE("TvDecoder: a grey stays grey, and white is white", "[tv-decoder]") {
  for (const auto input : {TvDecoder::Input::LumaChroma, TvDecoder::Input::Composite}) {
    TvDecoder d(ntsc(input));
    Frame f(64, 4);
    f.fill(0.5f, 0.0f, 0.0f);
    f.decode(d);
    const int r = f.channel(32, 2, 0), g = f.channel(32, 2, 1), b = f.channel(32, 2, 2);
    CHECK(std::abs(r - g) <= 1);
    CHECK(std::abs(g - b) <= 1);
    f.fill(1.0f, 0.0f, 0.0f);
    f.decode(d);
    CHECK(f.channel(32, 2, 0) >= 254);
  }
}

TEST_CASE("TvDecoder: chroma smears across a colour edge; luma keeps its edge", "[tv-decoder]") {
  TvDecoder d(ntsc(TvDecoder::Input::LumaChroma));
  Frame f(64, 1);
  // left half: grey; right half: the same luma with a strong colour
  for (int x = 0; x < 64; ++x) {
    f.y[static_cast<std::size_t>(x)] = 0.5f;
    f.u[static_cast<std::size_t>(x)] = x >= 32 ? 0.0f : 0.0f;
    f.v[static_cast<std::size_t>(x)] = x >= 32 ? 0.3f : 0.0f;
  }
  f.decode(d);
  // a pixel before the edge already has some of the colour (red up), well before it none
  CHECK(f.channel(31, 0, 0) > f.channel(20, 0, 0) + 3);
  // a luma edge with no colour stays sharp
  Frame g(64, 1);
  for (int x = 0; x < 64; ++x) {
    g.y[static_cast<std::size_t>(x)] = x >= 32 ? 0.9f : 0.1f;
  }
  g.decode(d);
  CHECK(std::abs(g.channel(31, 0, 0) - g.channel(20, 0, 0)) <= 6);
}

TEST_CASE("TvDecoder: composite decodes a flat colour as luma and chroma do", "[tv-decoder]") {
  TvDecoder lc(ntsc(TvDecoder::Input::LumaChroma));
  TvDecoder comp(ntsc(TvDecoder::Input::Composite));
  Frame a(96, 2), b(96, 2);
  a.fill(0.45f, 0.12f, -0.15f);
  b.fill(0.45f, 0.12f, -0.15f);
  a.decode(lc);
  b.decode(comp, 0.3);
  for (int c = 0; c < 3; ++c) {
    INFO("channel " << c);
    CHECK(std::abs(a.channel(48, 1, c) - b.channel(48, 1, c)) <= 6);
  }
}

TEST_CASE("TvDecoder: PAL's delay line averages a line's chroma with the last", "[tv-decoder]") {
  TvDecoder::Params p;
  p.standard = TvDecoder::Standard::Pal;
  p.input = TvDecoder::Input::LumaChroma;
  p.subcarrier_num = 9;
  p.subcarrier_den = 16;
  p.chroma_hz = 0;  // (no horizontal smear, to see the vertical average alone)
  TvDecoder with(p);
  p.delay_line = false;
  TvDecoder without(p);
  // alternate lines with opposite hue errors: v +0.2 and -0.2 around u 0.2
  Frame f(32, 4), g(32, 4);
  for (int row = 0; row < 4; ++row) {
    for (int x = 0; x < 32; ++x) {
      const auto i = static_cast<std::size_t>(row * 32 + x);
      f.y[i] = g.y[i] = 0.5f;
      f.u[i] = g.u[i] = 0.2f;
      f.v[i] = g.v[i] = (row & 1) != 0 ? 0.2f : -0.2f;
    }
  }
  f.decode(with);
  g.decode(without);
  // with the delay line the two line types come out the same; without, they differ (Hanover bars)
  CHECK(std::abs(f.channel(16, 2, 0) - f.channel(16, 3, 0)) <= 1);
  CHECK(std::abs(g.channel(16, 2, 0) - g.channel(16, 3, 0)) > 20);
}

TEST_CASE("TvDecoder: the green switch puts the luma on the green phosphor alone", "[tv-decoder]") {
  auto p = ntsc(TvDecoder::Input::LumaChroma);
  p.green = true;
  TvDecoder d(p);
  Frame f(32, 2);
  f.fill(0.6f, 0.2f, -0.1f);
  f.decode(d);
  CHECK(f.channel(16, 1, 0) == 0);
  CHECK(f.channel(16, 1, 1) > 100);
  CHECK(f.channel(16, 1, 2) == 0);
}

TEST_CASE("TvDecoder: a line decodes the same whichever lines are done with it", "[tv-decoder]") {
  for (const auto input : {TvDecoder::Input::LumaChroma, TvDecoder::Input::Composite}) {
    TvDecoder d(ntsc(input));
    Frame many(97, 19);
    for (std::size_t i = 0; i < many.y.size(); ++i) {
      many.y[i] = static_cast<float>(i * 37 % 101) / 100.0f;
      many.u[i] = static_cast<float>(i * 53 % 61) / 100.0f - 0.3f;
      many.v[i] = static_cast<float>(i * 71 % 67) / 100.0f - 0.3f;
    }
    Frame few = many;
    few.h = 3; // fewer than are done at once
    many.decode(d);
    few.decode(d);
    CHECK(std::equal(few.out.begin(), few.out.begin() + 3 * 97, many.out.begin()));
  }
}

TEST_CASE("RgbTelevision: flat colours stay, and every other column blends", "[tv-decoder]") {
  using Signal = RgbTelevision::Signal;
  constexpr int kWidth = 240, kHeight = 16;
  const auto channel = [](std::uint32_t dot, int which) { return static_cast<int>(dot >> (16 - 8 * which) & 0xFF); };
  for (const Signal signal : {Signal{false, 2, 3}, Signal{false, 8, 15}, Signal{false, 2, 15}, Signal{true, 5, 6},
                              Signal{true, 2, 3}, Signal{true, 1, 6}}) {
    CAPTURE(signal.pal, signal.carrier, signal.dots);
    RgbTelevision television;
    std::vector<std::uint32_t> picture(static_cast<std::size_t>(kWidth * kHeight));
    for (const std::uint32_t colour : {0xFFFFFFFFu, 0xFF000000u, 0xFF808080u, 0xFFA06040u, 0xFF4060A0u}) {
      std::ranges::fill(picture, colour);
      const auto* shown = television.show(picture.data(), kWidth, kHeight, kWidth, signal);
      for (int which = 0; which < 3; ++which) {
        // (a PAL tube is darker in the middle of its range, and a television's NTSC colours aren't quite the same)
        CHECK(std::abs(channel(shown[8 * kWidth + 120], which) - channel(colour, which)) < 40);
      }
    }
    // a strong colour stays strong
    std::ranges::fill(picture, 0xFF2000A0u);
    const auto blue = television.show(picture.data(), kWidth, kHeight, kWidth, signal)[8 * kWidth + 120];
    CHECK(channel(blue, 2) > (signal.pal ? 120 : 140));
    CHECK(channel(blue, 1) < 40);
    // white and black in turns, a dot of the console's each
    const int dot = signal.dots / signal.carrier > 3 ? 4 : 1;
    for (std::size_t at = 0; at < picture.size(); ++at) {
      picture[at] = static_cast<int>(at) % kWidth / dot % 2 == 0 ? 0xFFFFFFFFu : 0xFF000000u;
    }
    const auto* shown = television.show(picture.data(), kWidth, kHeight, kWidth, signal);
    // (the pattern is near the colour carrier: what it makes is a colour that changes slowly along the line)
    int step = 0;
    for (int x = 100; x < 140; ++x) {
      step = std::max(step, std::abs(channel(shown[8 * kWidth + x], 1) - channel(shown[8 * kWidth + x + dot], 1)));
    }
    const bool near_carrier = !signal.pal && signal.dots == 15;
    CHECK(step < (near_carrier ? 40 : 245));
  }
}
