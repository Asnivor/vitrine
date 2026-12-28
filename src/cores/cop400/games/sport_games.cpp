// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cop400.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{h2hbaskbc, h2hhockeyc, h2hsoccerc, lafootb, mbaskb2,
// msoccer2}.lay (where the lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors,
// GPL-3.0-or-later. Tables for Vitrine's own machine, with the buttons laid out anew.

// The sports.

#include "cores/cop400/games.h"
#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::cop400 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// ---- Coleco's Head to Head games have one program, and two straps tell it which game it is ----

struct Straps {
  bool in2 = false; // IN2 is high while G1 is asked for
  bool in3 = false;
};
constexpr Straps kBasketball{false, false};
constexpr Straps kHockey{false, true};
constexpr Straps kSoccer{true, true};

Outputs wire_head_to_head(const Pins& pins) {
  // D2 and D3 each let half of the grids through
  const std::uint32_t rows = pins.g | (static_cast<std::uint32_t>(pins.d) << 4);
  const std::uint32_t grids = ((pins.d & 8) == 0 ? rows : 0) | ((pins.d & 4) == 0 ? rows << 8 : 0);
  return {grids, pins.l & 0x7Fu, low_lines(pins.g, 0, 4), loud(pins.so)};
}
Inputs read_head_to_head(const Pins& pins, const Lines& lines, const Straps& straps) {
  Inputs in;
  const std::uint32_t strap = (pins.g & 2) == 0 && !straps.in2 ? 4 : 0;
  in.in = static_cast<std::uint8_t>((~(down(lines, pins.g, 0, 4) | strap) & 7) | (straps.in3 ? 8 : 0));
  return in;
}

// ---- Head to Head Basketball (slower) ----

constexpr Print kHeadToHeadBasketballPrints[] = {
    {P::Box, 25, 4, 100, 22.1, {191, 178, 51}},
    {P::Box, 33, 14, 18, 12.1, {217, 217, 217}},
    {P::Box, 34, 15, 16, 12.1, {0, 0, 0}},
    {P::Box, 25, 26, 100, 1, {217, 217, 217}},
    {P::Disc, 60, 40, 30, 30, {217, 217, 217}},
    {P::Disc, 61, 41, 28, 28, {0, 0, 0}},
    {P::Box, 60, 5, 30, 50, {217, 217, 217}},
    {P::Box, 61, 5, 28, 50.1, {0, 0, 0}},
    {P::Box, 57.5, 4.9, 35, 1.1, {217, 217, 217}},
    {P::Box, 60.5, 51, 29, 1, {217, 217, 217}},
    {P::Box, 59.99, 10.5, 30.02, 0.9, {0, 0, 0}},
    {P::Box, 59.99, 17, 30.02, 0.9, {0, 0, 0}},
    {P::Box, 59.99, 23.5, 30.02, 0.9, {0, 0, 0}},
    {P::Box, 59.5, 30, 31, 0.9, {0, 0, 0}},
    {P::Box, 59.5, 36.5, 31, 0.9, {0, 0, 0}},
    {P::Box, 59.5, 43, 31, 0.9, {0, 0, 0}},
    {P::Box, 59.5, 49.5, 31, 0.9, {0, 0, 0}},
    {P::Disc, 70, 8, 10, 10, {217, 217, 217}},
    {P::Box, 72, 5.5, 1, 6, {217, 217, 217}},
    {P::Box, 77, 5.5, 1, 6, {217, 217, 217}},
    {P::Disc, 71, 9, 8, 8, {0, 0, 0}},
    {P::Disc, 72, 54, 6, 6, {217, 217, 217}},
    {P::Disc, 35, 47, 6, 6, {217, 217, 217}},
    {P::Disc, 109, 47, 6, 6, {217, 217, 217}},
    {P::Disc, 55, 74, 6, 6, {217, 217, 217}},
    {P::Text, 52, 80.5, 12, 3, {217, 217, 217}, "HOME"},
    {P::Disc, 89, 74, 6, 6, {217, 217, 217}},
    {P::Text, 86, 80.5, 12, 3, {217, 217, 217}, "AWAY"},
};
constexpr Lamp kHeadToHeadBasketballLamps[] = {
    {1, 0, L::Digit, 36, 16, 6, 9},
    {0, 0, L::Digit, 42, 16, 6, 9},
    {13, 0, L::Disc, 73, 11, 4, 4},
    {3, 0, L::Disc, 62, 21, 4, 4},
    {3, 1, L::Disc, 67, 25, 4, 4},
    {3, 2, L::Disc, 73, 26, 4, 4},
    {3, 3, L::Disc, 79, 25, 4, 4},
    {3, 4, L::Disc, 84, 21, 4, 4},
    {8, 0, L::Disc, 73, 55, 4, 4},
    {5, 0, L::Disc, 36, 48, 4, 4},
    {9, 0, L::Disc, 110, 48, 4, 4},
    {4, 0, L::Disc, 56, 75, 4, 4},
    {10, 0, L::Disc, 90, 75, 4, 4},
    {2, 0, L::Disc, 44.75, 39.25, 1.7, 1.7},
    {2, 0, L::Disc, 44.8, 39.3, 1.7, 1.7},
    {2, 0, L::Disc, 44.85, 39.35, 1.7, 1.7},
    {2, 0, L::Disc, 44.9, 39.39, 1.7, 1.7},
    {2, 0, L::Disc, 44.95, 39.44, 1.7, 1.7},
    {2, 0, L::Disc, 45, 39.49, 1.7, 1.7},
    {2, 0, L::Disc, 45.05, 39.54, 1.7, 1.7},
    {2, 0, L::Disc, 45.1, 39.59, 1.7, 1.7},
    {2, 0, L::Disc, 45.15, 39.63, 1.7, 1.7},
    {2, 0, L::Disc, 45.2, 39.68, 1.7, 1.7},
    {2, 0, L::Disc, 45.25, 39.73, 1.7, 1.7},
    {2, 0, L::Disc, 45.3, 39.78, 1.7, 1.7},
    {2, 0, L::Disc, 45.35, 39.83, 1.7, 1.7},
    {2, 0, L::Disc, 45.4, 39.87, 1.7, 1.7},
    {2, 0, L::Disc, 45.45, 39.92, 1.7, 1.7},
    {2, 0, L::Disc, 45.5, 39.97, 1.7, 1.7},
    {2, 0, L::Disc, 45.55, 40.02, 1.7, 1.7},
    {2, 0, L::Disc, 45.6, 40.07, 1.7, 1.7},
    {2, 0, L::Disc, 45.65, 40.11, 1.7, 1.7},
    {2, 0, L::Disc, 45.7, 40.16, 1.7, 1.7},
    {2, 0, L::Disc, 45.75, 40.21, 1.7, 1.7},
    {2, 0, L::Disc, 45.8, 40.26, 1.7, 1.7},
    {2, 0, L::Disc, 45.85, 40.31, 1.7, 1.7},
    {2, 0, L::Disc, 45.9, 40.35, 1.7, 1.7},
    {2, 0, L::Disc, 45.95, 40.4, 1.7, 1.7},
    {2, 0, L::Disc, 46, 40.45, 1.7, 1.7},
    {2, 0, L::Disc, 46.05, 40.5, 1.7, 1.7},
    {2, 0, L::Disc, 46.1, 40.55, 1.7, 1.7},
    {2, 0, L::Disc, 46.15, 40.59, 1.7, 1.7},
    {2, 0, L::Disc, 46.2, 40.64, 1.7, 1.7},
    {2, 0, L::Disc, 46.25, 40.69, 1.7, 1.7},
    {2, 0, L::Disc, 46.3, 40.74, 1.7, 1.7},
    {2, 0, L::Disc, 46.35, 40.79, 1.7, 1.7},
    {2, 0, L::Disc, 46.4, 40.83, 1.7, 1.7},
    {2, 0, L::Disc, 46.45, 40.88, 1.7, 1.7},
    {2, 0, L::Disc, 46.5, 40.93, 1.7, 1.7},
    {2, 0, L::Disc, 46.55, 40.98, 1.7, 1.7},
    {2, 0, L::Disc, 46.6, 41.03, 1.7, 1.7},
    {2, 0, L::Disc, 46.65, 41.07, 1.7, 1.7},
    {2, 0, L::Disc, 46.7, 41.12, 1.7, 1.7},
    {2, 0, L::Disc, 46.75, 41.17, 1.7, 1.7},
    {2, 4, L::Disc, 103.35, 39.25, 1.7, 1.7},
    {2, 4, L::Disc, 103.3, 39.3, 1.7, 1.7},
    {2, 4, L::Disc, 103.25, 39.35, 1.7, 1.7},
    {2, 4, L::Disc, 103.2, 39.39, 1.7, 1.7},
    {2, 4, L::Disc, 103.15, 39.44, 1.7, 1.7},
    {2, 4, L::Disc, 103.1, 39.49, 1.7, 1.7},
    {2, 4, L::Disc, 103.05, 39.54, 1.7, 1.7},
    {2, 4, L::Disc, 103, 39.59, 1.7, 1.7},
    {2, 4, L::Disc, 102.95, 39.63, 1.7, 1.7},
    {2, 4, L::Disc, 102.9, 39.68, 1.7, 1.7},
    {2, 4, L::Disc, 102.85, 39.73, 1.7, 1.7},
    {2, 4, L::Disc, 102.8, 39.78, 1.7, 1.7},
    {2, 4, L::Disc, 102.75, 39.83, 1.7, 1.7},
    {2, 4, L::Disc, 102.7, 39.87, 1.7, 1.7},
    {2, 4, L::Disc, 102.65, 39.92, 1.7, 1.7},
    {2, 4, L::Disc, 102.6, 39.97, 1.7, 1.7},
    {2, 4, L::Disc, 102.55, 40.02, 1.7, 1.7},
    {2, 4, L::Disc, 102.5, 40.07, 1.7, 1.7},
    {2, 4, L::Disc, 102.45, 40.11, 1.7, 1.7},
    {2, 4, L::Disc, 102.4, 40.16, 1.7, 1.7},
    {2, 4, L::Disc, 102.35, 40.21, 1.7, 1.7},
    {2, 4, L::Disc, 102.3, 40.26, 1.7, 1.7},
    {2, 4, L::Disc, 102.25, 40.31, 1.7, 1.7},
    {2, 4, L::Disc, 102.2, 40.35, 1.7, 1.7},
    {2, 4, L::Disc, 102.15, 40.4, 1.7, 1.7},
    {2, 4, L::Disc, 102.1, 40.45, 1.7, 1.7},
    {2, 4, L::Disc, 102.05, 40.5, 1.7, 1.7},
    {2, 4, L::Disc, 102, 40.55, 1.7, 1.7},
    {2, 4, L::Disc, 101.95, 40.59, 1.7, 1.7},
    {2, 4, L::Disc, 101.9, 40.64, 1.7, 1.7},
    {2, 4, L::Disc, 101.85, 40.69, 1.7, 1.7},
    {2, 4, L::Disc, 101.8, 40.74, 1.7, 1.7},
    {2, 4, L::Disc, 101.75, 40.79, 1.7, 1.7},
    {2, 4, L::Disc, 101.7, 40.83, 1.7, 1.7},
    {2, 4, L::Disc, 101.65, 40.88, 1.7, 1.7},
    {2, 4, L::Disc, 101.6, 40.93, 1.7, 1.7},
    {2, 4, L::Disc, 101.55, 40.98, 1.7, 1.7},
    {2, 4, L::Disc, 101.5, 41.03, 1.7, 1.7},
    {2, 4, L::Disc, 101.45, 41.07, 1.7, 1.7},
    {2, 4, L::Disc, 101.4, 41.12, 1.7, 1.7},
    {2, 4, L::Disc, 101.35, 41.17, 1.7, 1.7},
    {2, 2, L::Disc, 72.65, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.7, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.75, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.8, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.85, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.9, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 72.95, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.05, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.1, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.15, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.2, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.25, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.3, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.35, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.4, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.45, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.5, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.55, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.6, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.65, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.7, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.75, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.8, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.85, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.9, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 73.95, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.05, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.1, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.15, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.2, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.25, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.3, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.35, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.4, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.45, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.5, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.55, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.6, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.65, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.7, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.75, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.8, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.85, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.9, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 74.95, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.05, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.1, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.15, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.2, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.25, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.3, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.35, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.4, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.45, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.5, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.55, 46.15, 1.7, 1.7},
    {2, 2, L::Disc, 75.6, 46.15, 1.7, 1.7},
    {2, 1, L::Disc, 55.45, 51.35, 1.7, 1.7},
    {2, 1, L::Disc, 55.44, 51.4, 1.7, 1.7},
    {2, 1, L::Disc, 55.43, 51.45, 1.7, 1.7},
    {2, 1, L::Disc, 55.42, 51.5, 1.7, 1.7},
    {2, 1, L::Disc, 55.41, 51.55, 1.7, 1.7},
    {2, 1, L::Disc, 55.39, 51.6, 1.7, 1.7},
    {2, 1, L::Disc, 55.38, 51.65, 1.7, 1.7},
    {2, 1, L::Disc, 55.37, 51.7, 1.7, 1.7},
    {2, 1, L::Disc, 55.36, 51.75, 1.7, 1.7},
    {2, 1, L::Disc, 55.35, 51.8, 1.7, 1.7},
    {2, 1, L::Disc, 55.34, 51.85, 1.7, 1.7},
    {2, 1, L::Disc, 55.33, 51.9, 1.7, 1.7},
    {2, 1, L::Disc, 55.32, 51.95, 1.7, 1.7},
    {2, 1, L::Disc, 55.31, 52, 1.7, 1.7},
    {2, 1, L::Disc, 55.3, 52.05, 1.7, 1.7},
    {2, 1, L::Disc, 55.28, 52.1, 1.7, 1.7},
    {2, 1, L::Disc, 55.27, 52.15, 1.7, 1.7},
    {2, 1, L::Disc, 55.26, 52.2, 1.7, 1.7},
    {2, 1, L::Disc, 55.25, 52.25, 1.7, 1.7},
    {2, 1, L::Disc, 55.24, 52.3, 1.7, 1.7},
    {2, 1, L::Disc, 55.23, 52.35, 1.7, 1.7},
    {2, 1, L::Disc, 55.22, 52.4, 1.7, 1.7},
    {2, 1, L::Disc, 55.21, 52.45, 1.7, 1.7},
    {2, 1, L::Disc, 55.2, 52.5, 1.7, 1.7},
    {2, 1, L::Disc, 55.19, 52.55, 1.7, 1.7},
    {2, 1, L::Disc, 55.17, 52.6, 1.7, 1.7},
    {2, 1, L::Disc, 55.16, 52.65, 1.7, 1.7},
    {2, 1, L::Disc, 55.15, 52.7, 1.7, 1.7},
    {2, 1, L::Disc, 55.14, 52.75, 1.7, 1.7},
    {2, 1, L::Disc, 55.13, 52.8, 1.7, 1.7},
    {2, 1, L::Disc, 55.12, 52.85, 1.7, 1.7},
    {2, 1, L::Disc, 55.11, 52.9, 1.7, 1.7},
    {2, 1, L::Disc, 55.1, 52.95, 1.7, 1.7},
    {2, 1, L::Disc, 55.09, 53, 1.7, 1.7},
    {2, 1, L::Disc, 55.08, 53.05, 1.7, 1.7},
    {2, 1, L::Disc, 55.06, 53.1, 1.7, 1.7},
    {2, 1, L::Disc, 55.05, 53.15, 1.7, 1.7},
    {2, 1, L::Disc, 55.04, 53.2, 1.7, 1.7},
    {2, 1, L::Disc, 55.03, 53.25, 1.7, 1.7},
    {2, 1, L::Disc, 55.02, 53.3, 1.7, 1.7},
    {2, 1, L::Disc, 55.01, 53.35, 1.7, 1.7},
    {2, 1, L::Disc, 55, 53.4, 1.7, 1.7},
    {2, 1, L::Disc, 54.99, 53.45, 1.7, 1.7},
    {2, 1, L::Disc, 54.98, 53.5, 1.7, 1.7},
    {2, 1, L::Disc, 54.97, 53.55, 1.7, 1.7},
    {2, 1, L::Disc, 54.95, 53.6, 1.7, 1.7},
    {2, 1, L::Disc, 54.94, 53.65, 1.7, 1.7},
    {2, 1, L::Disc, 54.93, 53.7, 1.7, 1.7},
    {2, 1, L::Disc, 54.92, 53.75, 1.7, 1.7},
    {2, 1, L::Disc, 54.91, 53.8, 1.7, 1.7},
    {2, 1, L::Disc, 54.9, 53.85, 1.7, 1.7},
    {2, 1, L::Disc, 54.89, 53.9, 1.7, 1.7},
    {2, 1, L::Disc, 54.88, 53.95, 1.7, 1.7},
    {2, 1, L::Disc, 54.87, 54, 1.7, 1.7},
    {2, 1, L::Disc, 54.86, 54.05, 1.7, 1.7},
    {2, 1, L::Disc, 54.85, 54.1, 1.7, 1.7},
    {2, 3, L::Disc, 92.95, 51.35, 1.7, 1.7},
    {2, 3, L::Disc, 92.96, 51.4, 1.7, 1.7},
    {2, 3, L::Disc, 92.97, 51.45, 1.7, 1.7},
    {2, 3, L::Disc, 92.98, 51.5, 1.7, 1.7},
    {2, 3, L::Disc, 92.99, 51.55, 1.7, 1.7},
    {2, 3, L::Disc, 93.01, 51.6, 1.7, 1.7},
    {2, 3, L::Disc, 93.02, 51.65, 1.7, 1.7},
    {2, 3, L::Disc, 93.03, 51.7, 1.7, 1.7},
    {2, 3, L::Disc, 93.04, 51.75, 1.7, 1.7},
    {2, 3, L::Disc, 93.05, 51.8, 1.7, 1.7},
    {2, 3, L::Disc, 93.06, 51.85, 1.7, 1.7},
    {2, 3, L::Disc, 93.07, 51.9, 1.7, 1.7},
    {2, 3, L::Disc, 93.08, 51.95, 1.7, 1.7},
    {2, 3, L::Disc, 93.09, 52, 1.7, 1.7},
    {2, 3, L::Disc, 93.1, 52.05, 1.7, 1.7},
    {2, 3, L::Disc, 93.12, 52.1, 1.7, 1.7},
    {2, 3, L::Disc, 93.13, 52.15, 1.7, 1.7},
    {2, 3, L::Disc, 93.14, 52.2, 1.7, 1.7},
    {2, 3, L::Disc, 93.15, 52.25, 1.7, 1.7},
    {2, 3, L::Disc, 93.16, 52.3, 1.7, 1.7},
    {2, 3, L::Disc, 93.17, 52.35, 1.7, 1.7},
    {2, 3, L::Disc, 93.18, 52.4, 1.7, 1.7},
    {2, 3, L::Disc, 93.19, 52.45, 1.7, 1.7},
    {2, 3, L::Disc, 93.2, 52.5, 1.7, 1.7},
    {2, 3, L::Disc, 93.21, 52.55, 1.7, 1.7},
    {2, 3, L::Disc, 93.23, 52.6, 1.7, 1.7},
    {2, 3, L::Disc, 93.24, 52.65, 1.7, 1.7},
    {2, 3, L::Disc, 93.25, 52.7, 1.7, 1.7},
    {2, 3, L::Disc, 93.26, 52.75, 1.7, 1.7},
    {2, 3, L::Disc, 93.27, 52.8, 1.7, 1.7},
    {2, 3, L::Disc, 93.28, 52.85, 1.7, 1.7},
    {2, 3, L::Disc, 93.29, 52.9, 1.7, 1.7},
    {2, 3, L::Disc, 93.3, 52.95, 1.7, 1.7},
    {2, 3, L::Disc, 93.31, 53, 1.7, 1.7},
    {2, 3, L::Disc, 93.32, 53.05, 1.7, 1.7},
    {2, 3, L::Disc, 93.34, 53.1, 1.7, 1.7},
    {2, 3, L::Disc, 93.35, 53.15, 1.7, 1.7},
    {2, 3, L::Disc, 93.36, 53.2, 1.7, 1.7},
    {2, 3, L::Disc, 93.37, 53.25, 1.7, 1.7},
    {2, 3, L::Disc, 93.38, 53.3, 1.7, 1.7},
    {2, 3, L::Disc, 93.39, 53.35, 1.7, 1.7},
    {2, 3, L::Disc, 93.4, 53.4, 1.7, 1.7},
    {2, 3, L::Disc, 93.41, 53.45, 1.7, 1.7},
    {2, 3, L::Disc, 93.42, 53.5, 1.7, 1.7},
    {2, 3, L::Disc, 93.43, 53.55, 1.7, 1.7},
    {2, 3, L::Disc, 93.45, 53.6, 1.7, 1.7},
    {2, 3, L::Disc, 93.46, 53.65, 1.7, 1.7},
    {2, 3, L::Disc, 93.47, 53.7, 1.7, 1.7},
    {2, 3, L::Disc, 93.48, 53.75, 1.7, 1.7},
    {2, 3, L::Disc, 93.49, 53.8, 1.7, 1.7},
    {2, 3, L::Disc, 93.5, 53.85, 1.7, 1.7},
    {2, 3, L::Disc, 93.51, 53.9, 1.7, 1.7},
    {2, 3, L::Disc, 93.52, 53.95, 1.7, 1.7},
    {2, 3, L::Disc, 93.53, 54, 1.7, 1.7},
    {2, 3, L::Disc, 93.54, 54.05, 1.7, 1.7},
    {2, 3, L::Disc, 93.56, 54.1, 1.7, 1.7},
    {11, 1, L::Disc, 56.75, 28.75, 1.7, 1.7},
    {11, 2, L::Disc, 52.35, 33.35, 1.7, 1.7},
    {11, 3, L::Disc, 47.95, 37.95, 1.7, 1.7},
    {11, 4, L::Disc, 43.55, 42.55, 1.7, 1.7},
    {12, 1, L::Disc, 74.15, 33.65, 1.7, 1.7},
    {12, 2, L::Disc, 74.15, 38.65, 1.7, 1.7},
    {12, 3, L::Disc, 74.15, 43.65, 1.7, 1.7},
    {12, 4, L::Disc, 74.15, 48.65, 1.7, 1.7},
    {13, 1, L::Disc, 91.55, 28.75, 1.7, 1.7},
    {13, 2, L::Disc, 95.95, 33.35, 1.7, 1.7},
    {13, 3, L::Disc, 100.35, 37.95, 1.7, 1.7},
    {13, 4, L::Disc, 104.75, 42.55, 1.7, 1.7},
    {5, 1, L::Disc, 45.25, 50.55, 1.7, 1.7},
    {5, 2, L::Disc, 51.85, 51.95, 1.7, 1.7},
    {5, 3, L::Disc, 58.45, 53.35, 1.7, 1.7},
    {5, 4, L::Disc, 65.05, 54.75, 1.7, 1.7},
    {8, 4, L::Disc, 103.05, 50.55, 1.7, 1.7},
    {8, 3, L::Disc, 96.45, 51.95, 1.7, 1.7},
    {8, 2, L::Disc, 89.85, 53.35, 1.7, 1.7},
    {8, 1, L::Disc, 83.25, 54.75, 1.7, 1.7},
    {4, 4, L::Disc, 42.35, 55.75, 1.7, 1.7},
    {4, 3, L::Disc, 45.55, 60.35, 1.7, 1.7},
    {4, 2, L::Disc, 48.75, 64.95, 1.7, 1.7},
    {4, 1, L::Disc, 51.95, 69.55, 1.7, 1.7},
    {10, 4, L::Disc, 65.15, 76.15, 1.7, 1.7},
    {10, 3, L::Disc, 71.15, 76.15, 1.7, 1.7},
    {10, 2, L::Disc, 77.15, 76.15, 1.7, 1.7},
    {10, 1, L::Disc, 83.15, 76.15, 1.7, 1.7},
    {9, 1, L::Disc, 106.95, 55.75, 1.7, 1.7},
    {9, 2, L::Disc, 103.75, 60.35, 1.7, 1.7},
    {9, 3, L::Disc, 100.55, 64.95, 1.7, 1.7},
    {9, 4, L::Disc, 97.35, 69.55, 1.7, 1.7},
};
constexpr Scale kHeadToHeadBasketballScale{7.6, -167.6, -18};

Inputs read_head_to_head_basketball(const Pins& pins, const Lines& lines) {
  return read_head_to_head(pins, lines, kBasketball);
}

CopGame make_head_to_head_basketball() {
  CopGame made;
  Game& game = made.game;
  game.id = "h2hbaskbc";
  game.name = "Head to Head Basketball (slower)";
  game.maker = "Coleco";
  game.clock_hz = 1'000'000;
  game.cycles = 16;
  game.grids = 16;
  game.share = 16;
  game.width = 800;
  game.height = 780;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{196, 132, 40},
                        {"HEAD TO HEAD BASKETBALL", {400, 656}, 20},
                        kHeadToHeadBasketballScale,
                        kHeadToHeadBasketballPrints});
  };
  add_lamps(game.lights, kHeadToHeadBasketballLamps, kHeadToHeadBasketballScale);
  game.buttons = {
      key("P1 Pass Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 460, 690, 96, 64, "<"),
      key("P1 Pass Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 566, 690, 96, 64, ">"),
      key("P1 Shoot", "Space, Pad1 A", 1, 1, 676, 690, 96, 64, "Shoot", {198, 44, 38}, kWhite),
      key("Start/Display", "Return, Pad1 Start", 1, 2, 350, 690, 96, 64, "*"),
      key("P2 Defense Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 28, 690, 96, 64, "<"),
      key("P2 Defense Right", "D, Pad2 Right, Pad2 LStickRight", 2, 1, 134, 690, 96, 64, ">"),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 4}}, 250, 704, 60, 16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 4}}, 250, 740, 60, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420l-nmy", "acdb869b65d49b3b9855a557ed671cbbb0f61e2c"};
  made.wire = wire_head_to_head;
  made.read = read_head_to_head_basketball;
  return made;
}

// ---- Head to Head Hockey (slower) ----

constexpr Print kHeadToHeadHockeyPrints[] = {
    {P::Box, 25, 4, 100, 22.1, {64, 166, 204}},      {P::Box, 33, 14, 18, 12.1, {217, 217, 217}},
    {P::Box, 34, 15, 16, 12.1, {0, 0, 0}},           {P::Box, 25, 26, 100, 2, {217, 217, 217}},
    {P::Box, 60, 7, 30, 30, {217, 217, 217}},        {P::Box, 61, 8, 28, 30.1, {0, 0, 0}},
    {P::Box, 60.5, 18, 29, 1, {217, 217, 217}},      {P::Box, 24, 27, 102, 30, {0, 0, 0}},
    {P::Disc, 72, 10, 6, 6, {217, 217, 217}},        {P::Text, 62.5, 10, 4, 6, {217, 217, 217}, "S"},
    {P::Text, 67, 10, 4, 6, {217, 217, 217}, "C"},   {P::Text, 79, 10, 4, 6, {217, 217, 217}, "R"},
    {P::Text, 83.5, 10, 4, 6, {217, 217, 217}, "E"}, {P::Disc, 72, 54, 6, 6, {217, 217, 217}},
    {P::Disc, 35, 47, 6, 6, {217, 217, 217}},        {P::Disc, 109, 47, 6, 6, {217, 217, 217}},
    {P::Disc, 55, 74, 6, 6, {217, 217, 217}},        {P::Text, 52, 80.5, 12, 3, {217, 217, 217}, "HOME"},
    {P::Disc, 89, 74, 6, 6, {217, 217, 217}},        {P::Text, 86, 80.5, 12, 3, {217, 217, 217}, "AWAY"},
};
constexpr Scale kHeadToHeadHockeyScale{7.6, -167.6, -18};

Inputs read_head_to_head_hockey(const Pins& pins, const Lines& lines) {
  return read_head_to_head(pins, lines, kHockey);
}

CopGame make_head_to_head_hockey() {
  CopGame made;
  Game& game = made.game;
  game.id = "h2hhockeyc";
  game.name = "Head to Head Hockey (slower)";
  game.maker = "Coleco";
  game.clock_hz = 1'000'000;
  game.cycles = 16;
  game.grids = 16;
  game.share = 16;
  game.width = 800;
  game.height = 830;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(
        surface,
        {{44, 120, 150}, {"HEAD TO HEAD HOCKEY", {400, 656}, 20}, kHeadToHeadHockeyScale, kHeadToHeadHockeyPrints});
  };
  add_lamps(game.lights, kHeadToHeadBasketballLamps, kHeadToHeadHockeyScale);
  game.buttons = {
      key("P1 Pass Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 460, 690, 96, 64, "<"),
      key("P1 Pass Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 566, 690, 96, 64, ">"),
      key("P1 Shoot", "Space, Pad1 A", 1, 1, 676, 690, 96, 64, "Shoot", {198, 44, 38}, kWhite),
      key("Start/Display", "Return, Pad1 Start", 1, 2, 350, 690, 96, 64, "*"),
      key("P2 Defense Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 28, 690, 96, 64, "<"),
      key("P2 Defense Right", "D, Pad2 Right, Pad2 LStickRight", 2, 1, 134, 690, 96, 64, ">"),
      key("P2 Goalie Left", "Q, Pad2 LB", 3, 2, 28, 764, 96, 50, "< Goalie", {226, 190, 52}),
      key("P2 Goalie Right", "E, Pad2 RB", 3, 1, 134, 764, 96, 50, "Goalie >", {226, 190, 52}),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 4}}, 250, 704, 60, 16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 4}}, 250, 740, 60, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420l-nmy", "acdb869b65d49b3b9855a557ed671cbbb0f61e2c"};
  made.wire = wire_head_to_head;
  made.read = read_head_to_head_hockey;
  return made;
}

// ---- Head to Head Soccer ----

constexpr Print kHeadToHeadSoccerPrints[] = {
    {P::Disc, 62, 15.6, 26, 26, {217, 217, 217}},
    {P::Disc, 63, 16.6, 24, 24, {0, 0, 0}},
    {P::Box, 54.5, 15, 41, 21.2, {217, 217, 217}},
    {P::Box, 55.5, 16, 39, 19.2, {0, 0, 0}},
    {P::Box, 25, 4, 100, 22.1, {8, 140, 89}},
    {P::Box, 33, 14, 18, 12.1, {217, 217, 217}},
    {P::Box, 34, 15, 16, 12.1, {0, 0, 0}},
    {P::Box, 25, 26, 100, 1, {217, 217, 217}},
    {P::Box, 60, 7, 30, 25, {217, 217, 217}},
    {P::Box, 61, 8, 28, 23, {0, 0, 0}},
    {P::Box, 60.5, 18, 29, 1, {217, 217, 217}},
    {P::Disc, 72, 10, 6, 6, {217, 217, 217}},
    {P::Text, 62.5, 10, 4, 6, {217, 217, 217}, "S"},
    {P::Text, 67, 10, 4, 6, {217, 217, 217}, "C"},
    {P::Text, 79, 10, 4, 6, {217, 217, 217}, "R"},
    {P::Text, 83.5, 10, 4, 6, {217, 217, 217}, "E"},
    {P::Disc, 72, 54, 6, 6, {217, 217, 217}},
    {P::Disc, 35, 47, 6, 6, {217, 217, 217}},
    {P::Disc, 109, 47, 6, 6, {217, 217, 217}},
    {P::Disc, 55, 74, 6, 6, {217, 217, 217}},
    {P::Text, 52, 80.5, 12, 3, {217, 217, 217}, "HOME"},
    {P::Disc, 89, 74, 6, 6, {217, 217, 217}},
    {P::Text, 86, 80.5, 12, 3, {217, 217, 217}, "AWAY"},
};
constexpr Scale kHeadToHeadSoccerScale{7.6, -167.6, -18};

Inputs read_head_to_head_soccer(const Pins& pins, const Lines& lines) {
  return read_head_to_head(pins, lines, kSoccer);
}

CopGame make_head_to_head_soccer() {
  CopGame made;
  Game& game = made.game;
  game.id = "h2hsoccerc";
  game.name = "Head to Head Soccer";
  game.maker = "Coleco";
  game.clock_hz = 1'000'000;
  game.cycles = 16;
  game.grids = 16;
  game.share = 16;
  game.width = 800;
  game.height = 830;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(
        surface,
        {{38, 150, 92}, {"HEAD TO HEAD SOCCER", {400, 656}, 20}, kHeadToHeadSoccerScale, kHeadToHeadSoccerPrints});
  };
  add_lamps(game.lights, kHeadToHeadBasketballLamps, kHeadToHeadSoccerScale);
  game.buttons = {
      key("P1 Pass Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 460, 690, 96, 64, "<"),
      key("P1 Pass Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 566, 690, 96, 64, ">"),
      key("P1 Shoot", "Space, Pad1 A", 1, 1, 676, 690, 96, 64, "Shoot", {198, 44, 38}, kWhite),
      key("Start/Display", "Return, Pad1 Start", 1, 2, 350, 690, 96, 64, "*"),
      key("P2 Defense Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 28, 690, 96, 64, "<"),
      key("P2 Defense Right", "D, Pad2 Right, Pad2 LStickRight", 2, 1, 134, 690, 96, 64, ">"),
      key("P2 Goalie Left", "Q, Pad2 LB", 3, 2, 28, 764, 96, 50, "< Goalie", {226, 190, 52}),
      key("P2 Goalie Right", "E, Pad2 RB", 3, 1, 134, 764, 96, 50, "Goalie >", {226, 190, 52}),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 4}}, 250, 704, 60, 16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 4}}, 250, 740, 60, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420l-nmy", "acdb869b65d49b3b9855a557ed671cbbb0f61e2c"};
  made.wire = wire_head_to_head;
  made.read = read_head_to_head_soccer;
  return made;
}

// ---- Basketball 2 ----

constexpr Print kBasketball2Prints[] = {
    {P::Box, 33, 8, 74, 37, {38, 153, 204}},     {P::Disc, 33, 8, 74, 74, {38, 153, 204}},
    {P::Box, 34, 8, 72, 37, {0, 0, 0}},          {P::Disc, 34, 9, 72, 72, {0, 0, 0}},
    {P::Box, 50, 19, 40, 46.5, {178, 64, 13}},   {P::Box, 51, 19, 38, 47, {0, 0, 0}},
    {P::Disc, 58, 54, 24, 24, {204, 204, 204}},  {P::Disc, 59, 55, 22, 22, {0, 0, 0}},
    {P::Box, 52, 64.6, 36, 1.8, {0, 0, 0}},      {P::Box, 50, 65, 40, 1, {178, 64, 13}},
    {P::Box, 69.5, 52, 1, 5, {0, 0, 0}},         {P::Box, 12, 10, 8, 95, {204, 204, 204}},
    {P::Box, 120, 10, 8, 95, {204, 204, 204}},   {P::Box, 12, 10, 116, 10, {204, 204, 204}},
    {P::Box, 12, 96, 116, 9, {204, 204, 204}},   {P::Box, 20, 97, 20, 4, {0, 0, 0}},
    {P::Box, 100, 97, 20, 4, {0, 0, 0}},         {P::Box, 41, 97, 58, 8, {153, 89, 26}},
    {P::Box, 12, 102, 116, 3, {153, 89, 26}},    {P::Box, 12, 2, 7, 103, {153, 89, 26}},
    {P::Box, 121, 2, 7, 103, {153, 89, 26}},     {P::Box, 12, 2, 116, 17, {153, 89, 26}},
    {P::Box, 12, 2, 116, 10, {0, 0, 0}},         {P::Box, 12, 104, 116, 1, {0, 0, 0}},
    {P::Box, 59, 2, 22, 17.5, {204, 204, 204}},  {P::Box, 60, 2, 20, 17, {0, 0, 0}},
    {P::Disc, 64.5, 16, 11, 7, {204, 204, 204}}, {P::Disc, 65.5, 17, 9, 5, {0, 0, 0}},
    {P::Box, 12, 2, 116, 1.5, {0, 0, 0}},
};
constexpr Lamp kBasketball2Lamps[] = {
    {6, 0, L::Digit, 63.25, 6, 6, 8},         {7, 0, L::Digit, 70.75, 6, 6, 8},
    {5, 3, L::Box, 68.75, 19.03, 2.5, 0.94},  {4, 0, L::Box, 26.75, 29.91, 2.5, 0.94},
    {4, 1, L::Box, 40.75, 29.91, 2.5, 0.94},  {4, 2, L::Box, 54.75, 29.91, 2.5, 0.94},
    {4, 3, L::Box, 68.75, 29.91, 2.5, 0.94},  {4, 4, L::Box, 82.75, 29.91, 2.5, 0.94},
    {4, 5, L::Box, 96.75, 29.91, 2.5, 0.94},  {4, 6, L::Box, 110.75, 29.91, 2.5, 0.94},
    {3, 0, L::Box, 26.75, 43.72, 2.5, 0.94},  {3, 1, L::Box, 40.75, 43.72, 2.5, 0.94},
    {3, 2, L::Box, 54.75, 43.72, 2.5, 0.94},  {3, 3, L::Box, 68.75, 43.72, 2.5, 0.94},
    {3, 4, L::Box, 82.75, 43.72, 2.5, 0.94},  {3, 5, L::Box, 96.75, 43.72, 2.5, 0.94},
    {3, 6, L::Box, 110.75, 43.72, 2.5, 0.94}, {2, 0, L::Box, 26.75, 57.53, 2.5, 0.94},
    {2, 1, L::Box, 40.75, 57.53, 2.5, 0.94},  {2, 2, L::Box, 54.75, 57.53, 2.5, 0.94},
    {2, 3, L::Box, 68.75, 57.53, 2.5, 0.94},  {2, 4, L::Box, 82.75, 57.53, 2.5, 0.94},
    {2, 5, L::Box, 96.75, 57.53, 2.5, 0.94},  {2, 6, L::Box, 110.75, 57.53, 2.5, 0.94},
    {1, 0, L::Box, 26.75, 71.35, 2.5, 0.94},  {1, 1, L::Box, 40.75, 71.35, 2.5, 0.94},
    {1, 2, L::Box, 54.75, 71.35, 2.5, 0.94},  {1, 3, L::Box, 68.75, 71.35, 2.5, 0.94},
    {1, 4, L::Box, 82.75, 71.35, 2.5, 0.94},  {1, 5, L::Box, 96.75, 71.35, 2.5, 0.94},
    {1, 6, L::Box, 110.75, 71.35, 2.5, 0.94}, {0, 0, L::Box, 26.75, 85.16, 2.5, 0.94},
    {0, 1, L::Box, 40.75, 85.16, 2.5, 0.94},  {0, 2, L::Box, 54.75, 85.16, 2.5, 0.94},
    {0, 3, L::Box, 68.75, 85.16, 2.5, 0.94},  {0, 4, L::Box, 82.75, 85.16, 2.5, 0.94},
    {0, 5, L::Box, 96.75, 85.16, 2.5, 0.94},  {0, 6, L::Box, 110.75, 85.16, 2.5, 0.94},
};
constexpr Scale kBasketball2Scale{6.6, -62, 6.8};

Outputs wire_basketball_2(const Pins& pins) {
  // Both chips can drive L; the second one has the lights and the buttons.
  return {~((static_cast<std::uint32_t>(pins.d) << 4) | pins.g) & 0xFF, pins.l & 0x7Fu, low_lines(pins.g, 0, 3),
          loud((pins.first_g & 2) != 0)};
}
Inputs read_basketball_2(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.g, 0, 3) & 0x0F);
  return in;
}

CopGame make_basketball_2() {
  CopGame made;
  Game& game = made.game;
  game.id = "mbaskb2";
  game.name = "Basketball 2";
  game.maker = "Mattel Electronics";
  game.clock_hz = 500'000;
  game.cycles = 8;
  game.grids = 8;
  game.share = 20;
  game.width = 800;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{62, 54, 48}, {"BASKETBALL 2", {500, 716}, 22}, kBasketball2Scale, kBasketball2Prints});
  };
  add_lamps(game.lights, kBasketball2Lamps, kBasketball2Scale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 90, 700, 62, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 1, 90, 792, 62, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 24, 746, 62, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 8, 156, 746, 62, 44, ">"),
      key("Pass", "B, Pad1 X", 1, 1, 250, 748, 84, 50, "Pass", {226, 190, 52}),
      key("Shoot", "Space, Pad1 A", 1, 2, 344, 748, 84, 50, "Shoot", {198, 44, 38}, kWhite),
      key("Defense Man", "M, Pad1 LB, Pad2 X", 2, 1, 500, 748, 84, 50, "Man", {52, 98, 186}, kWhite),
      key("Defense Zone", "Z, Pad1 RB, Pad2 A", 2, 2, 594, 748, 84, 50, "Zone", {52, 98, 186}, kWhite),
      key("Defense Press", "P, Pad1 Y, Pad2 B", 2, 4, 688, 748, 84, 50, "Press", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 8}}, 600, 824, 90, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420l_nmp", "e96435bd1d0b2bea5140efdfe21f4684f2525075"};
  made.second = {"cop420l_nmq", "3f711d8b7c7c5dd13c68bf1ef980d2f784b748f4"};
  made.floating_l = 0x80;
  made.wire = wire_basketball_2;
  made.read = read_basketball_2;
  return made;
}

// ---- Soccer 2 ----

constexpr Print kSoccer2Prints[] = {
    {P::Disc, 34, 48, 19, 19, {26, 28, 26}},
    {P::Disc, 35, 49, 17, 17, {0, 0, 0}},
    {P::Disc, 60.5, 48, 19, 19, {26, 28, 26}},
    {P::Disc, 61.5, 49, 17, 17, {0, 0, 0}},
    {P::Disc, 87, 48, 19, 19, {26, 28, 26}},
    {P::Disc, 88, 49, 17, 17, {0, 0, 0}},
    {P::Box, 19, 31, 27, 53, {26, 28, 26}},
    {P::Box, 19, 32, 26, 51, {0, 0, 0}},
    {P::Box, 94, 31, 27, 53, {26, 28, 26}},
    {P::Box, 95, 32, 26, 51, {0, 0, 0}},
    {P::Box, 19, 45.5, 12, 24, {26, 28, 26}},
    {P::Box, 19, 46.5, 11, 22, {0, 0, 0}},
    {P::Box, 109, 45.5, 12, 24, {26, 28, 26}},
    {P::Box, 110, 46.5, 11, 22, {0, 0, 0}},
    {P::Disc, 14.5, 14.5, 10, 10, {204, 204, 204}},
    {P::Disc, 15.5, 15.5, 8, 8, {0, 0, 0}},
    {P::Disc, 115.5, 14.5, 10, 10, {204, 204, 204}},
    {P::Disc, 116.5, 15.5, 8, 8, {0, 0, 0}},
    {P::Disc, 14.5, 90.5, 10, 10, {204, 204, 204}},
    {P::Disc, 15.5, 91.5, 8, 8, {0, 0, 0}},
    {P::Disc, 115.5, 90.5, 10, 10, {204, 204, 204}},
    {P::Disc, 116.5, 91.5, 8, 8, {0, 0, 0}},
    {P::Box, 18, 18, 104, 2, {204, 204, 204}},
    {P::Box, 18, 18, 2, 79, {204, 204, 204}},
    {P::Box, 120, 18, 2, 79, {204, 204, 204}},
    {P::Box, 18, 95, 104, 2, {204, 204, 204}},
    {P::Box, 12, 2, 116, 17, {51, 140, 26}},
    {P::Box, 12, 2, 7, 103, {51, 140, 26}},
    {P::Box, 12, 96, 116, 9, {51, 140, 26}},
    {P::Box, 121, 2, 7, 103, {51, 140, 26}},
    {P::Box, 25, 98.5, 20, 4, {0, 0, 0}},
    {P::Box, 95, 98.5, 20, 4, {0, 0, 0}},
    {P::Box, 13, 48.5, 6.5, 18, {204, 204, 204}},
    {P::Box, 14, 49.5, 5, 16, {51, 140, 26}},
    {P::Box, 120.5, 48.5, 6.5, 18, {204, 204, 204}},
    {P::Box, 121, 49.5, 5, 16, {51, 140, 26}},
    {P::Box, 12, 2, 116, 8, {0, 0, 0}},
    {P::Box, 54, 2, 32, 17.5, {204, 204, 204}},
    {P::Box, 55, 13, 30, 6, {0, 0, 0}},
    {P::Box, 55, 2, 30, 10, {0, 0, 0}},
};
constexpr Lamp kSoccer2Lamps[] = {
    {6, 0, L::Digit, 63.25, 2, 6, 8},         {7, 0, L::Digit, 70.75, 2, 6, 8},
    {5, 3, L::Box, 68.75, 15.53, 2.5, 0.94},  {4, 0, L::Box, 24.75, 24.91, 2.5, 0.94},
    {4, 1, L::Box, 39.42, 24.91, 2.5, 0.94},  {4, 2, L::Box, 54.08, 24.91, 2.5, 0.94},
    {4, 3, L::Box, 68.75, 24.91, 2.5, 0.94},  {4, 4, L::Box, 83.42, 24.91, 2.5, 0.94},
    {4, 5, L::Box, 98.08, 24.91, 2.5, 0.94},  {4, 6, L::Box, 112.75, 24.91, 2.5, 0.94},
    {3, 0, L::Box, 24.75, 40.97, 2.5, 0.94},  {3, 1, L::Box, 39.42, 40.97, 2.5, 0.94},
    {3, 2, L::Box, 54.08, 40.97, 2.5, 0.94},  {3, 3, L::Box, 68.75, 40.97, 2.5, 0.94},
    {3, 4, L::Box, 83.42, 40.97, 2.5, 0.94},  {3, 5, L::Box, 98.08, 40.97, 2.5, 0.94},
    {3, 6, L::Box, 112.75, 40.97, 2.5, 0.94}, {2, 0, L::Box, 24.75, 57.03, 2.5, 0.94},
    {2, 1, L::Box, 39.42, 57.03, 2.5, 0.94},  {2, 2, L::Box, 54.08, 57.03, 2.5, 0.94},
    {2, 3, L::Box, 68.75, 57.03, 2.5, 0.94},  {2, 4, L::Box, 83.42, 57.03, 2.5, 0.94},
    {2, 5, L::Box, 98.08, 57.03, 2.5, 0.94},  {2, 6, L::Box, 112.75, 57.03, 2.5, 0.94},
    {1, 0, L::Box, 24.75, 73.1, 2.5, 0.94},   {1, 1, L::Box, 39.42, 73.1, 2.5, 0.94},
    {1, 2, L::Box, 54.08, 73.1, 2.5, 0.94},   {1, 3, L::Box, 68.75, 73.1, 2.5, 0.94},
    {1, 4, L::Box, 83.42, 73.1, 2.5, 0.94},   {1, 5, L::Box, 98.08, 73.1, 2.5, 0.94},
    {1, 6, L::Box, 112.75, 73.1, 2.5, 0.94},  {0, 0, L::Box, 24.75, 89.16, 2.5, 0.94},
    {0, 1, L::Box, 39.42, 89.16, 2.5, 0.94},  {0, 2, L::Box, 54.08, 89.16, 2.5, 0.94},
    {0, 3, L::Box, 68.75, 89.16, 2.5, 0.94},  {0, 4, L::Box, 83.42, 89.16, 2.5, 0.94},
    {0, 5, L::Box, 98.08, 89.16, 2.5, 0.94},  {0, 6, L::Box, 112.75, 89.16, 2.5, 0.94},
};
constexpr Scale kSoccer2Scale{6.6, -62, 6.8};

Outputs wire_soccer_2(const Pins& pins) {
  // Both chips can drive L; the second one has the lights and the buttons.
  return {~((static_cast<std::uint32_t>(pins.d) << 4) | pins.g) & 0xFF, pins.l & 0x7Fu, low_lines(pins.g, 0, 3),
          loud((pins.first_g & 2) != 0)};
}
Inputs read_soccer_2(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, pins.g, 0, 3) & 0x0F);
  return in;
}

CopGame make_soccer_2() {
  CopGame made;
  Game& game = made.game;
  game.id = "msoccer2";
  game.name = "Soccer 2";
  game.maker = "Mattel Electronics";
  game.clock_hz = 500'000;
  game.cycles = 8;
  game.grids = 8;
  game.share = 20;
  game.width = 800;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{48, 62, 48}, {"SOCCER 2", {500, 716}, 22}, kSoccer2Scale, kSoccer2Prints});
  };
  add_lamps(game.lights, kSoccer2Lamps, kSoccer2Scale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 90, 700, 62, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 1, 90, 792, 62, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 24, 746, 62, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 8, 156, 746, 62, 44, ">"),
      key("Pass", "B, Pad1 X", 1, 1, 250, 748, 84, 50, "Pass", {226, 190, 52}),
      key("Shoot", "Space, Pad1 A", 1, 2, 344, 748, 84, 50, "Shoot", {198, 44, 38}, kWhite),
      key("Low/High Kick", "K, Pad1 B, Pad2 A", 2, 1, 500, 748, 84, 50, "Lo/Hi", {52, 98, 186}, kWhite),
      key("Score", "C, Pad1 Back", 2, 2, 594, 748, 84, 50, "Score", {52, 98, 186}, kWhite),
      key("Teammate", "T, Pad1 Y, Pad2 B", 2, 4, 688, 748, 84, 50, "Mate", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 8}}, 600, 824, 90, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420l_nnm", "525486e8a18ec6132e53f9be582b2667172230a9"};
  made.second = {"cop420l_nnk", "5d269816248319a2bca1708d5022af455d52682d"};
  made.floating_l = 0x80;
  made.wire = wire_soccer_2;
  made.read = read_soccer_2;
  return made;
}

// ---- Look Alive! Football ----

constexpr Print kLookAliveFootballPrints[] = {
    {P::Box, 25, 34, 150, 98, {12, 12, 14}},
    {P::Box, 80, 51, 2, 0.3, {204, 204, 204}},
    {P::Box, 78.43, 54.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 76.86, 57.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 75.29, 61.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 73.72, 64.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 72.15, 68, 2, 0.3, {204, 204, 204}},
    {P::Box, 70.58, 71.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 69.01, 74.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 67.44, 78.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 65.87, 81.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 64.3, 85, 2, 0.3, {204, 204, 204}},
    {P::Box, 62.73, 88.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 61.16, 91.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 59.59, 95.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 58.02, 98.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 56.45, 102, 2, 0.3, {204, 204, 204}},
    {P::Box, 54.88, 105.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 53.31, 108.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 51.74, 112.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 50.17, 115.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 48.6, 119, 2, 0.3, {204, 204, 204}},
    {P::Box, 47.03, 122.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 45.46, 125.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 43.89, 129.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 118, 51, 2, 0.3, {204, 204, 204}},
    {P::Box, 119.57, 54.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 121.14, 57.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 122.71, 61.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 124.28, 64.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 125.85, 68, 2, 0.3, {204, 204, 204}},
    {P::Box, 127.42, 71.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 128.99, 74.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 130.56, 78.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 132.13, 81.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 133.7, 85, 2, 0.3, {204, 204, 204}},
    {P::Box, 135.27, 88.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 136.84, 91.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 138.41, 95.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 139.98, 98.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 141.55, 102, 2, 0.3, {204, 204, 204}},
    {P::Box, 143.12, 105.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 144.69, 108.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 146.26, 112.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 147.83, 115.6, 2, 0.3, {204, 204, 204}},
    {P::Box, 149.4, 119, 2, 0.3, {204, 204, 204}},
    {P::Box, 150.97, 122.4, 2, 0.3, {204, 204, 204}},
    {P::Box, 152.54, 125.8, 2, 0.3, {204, 204, 204}},
    {P::Box, 154.11, 129.2, 2, 0.3, {204, 204, 204}},
    {P::Box, 74, 48, 52.5, 0.5, {204, 204, 204}},
    {P::Box, 72.8, 49.8, 55.1, 0.25, {204, 204, 204}},
    {P::Box, 63.6, 58.8, 73.5, 0.3, {204, 204, 204}},
    {P::Box, 55.8, 66.7, 89.2, 0.45, {204, 204, 204}},
    {P::Box, 42.8, 79.5, 114.9, 0.6, {204, 204, 204}},
    {P::Box, 25, 102, 150, 0.9, {204, 204, 204}},
    {P::Box, 99.5, 40, 1, 9.2, {204, 204, 204}},
    {P::Box, 92.5, 34, 15, 11, {204, 204, 204}},
    {P::Box, 93.5, 34, 13, 10, {0, 0, 0}},
    {P::Text, 102, 60, 5, 10, {166, 140, 38}, "R"},
    {P::Disc, 95, 107, 9, 9, {166, 140, 38}},
    {P::Box, 88.5, 114.5, 22, 17.5, {166, 140, 38}},
    {P::Box, 89.5, 115.5, 20, 16.5, {0, 0, 0}},
    {P::Text, 36, 133.2, 128, 5.6, {40, 40, 44}, "LOOK ALIVE! FOOTBALL"},
};
constexpr Lamp kLookAliveFootballLamps[] = {
    {0, 5, L::Player, 70.4, 49.8, 7.2, 9.4},      {0, 6, L::Player, 83.4, 49.8, 7.2, 9.4},
    {1, 7, L::Player, 96.4, 49.8, 7.2, 9.4},      {1, 6, L::Player, 109.4, 49.8, 7.2, 9.4},
    {1, 5, L::Player, 123.4, 49.8, 7.2, 9.4},     {1, 4, L::Player, 59.4, 66.8, 7.7, 10.4},
    {1, 3, L::Player, 77.4, 66.8, 7.7, 10.4},     {1, 2, L::Player, 96.4, 66.8, 7.7, 10.4},
    {1, 1, L::Player, 114.4, 66.8, 7.7, 10.4},    {1, 0, L::Player, 132.4, 66.8, 7.7, 10.4},
    {0, 4, L::Player, 49.4, 83.8, 8.2, 11.4},     {0, 3, L::Player, 72.4, 83.8, 8.2, 11.4},
    {0, 2, L::Player, 95.4, 83.8, 8.2, 11.4},     {0, 1, L::Player, 119.4, 83.8, 8.2, 11.4},
    {0, 0, L::Player, 142.4, 83.8, 8.2, 11.4},    {2, 0, L::Digit, 91.5, 117.5, 8, 12},
    {3, 0, L::DigitAndPoint, 99.5, 117.5, 8, 12},
};
constexpr Scale kLookAliveFootballScale{5, -100, -150};

Outputs wire_look_alive_football(const Pins& pins) {
  return {~pins.d & 0x0Fu, pins.l, low_lines(pins.d >> 2, 0, 2) | 4, loud(pins.sk)};
}
Inputs read_look_alive_football(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.g = static_cast<std::uint8_t>((~down(lines, pins.d >> 2, 0, 2) & 7) | (~lines[2] & 8));
  return in;
}

CopGame make_look_alive_football() {
  CopGame made;
  Game& game = made.game;
  game.id = "lafootb";
  game.name = "Look Alive! Football";
  game.maker = "Mattel Electronics";
  game.clock_hz = 900'000;
  game.cycles = 16;
  game.grids = 4;
  game.share = 6;
  game.width = 800;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{196, 190, 178}, {}, kLookAliveFootballScale, kLookAliveFootballPrints});
  };
  add_lamps(game.lights, kLookAliveFootballLamps, kLookAliveFootballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 2, 96, 560, 72, 48, "^"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 1, 20, 612, 72, 48, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 2, 172, 612, 72, 48, ">"),
      key("Kick", "K, Pad1 A", 0, 4, 560, 600, 96, 56, "Kick", {226, 190, 52}),
      key("Pass", "B, Pad1 X", 1, 4, 672, 600, 96, 56, "Pass", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 8}}, 350, 624, 100, 16, {14, 14, 16}),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421l_hcj", "7a39f5a5f10b8a2bd72da3ff3f3fcfaad35ead5f"};
  made.wire = wire_look_alive_football;
  made.read = read_look_alive_football;
  return made;
}

} // namespace

std::vector<const CopGame*> sport_games() {
  static const CopGame kHeadToHeadBasketball = make_head_to_head_basketball();
  static const CopGame kHeadToHeadHockey = make_head_to_head_hockey();
  static const CopGame kHeadToHeadSoccer = make_head_to_head_soccer();
  static const CopGame kBasketball2 = make_basketball_2();
  static const CopGame kSoccer2 = make_soccer_2();
  static const CopGame kLookAliveFootball = make_look_alive_football();
  return {&kHeadToHeadBasketball, &kHeadToHeadHockey, &kHeadToHeadSoccer,
          &kBasketball2,          &kSoccer2,          &kLookAliveFootball};
}

} // namespace vitrine::cores::cop400
