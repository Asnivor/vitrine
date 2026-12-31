// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcScreenTests (the monitor on its own): with no VSYNC the vertical oscillator rolls
// after its free-running period; a long frame still locks; with no HSYNC the line free-runs; a VSYNC too
// early is ignored; brightness and the green screen's contrast act as the knobs do.

#include "devices/video/crt_monitor/crt_monitor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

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

// ---- Commodore's monitors, fed a PAL C64's signal: 504 pixels a line at 7.88 MHz, 312 lines, the line sync
// pixels 10-48, the field sync's broad pulses three lines from line 304 ----

namespace {

constexpr int kC64Line = 504, kC64Field = 312;

// (the picture: pixels 90-494, Kawari's; lines 16-299, from 24 lines after the field sync)
CrtMonitor::Profile::Signal c64_pal() { return {7'881'984, kC64Line, kC64Field, 38, true, 80, 404, 24, 284}; }

// `fields` fields of a grey picture with a red column at pixel `marker`; `field_sync` false leaves the field
// sync out
void c64_fields(CrtMonitor& crt, int fields, int marker, bool field_sync = true) {
  for (int f = 0; f < fields; ++f) {
    for (int line = 0; line < kC64Field; ++line) {
      const bool vs = field_sync && line >= 304 && line < 307;
      for (int x = 0; x < kC64Line; ++x) {
        const bool hs = vs ? (x >= 10 && x < 227) || (x >= 262 && x < 479) : x >= 10 && x < 48;
        const std::uint32_t colour = x == marker ? 0xFF0000u : 0x404040u;
        crt.video_clock(colour, hs, vs, true);
      }
    }
  }
  crt.end_frame();
}

// the column of the red marker on the picture's middle row; -1 when none
int marker_column(const CrtMonitor& crt) {
  const int row = crt.height() / 2;
  for (int x = 0; x < crt.width(); ++x) {
    if ((crt.picture()[static_cast<std::size_t>(row * crt.width() + x)] & 0xFFFFFFu) == 0xFF0000u) {
      return x;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("CRT monitor: the 1084S's divider locks to a C64's 312 lines and narrows its window", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::c1084s(c64_pal()));
  crt.set_blend_frames(false);
  // switched on mid-field, it resets itself every 361.5 lines until the sync falls in its window (the
  // sixth field), then needs 12 approved
  c64_fields(crt, 11, 250);
  CHECK_FALSE(crt.v_narrow_window());
  c64_fields(crt, 8, 250);
  CHECK(crt.v_narrow_window());  // 624 half lines: inside 622-628
  // a steady picture: the marker in the same place field after field, on the picture's middle row
  const int first = marker_column(crt);
  CHECK(first > 0);
  c64_fields(crt, 1, 250);
  CHECK(marker_column(crt) == first);
}

TEST_CASE("CRT monitor: with no field sync, the 1084S's divider searches again and rolls", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::c1084s(c64_pal()));
  c64_fields(crt, 20, 250);
  REQUIRE(crt.v_narrow_window());
  // each field the narrow window misses its sync counts down from 12; then the wide window, 361 lines a field
  c64_fields(crt, 16, 250, false);
  CHECK_FALSE(crt.v_narrow_window());
}

TEST_CASE("CRT monitor: the 1702's H-Hold moves the picture, then loses lock", "[crt_monitor]") {
  const auto column_at = [](int hold) {
    CrtMonitor crt(CrtMonitor::Profile::c1702(c64_pal()));
    crt.set_blend_frames(false);
    crt.set_h_hold(hold);
    c64_fields(crt, 4, 250);
    return std::pair{crt.h_locked(), marker_column(crt)};
  };
  const auto [locked0, centre] = column_at(0);
  CHECK(locked0);
  // locked, the static phase error: 600 Hz over 2.5 kHz/us is 0.24 us, about 2 pixels
  const auto [locked12, right] = column_at(12);
  CHECK(locked12);
  CHECK(right - centre >= 1);
  CHECK(right - centre <= 3);
  // beyond 800 Hz it runs free: the column slants, so the middle row's marker is elsewhere
  const auto [locked20, torn] = column_at(20);
  CHECK_FALSE(locked20);
  CHECK(torn != centre);
}

TEST_CASE("CRT monitor: the 1702 centres the signal's picture", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::c1702(c64_pal()));
  crt.set_blend_frames(false);
  // the middle of the picture: pixel (90 + 494) / 2
  c64_fields(crt, 4, 292);
  CHECK(std::abs(marker_column(crt) - crt.width() / 2) <= 1);
}

TEST_CASE("CRT monitor: the 1084S draws each line on its own rows, though its divider resets mid-line",
          "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::c1084s(c64_pal()));
  crt.set_blend_frames(false);
  // lines alternately red and blue: every row of the picture one colour from side to side
  for (int f = 0; f < 20; ++f) {
    for (int line = 0; line < kC64Field; ++line) {
      const bool vs = line >= 304 && line < 307;
      const std::uint32_t colour = (line & 1) != 0 ? 0xFF0000u : 0x0000FFu;
      for (int x = 0; x < kC64Line; ++x) {
        const bool hs = vs ? (x >= 10 && x < 227) || (x >= 262 && x < 479) : x >= 10 && x < 48;
        crt.video_clock(colour, hs, vs, true);
      }
    }
  }
  crt.end_frame();
  for (int row = 20; row < crt.height() - 20; row += 37) {
    INFO("row " << row);
    const auto* p = crt.picture().data() + static_cast<std::size_t>(row * crt.width());
    CHECK((p[10] & 0xFFFFFFu) == (p[crt.width() - 10] & 0xFFFFFFu));
  }
}

TEST_CASE("CRT monitor: reset clears the escape and starts a fresh frame", "[crt_monitor]") {
  CrtMonitor crt(CrtMonitor::Profile::ctm644(false));
  const int limit = (kFieldLines + kHoldLines + 64) * kLinePixels;
  for (int clocks = 0; clocks < limit && !crt.rolled; ++clocks) {
    crt.video_clock(0, false, false, false);
  }
  REQUIRE(crt.rolled);

  crt.reset();
  CHECK_FALSE(crt.rolled);
  for (int line = 0; line < kFieldLines; ++line) {
    for (int px = 0; px < kLinePixels; ++px) {
      crt.video_clock(0, false, false, false);
    }
  }
  CHECK_FALSE(crt.rolled);
}

TEST_CASE("CRT monitor: a state restores the beam and picture halfway through a frame", "[crt_monitor]") {
  CrtMonitor first(CrtMonitor::Profile::ctm644(false));
  first.set_blend_frames(false);
  lines(first, 100, 0x00FF0000);

  std::vector<std::byte> saved;
  {
    auto writer = vitrine::emu::StateArchive::writer(saved);
    first.sync_state(writer);
  }

  CrtMonitor second(CrtMonitor::Profile::ctm644(false));
  second.set_blend_frames(false);
  {
    auto reader = vitrine::emu::StateArchive::reader(saved);
    second.sync_state(reader);
  }

  lines(first, 212, 0x000000FF);
  lines(second, 212, 0x000000FF);
  first.end_frame();
  second.end_frame();
  // Every visible RGB value and the beam state must match after both halves are replayed.
  CHECK(first.picture() == second.picture());
  CHECK(at(first, 240, 400) == 0x0000FFu);
  CHECK(at(second, 240, 400) == 0x0000FFu);
}

TEST_CASE("CRT monitor: the 1702 holds only its centre frequency, not 1000 Hz away", "[crt_monitor]") {
  const auto state = [](int hold) {
    CrtMonitor crt(CrtMonitor::Profile::c1702(c64_pal()));
    crt.set_h_hold(hold);
    c64_fields(crt, 4, 250);
    return crt.h_locked();
  };
  CHECK(state(0));
  CHECK(state(16));
  CHECK_FALSE(state(20));
}

TEST_CASE("CRT monitor: a run of pixels draws what the pixels one by one do", "[crt_monitor]") {
  const auto profile = GENERATE(0, 1, 2, 3);
  const auto tube = profile == 0 ? CrtMonitor::Profile::ctm644(false)
                  : profile == 1 ? CrtMonitor::Profile::ctm644(true)
                                 : CrtMonitor::Profile::cub();
  CrtMonitor one(tube), run(tube);
  if (profile == 3) {
    one.set_tube(CrtMonitor::Tube::Green);
    run.set_tube(CrtMonitor::Tube::Green);
  }
  std::uint32_t seed = 1;
  const auto next = [&seed] { return seed = seed * 1664525u + 1013904223u; };
  std::vector<std::uint32_t> colours(1100);
  std::size_t different = 0;
  for (int line = 0; line < 900; ++line) {
    // lines too short and too long, some without a sync, so that the beam goes past both sides
    const int length = 900 + static_cast<int>((next() >> 16) % 200);
    const int sync = (next() >> 16) % 8 == 0 ? 0 : 64;
    const bool vsync = line % 300 < 8, render = line % 300 != 100;
    for (auto& colour : colours) {
      colour = next();
    }
    for (int x = 0; x < length; ++x) {
      one.video_clock(colours[static_cast<std::size_t>(x)], x < sync, vsync, render);
    }
    int x = 0;
    while (x < length) {
      const int end = x < sync ? sync : length;
      const int count = std::min(end - x, 1 + static_cast<int>((next() >> 16) % 700));
      run.video_dots(colours.data() + x, count, x < sync, vsync, render);
      x += count;
    }
    if (line % 50 == 49) {
      for (std::size_t i = 0; i < static_cast<std::size_t>(one.width() * one.height()); ++i) {
        different += one.picture()[i] != run.picture()[i];
      }
    }
  }
  CHECK(different == 0);
  std::vector<std::byte> states[2];
  for (int i = 0; i < 2; ++i) {
    auto writer = vitrine::emu::StateArchive::writer(states[i]);
    (i == 0 ? one : run).sync_state(writer);
  }
  CHECK(std::ranges::equal(states[0], states[1]));
}
