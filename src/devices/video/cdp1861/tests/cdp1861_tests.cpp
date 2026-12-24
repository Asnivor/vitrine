// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CDP1861 and CDP1864: where in the frame each of their signals comes, and the picture their DMA makes.

#include "devices/video/cdp1861/cdp1861.h"
#include "devices/video/cdp1861/cdp1862.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Cdp1802State;
using vitrine::devices::Cdp1861;
using vitrine::devices::Cdp1861Timing;
using vitrine::devices::kCdp1861Timing;
using vitrine::devices::kCdp1864Timing;

struct Counted {
  int cycles = 0;
  int dma = 0;
  int interrupt_first = -1, interrupt_last = -1;
  std::vector<int> efx_lines;
};

// From the start of one frame to the start of the next, with the CPU always in `state`.
Counted count_frame(Cdp1861& chip, Cdp1802State state) {
  while (!chip.machine_cycle(state)) {
  }
  Counted out;
  do {
    ++out.cycles;
    out.dma += chip.dma_request() ? 1 : 0;
    if (chip.interrupt_request()) {
      out.interrupt_first = out.interrupt_first < 0 ? chip.line() : out.interrupt_first;
      out.interrupt_last = chip.line();
    }
    if (chip.efx() && (out.efx_lines.empty() || out.efx_lines.back() != chip.line())) {
      out.efx_lines.push_back(chip.line());
    }
  } while (!chip.machine_cycle(state));
  return out;
}

std::uint32_t dot(const Cdp1861& chip, int x, int line) { return chip.pixels()[line * Cdp1861::kLineDots + x]; }

} // namespace

TEST_CASE("CDP1861 and CDP1864 signals", "[cdp1861]") {
  Cdp1861 pixie(kCdp1861Timing);
  pixie.display_on();
  const Counted ntsc = count_frame(pixie, Cdp1802State::Execute);
  CHECK(ntsc.cycles == 262 * 14);
  CHECK(ntsc.dma == 128 * 8);
  CHECK(ntsc.interrupt_first == 78);
  CHECK(ntsc.interrupt_last == 79);
  CHECK(ntsc.efx_lines == std::vector<int>{76, 77, 78, 79, 204, 205, 206, 207});

  Cdp1861 pal(kCdp1864Timing);
  pal.display_on();
  const Counted colour = count_frame(pal, Cdp1802State::Execute);
  CHECK(colour.cycles == 312 * 14);
  CHECK(colour.dma == 192 * 8);
  CHECK(colour.interrupt_first == 74);
  CHECK(colour.efx_lines == std::vector<int>{72, 73, 74, 75, 264, 265, 266, 267});
}

TEST_CASE("CDP1861 lines are a cycle short when the CPU is out of step", "[cdp1861]") {
  Cdp1861 pixie(kCdp1861Timing);
  CHECK(count_frame(pixie, Cdp1802State::Fetch).cycles == 262 * 13);
  CHECK(count_frame(pixie, Cdp1802State::Dma).cycles == 262 * 13);
  Cdp1861 pal(kCdp1864Timing);
  CHECK(count_frame(pal, Cdp1802State::Fetch).cycles == 312 * 13);
  CHECK(count_frame(pal, Cdp1802State::Dma).cycles == 312 * 14);
}

TEST_CASE("CDP1861 with its display off asks for nothing", "[cdp1861]") {
  Cdp1861 pixie(kCdp1861Timing);
  const Counted off = count_frame(pixie, Cdp1802State::Execute);
  CHECK(off.dma == 0);
  CHECK(off.interrupt_first == -1);
  CHECK(off.efx_lines.size() == 8); // EFX comes all the same
}

TEST_CASE("CDP1861 dots and background", "[cdp1861]") {
  constexpr std::uint8_t kBlue = Cdp1861::kDark | 1;
  constexpr std::uint8_t kRed = 4;
  Cdp1861 pixie(kCdp1861Timing);
  pixie.display_on();
  pixie.set_background(kBlue);
  while (!pixie.dma_request()) {
    pixie.machine_cycle(Cdp1802State::Execute);
  }
  // The CPU answers a request in the cycle after it.
  pixie.machine_cycle(Cdp1802State::Dma);
  REQUIRE(pixie.line() == 80);
  pixie.dma(0x81, kRed);
  constexpr int kFirst = 3 * 8 + 4;
  CHECK(dot(pixie, kFirst, 80) == kRed);
  CHECK(dot(pixie, kFirst + 1, 80) == kBlue);
  CHECK(dot(pixie, kFirst + 7, 80) == kRed);
  CHECK(dot(pixie, kFirst - 1, 80) == kBlue);
  // the next frame draws over it
  count_frame(pixie, Cdp1802State::Execute);
  CHECK(dot(pixie, kFirst, 80) == kBlue);
  pixie.display_off();
  count_frame(pixie, Cdp1802State::Execute);
  CHECK(dot(pixie, kFirst, 80) == Cdp1861::kBlack);
}

TEST_CASE("CDP1861 states round-trip", "[cdp1861]") {
  Cdp1861 first(kCdp1861Timing);
  first.display_on();
  for (int cycle = 0; cycle < 80 * 14 + 5; ++cycle) {
    first.machine_cycle(Cdp1802State::Execute);
  }
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);
  Cdp1861 second(kCdp1861Timing);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();
  CHECK(second.line() == first.line());
  CHECK(second.dma_request());
  CHECK(count_frame(second, Cdp1802State::Execute).cycles == count_frame(first, Cdp1802State::Execute).cycles);
}

TEST_CASE("CDP1862 colours", "[cdp1861]") {
  vitrine::devices::Cdp1862 colours;
  CHECK(colours.dot(true, false, false) == Cdp1861::kWhite); // until the colour memory is written
  colours.enable_colour();
  CHECK(Cdp1861::rgb(colours.dot(true, false, false)) == 0xFFFF0000u);
  CHECK(Cdp1861::rgb(colours.dot(false, false, false)) == 0xFF000000u);
  CHECK(Cdp1861::rgb(colours.dot(true, true, true)) == 0xFFFFFFFFu);
  std::vector<std::uint32_t> backgrounds;
  for (int step = 0; step < 5; ++step) {
    backgrounds.push_back(Cdp1861::rgb(colours.background()));
    colours.step_background();
  }
  CHECK(backgrounds == std::vector<std::uint32_t>{0xFF000080u, 0xFF000000u, 0xFF008000u, 0xFF800000u, 0xFF000080u});
}
