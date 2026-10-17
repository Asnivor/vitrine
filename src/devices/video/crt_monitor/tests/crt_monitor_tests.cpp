// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcScreenTests (the monitor on its own): with no VSYNC the vertical oscillator rolls
// after its free-running period; a long frame still locks; with no HSYNC the line free-runs; a VSYNC too
// early is ignored; brightness and the green screen's contrast act as the knobs do.

#include "devices/video/crt_monitor/crt_monitor.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

namespace {

constexpr int kLinePixels = 1024;
constexpr int kFieldLines = 312, kHoldLines = 16;
constexpr int kUncroppedLeft = 121, kUncroppedTop = 39;

void lines(CrtMonitor& crt, int count, std::uint32_t colour, int vsync_lines = 0) {
  for (int line = 0; line < count; ++line) {
    for (int px = 0; px < kLinePixels; ++px) {
      crt.video_clock(colour, false, line < vsync_lines, true);
    }
  }
}

std::uint32_t at(CrtMonitor& crt, int line, int x) {
  return crt.picture()[static_cast<std::size_t>((line * 2 - kUncroppedTop) * crt.width() + x)] & 0xFFFFFFu;
}

} // namespace

TEST_CASE("CRT monitor: with no VSYNC it rolls after its free-running period", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
  int clocks = 0;
  const int limit = (kFieldLines + kHoldLines + 64) * kLinePixels;
  while (!crt.rolled && clocks < limit) {
    crt.video_clock(0x00FF00FF, false, false, false);
    ++clocks;
  }
  REQUIRE(crt.rolled);
  CHECK(clocks == (kFieldLines + kHoldLines) * kLinePixels);
}

TEST_CASE("CRT monitor: a longer than standard frame does not roll", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
  lines(crt, 320, 0x00FF00FF);
  CHECK_FALSE(crt.rolled);
}

TEST_CASE("CRT monitor: with no HSYNC the line free-runs at the line rate", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
  lines(crt, 4, 0, 4);
  for (int line = 0; line < 200; ++line) {
    for (int px = 0; px < kLinePixels; ++px) {
      crt.video_clock(px == 500 ? 0x00FF0000 : 0, false, false, true);
    }
  }
  crt.end_frame();
  const auto column = [&](int line) {
    const int row = line * 2 - kUncroppedTop;
    for (int x = 0; x < crt.width(); ++x) {
      if ((crt.picture()[static_cast<std::size_t>(row * crt.width() + x)] & 0xFF0000) != 0) {
        return x;
      }
    }
    return -1;
  };
  const int first = column(20);
  CHECK(first > 370);
  CHECK(first < 390);
  for (int line = 50; line < 200; line += 30) {
    INFO("line " << line);
    CHECK(column(line) == first);
  }
}

TEST_CASE("CRT monitor: a VSYNC too early is ignored", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
  crt.set_blend_frames(false);
  for (int pair = 0; pair < 6; ++pair) {
    lines(crt, 156, 0x00FF0000, 4);
    lines(crt, 156, 0x000000FF, 4);
  }
  crt.end_frame();
  CHECK(at(crt, 80, 400) == 0xFF0000u);   // the first frame of each pair, above
  CHECK(at(crt, 240, 400) == 0x0000FFu);  // the second, below it
  CHECK_FALSE(crt.rolled);                // two 156-line frames make a 312-line field, which locks
}

TEST_CASE("CRT monitor: brightness and the green screen's contrast are the knobs", "[crt_monitor]") {
  const auto centre = [](CrtMonitor::Tube tube, int brightness, int contrast, std::uint32_t colour) {
    CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
    crt.set_tube(tube);
    crt.set_brightness(brightness);
    crt.set_contrast(contrast);
    crt.set_blend_frames(false);
    lines(crt, 4, 0, 4);
    lines(crt, 200, colour);
    crt.end_frame();
    return at(crt, 150, 400);
  };
  CHECK(centre(CrtMonitor::Tube::Colour, 0, 100, 0) == 0x000000u);
  CHECK(centre(CrtMonitor::Tube::Colour, 50, 100, 0) == 0x404040u);
  CHECK(centre(CrtMonitor::Tube::Colour, 0, 50, 0x808080) == 0x808080u);
  CHECK(centre(CrtMonitor::Tube::Green, 0, 50, 0xC0C0C0) == 0x006000u);
}
