// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{h2hbaskb, h2hhockey, h2hbaseb, tc4}.lay (where the lights and
// the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for
// Vitrine's own machine, with the buttons laid out anew.

// Coleco's Head to Head games and Total Control 4.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;
using P = Print::Shape;
using L = Lamp::Shape;
using Power = Button::Power;

// The line of the buttons that are wired to the supply: the program sees them whatever it asks for.
constexpr int kAlwaysRead = 19;

// ---- Head to Head Basketball ----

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
    {7, 0, L::Digit, 36, 16, 6, 9},
    {6, 0, L::Digit, 42, 16, 6, 9},
    {5, 0, L::Disc, 73, 11, 4, 4},
    {9, 0, L::Disc, 62, 21, 4, 4},
    {9, 1, L::Disc, 67, 25, 4, 4},
    {9, 2, L::Disc, 73, 26, 4, 4},
    {9, 3, L::Disc, 79, 25, 4, 4},
    {9, 4, L::Disc, 84, 21, 4, 4},
    {0, 0, L::Disc, 73, 55, 4, 4},
    {11, 0, L::Disc, 36, 48, 4, 4},
    {1, 0, L::Disc, 110, 48, 4, 4},
    {10, 0, L::Disc, 56, 75, 4, 4},
    {2, 0, L::Disc, 90, 75, 4, 4},
    {8, 0, L::Disc, 44.75, 39.25, 1.7, 1.7},
    {8, 0, L::Disc, 44.8, 39.3, 1.7, 1.7},
    {8, 0, L::Disc, 44.85, 39.35, 1.7, 1.7},
    {8, 0, L::Disc, 44.9, 39.39, 1.7, 1.7},
    {8, 0, L::Disc, 44.95, 39.44, 1.7, 1.7},
    {8, 0, L::Disc, 45, 39.49, 1.7, 1.7},
    {8, 0, L::Disc, 45.05, 39.54, 1.7, 1.7},
    {8, 0, L::Disc, 45.1, 39.59, 1.7, 1.7},
    {8, 0, L::Disc, 45.15, 39.63, 1.7, 1.7},
    {8, 0, L::Disc, 45.2, 39.68, 1.7, 1.7},
    {8, 0, L::Disc, 45.25, 39.73, 1.7, 1.7},
    {8, 0, L::Disc, 45.3, 39.78, 1.7, 1.7},
    {8, 0, L::Disc, 45.35, 39.83, 1.7, 1.7},
    {8, 0, L::Disc, 45.4, 39.87, 1.7, 1.7},
    {8, 0, L::Disc, 45.45, 39.92, 1.7, 1.7},
    {8, 0, L::Disc, 45.5, 39.97, 1.7, 1.7},
    {8, 0, L::Disc, 45.55, 40.02, 1.7, 1.7},
    {8, 0, L::Disc, 45.6, 40.07, 1.7, 1.7},
    {8, 0, L::Disc, 45.65, 40.11, 1.7, 1.7},
    {8, 0, L::Disc, 45.7, 40.16, 1.7, 1.7},
    {8, 0, L::Disc, 45.75, 40.21, 1.7, 1.7},
    {8, 0, L::Disc, 45.8, 40.26, 1.7, 1.7},
    {8, 0, L::Disc, 45.85, 40.31, 1.7, 1.7},
    {8, 0, L::Disc, 45.9, 40.35, 1.7, 1.7},
    {8, 0, L::Disc, 45.95, 40.4, 1.7, 1.7},
    {8, 0, L::Disc, 46, 40.45, 1.7, 1.7},
    {8, 0, L::Disc, 46.05, 40.5, 1.7, 1.7},
    {8, 0, L::Disc, 46.1, 40.55, 1.7, 1.7},
    {8, 0, L::Disc, 46.15, 40.59, 1.7, 1.7},
    {8, 0, L::Disc, 46.2, 40.64, 1.7, 1.7},
    {8, 0, L::Disc, 46.25, 40.69, 1.7, 1.7},
    {8, 0, L::Disc, 46.3, 40.74, 1.7, 1.7},
    {8, 0, L::Disc, 46.35, 40.79, 1.7, 1.7},
    {8, 0, L::Disc, 46.4, 40.83, 1.7, 1.7},
    {8, 0, L::Disc, 46.45, 40.88, 1.7, 1.7},
    {8, 0, L::Disc, 46.5, 40.93, 1.7, 1.7},
    {8, 0, L::Disc, 46.55, 40.98, 1.7, 1.7},
    {8, 0, L::Disc, 46.6, 41.03, 1.7, 1.7},
    {8, 0, L::Disc, 46.65, 41.07, 1.7, 1.7},
    {8, 0, L::Disc, 46.7, 41.12, 1.7, 1.7},
    {8, 0, L::Disc, 46.75, 41.17, 1.7, 1.7},
    {8, 4, L::Disc, 103.35, 39.25, 1.7, 1.7},
    {8, 4, L::Disc, 103.3, 39.3, 1.7, 1.7},
    {8, 4, L::Disc, 103.25, 39.35, 1.7, 1.7},
    {8, 4, L::Disc, 103.2, 39.39, 1.7, 1.7},
    {8, 4, L::Disc, 103.15, 39.44, 1.7, 1.7},
    {8, 4, L::Disc, 103.1, 39.49, 1.7, 1.7},
    {8, 4, L::Disc, 103.05, 39.54, 1.7, 1.7},
    {8, 4, L::Disc, 103, 39.59, 1.7, 1.7},
    {8, 4, L::Disc, 102.95, 39.63, 1.7, 1.7},
    {8, 4, L::Disc, 102.9, 39.68, 1.7, 1.7},
    {8, 4, L::Disc, 102.85, 39.73, 1.7, 1.7},
    {8, 4, L::Disc, 102.8, 39.78, 1.7, 1.7},
    {8, 4, L::Disc, 102.75, 39.83, 1.7, 1.7},
    {8, 4, L::Disc, 102.7, 39.87, 1.7, 1.7},
    {8, 4, L::Disc, 102.65, 39.92, 1.7, 1.7},
    {8, 4, L::Disc, 102.6, 39.97, 1.7, 1.7},
    {8, 4, L::Disc, 102.55, 40.02, 1.7, 1.7},
    {8, 4, L::Disc, 102.5, 40.07, 1.7, 1.7},
    {8, 4, L::Disc, 102.45, 40.11, 1.7, 1.7},
    {8, 4, L::Disc, 102.4, 40.16, 1.7, 1.7},
    {8, 4, L::Disc, 102.35, 40.21, 1.7, 1.7},
    {8, 4, L::Disc, 102.3, 40.26, 1.7, 1.7},
    {8, 4, L::Disc, 102.25, 40.31, 1.7, 1.7},
    {8, 4, L::Disc, 102.2, 40.35, 1.7, 1.7},
    {8, 4, L::Disc, 102.15, 40.4, 1.7, 1.7},
    {8, 4, L::Disc, 102.1, 40.45, 1.7, 1.7},
    {8, 4, L::Disc, 102.05, 40.5, 1.7, 1.7},
    {8, 4, L::Disc, 102, 40.55, 1.7, 1.7},
    {8, 4, L::Disc, 101.95, 40.59, 1.7, 1.7},
    {8, 4, L::Disc, 101.9, 40.64, 1.7, 1.7},
    {8, 4, L::Disc, 101.85, 40.69, 1.7, 1.7},
    {8, 4, L::Disc, 101.8, 40.74, 1.7, 1.7},
    {8, 4, L::Disc, 101.75, 40.79, 1.7, 1.7},
    {8, 4, L::Disc, 101.7, 40.83, 1.7, 1.7},
    {8, 4, L::Disc, 101.65, 40.88, 1.7, 1.7},
    {8, 4, L::Disc, 101.6, 40.93, 1.7, 1.7},
    {8, 4, L::Disc, 101.55, 40.98, 1.7, 1.7},
    {8, 4, L::Disc, 101.5, 41.03, 1.7, 1.7},
    {8, 4, L::Disc, 101.45, 41.07, 1.7, 1.7},
    {8, 4, L::Disc, 101.4, 41.12, 1.7, 1.7},
    {8, 4, L::Disc, 101.35, 41.17, 1.7, 1.7},
    {8, 2, L::Disc, 72.65, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.7, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.75, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.8, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.85, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.9, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 72.95, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.05, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.1, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.15, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.2, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.25, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.3, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.35, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.4, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.45, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.5, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.55, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.6, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.65, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.7, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.75, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.8, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.85, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.9, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 73.95, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.05, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.1, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.15, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.2, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.25, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.3, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.35, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.4, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.45, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.5, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.55, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.6, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.65, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.7, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.75, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.8, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.85, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.9, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 74.95, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.05, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.1, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.15, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.2, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.25, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.3, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.35, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.4, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.45, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.5, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.55, 46.15, 1.7, 1.7},
    {8, 2, L::Disc, 75.6, 46.15, 1.7, 1.7},
    {8, 1, L::Disc, 55.45, 51.35, 1.7, 1.7},
    {8, 1, L::Disc, 55.44, 51.4, 1.7, 1.7},
    {8, 1, L::Disc, 55.43, 51.45, 1.7, 1.7},
    {8, 1, L::Disc, 55.42, 51.5, 1.7, 1.7},
    {8, 1, L::Disc, 55.41, 51.55, 1.7, 1.7},
    {8, 1, L::Disc, 55.39, 51.6, 1.7, 1.7},
    {8, 1, L::Disc, 55.38, 51.65, 1.7, 1.7},
    {8, 1, L::Disc, 55.37, 51.7, 1.7, 1.7},
    {8, 1, L::Disc, 55.36, 51.75, 1.7, 1.7},
    {8, 1, L::Disc, 55.35, 51.8, 1.7, 1.7},
    {8, 1, L::Disc, 55.34, 51.85, 1.7, 1.7},
    {8, 1, L::Disc, 55.33, 51.9, 1.7, 1.7},
    {8, 1, L::Disc, 55.32, 51.95, 1.7, 1.7},
    {8, 1, L::Disc, 55.31, 52, 1.7, 1.7},
    {8, 1, L::Disc, 55.3, 52.05, 1.7, 1.7},
    {8, 1, L::Disc, 55.28, 52.1, 1.7, 1.7},
    {8, 1, L::Disc, 55.27, 52.15, 1.7, 1.7},
    {8, 1, L::Disc, 55.26, 52.2, 1.7, 1.7},
    {8, 1, L::Disc, 55.25, 52.25, 1.7, 1.7},
    {8, 1, L::Disc, 55.24, 52.3, 1.7, 1.7},
    {8, 1, L::Disc, 55.23, 52.35, 1.7, 1.7},
    {8, 1, L::Disc, 55.22, 52.4, 1.7, 1.7},
    {8, 1, L::Disc, 55.21, 52.45, 1.7, 1.7},
    {8, 1, L::Disc, 55.2, 52.5, 1.7, 1.7},
    {8, 1, L::Disc, 55.19, 52.55, 1.7, 1.7},
    {8, 1, L::Disc, 55.17, 52.6, 1.7, 1.7},
    {8, 1, L::Disc, 55.16, 52.65, 1.7, 1.7},
    {8, 1, L::Disc, 55.15, 52.7, 1.7, 1.7},
    {8, 1, L::Disc, 55.14, 52.75, 1.7, 1.7},
    {8, 1, L::Disc, 55.13, 52.8, 1.7, 1.7},
    {8, 1, L::Disc, 55.12, 52.85, 1.7, 1.7},
    {8, 1, L::Disc, 55.11, 52.9, 1.7, 1.7},
    {8, 1, L::Disc, 55.1, 52.95, 1.7, 1.7},
    {8, 1, L::Disc, 55.09, 53, 1.7, 1.7},
    {8, 1, L::Disc, 55.08, 53.05, 1.7, 1.7},
    {8, 1, L::Disc, 55.06, 53.1, 1.7, 1.7},
    {8, 1, L::Disc, 55.05, 53.15, 1.7, 1.7},
    {8, 1, L::Disc, 55.04, 53.2, 1.7, 1.7},
    {8, 1, L::Disc, 55.03, 53.25, 1.7, 1.7},
    {8, 1, L::Disc, 55.02, 53.3, 1.7, 1.7},
    {8, 1, L::Disc, 55.01, 53.35, 1.7, 1.7},
    {8, 1, L::Disc, 55, 53.4, 1.7, 1.7},
    {8, 1, L::Disc, 54.99, 53.45, 1.7, 1.7},
    {8, 1, L::Disc, 54.98, 53.5, 1.7, 1.7},
    {8, 1, L::Disc, 54.97, 53.55, 1.7, 1.7},
    {8, 1, L::Disc, 54.95, 53.6, 1.7, 1.7},
    {8, 1, L::Disc, 54.94, 53.65, 1.7, 1.7},
    {8, 1, L::Disc, 54.93, 53.7, 1.7, 1.7},
    {8, 1, L::Disc, 54.92, 53.75, 1.7, 1.7},
    {8, 1, L::Disc, 54.91, 53.8, 1.7, 1.7},
    {8, 1, L::Disc, 54.9, 53.85, 1.7, 1.7},
    {8, 1, L::Disc, 54.89, 53.9, 1.7, 1.7},
    {8, 1, L::Disc, 54.88, 53.95, 1.7, 1.7},
    {8, 1, L::Disc, 54.87, 54, 1.7, 1.7},
    {8, 1, L::Disc, 54.86, 54.05, 1.7, 1.7},
    {8, 1, L::Disc, 54.85, 54.1, 1.7, 1.7},
    {8, 3, L::Disc, 92.95, 51.35, 1.7, 1.7},
    {8, 3, L::Disc, 92.96, 51.4, 1.7, 1.7},
    {8, 3, L::Disc, 92.97, 51.45, 1.7, 1.7},
    {8, 3, L::Disc, 92.98, 51.5, 1.7, 1.7},
    {8, 3, L::Disc, 92.99, 51.55, 1.7, 1.7},
    {8, 3, L::Disc, 93.01, 51.6, 1.7, 1.7},
    {8, 3, L::Disc, 93.02, 51.65, 1.7, 1.7},
    {8, 3, L::Disc, 93.03, 51.7, 1.7, 1.7},
    {8, 3, L::Disc, 93.04, 51.75, 1.7, 1.7},
    {8, 3, L::Disc, 93.05, 51.8, 1.7, 1.7},
    {8, 3, L::Disc, 93.06, 51.85, 1.7, 1.7},
    {8, 3, L::Disc, 93.07, 51.9, 1.7, 1.7},
    {8, 3, L::Disc, 93.08, 51.95, 1.7, 1.7},
    {8, 3, L::Disc, 93.09, 52, 1.7, 1.7},
    {8, 3, L::Disc, 93.1, 52.05, 1.7, 1.7},
    {8, 3, L::Disc, 93.12, 52.1, 1.7, 1.7},
    {8, 3, L::Disc, 93.13, 52.15, 1.7, 1.7},
    {8, 3, L::Disc, 93.14, 52.2, 1.7, 1.7},
    {8, 3, L::Disc, 93.15, 52.25, 1.7, 1.7},
    {8, 3, L::Disc, 93.16, 52.3, 1.7, 1.7},
    {8, 3, L::Disc, 93.17, 52.35, 1.7, 1.7},
    {8, 3, L::Disc, 93.18, 52.4, 1.7, 1.7},
    {8, 3, L::Disc, 93.19, 52.45, 1.7, 1.7},
    {8, 3, L::Disc, 93.2, 52.5, 1.7, 1.7},
    {8, 3, L::Disc, 93.21, 52.55, 1.7, 1.7},
    {8, 3, L::Disc, 93.23, 52.6, 1.7, 1.7},
    {8, 3, L::Disc, 93.24, 52.65, 1.7, 1.7},
    {8, 3, L::Disc, 93.25, 52.7, 1.7, 1.7},
    {8, 3, L::Disc, 93.26, 52.75, 1.7, 1.7},
    {8, 3, L::Disc, 93.27, 52.8, 1.7, 1.7},
    {8, 3, L::Disc, 93.28, 52.85, 1.7, 1.7},
    {8, 3, L::Disc, 93.29, 52.9, 1.7, 1.7},
    {8, 3, L::Disc, 93.3, 52.95, 1.7, 1.7},
    {8, 3, L::Disc, 93.31, 53, 1.7, 1.7},
    {8, 3, L::Disc, 93.32, 53.05, 1.7, 1.7},
    {8, 3, L::Disc, 93.34, 53.1, 1.7, 1.7},
    {8, 3, L::Disc, 93.35, 53.15, 1.7, 1.7},
    {8, 3, L::Disc, 93.36, 53.2, 1.7, 1.7},
    {8, 3, L::Disc, 93.37, 53.25, 1.7, 1.7},
    {8, 3, L::Disc, 93.38, 53.3, 1.7, 1.7},
    {8, 3, L::Disc, 93.39, 53.35, 1.7, 1.7},
    {8, 3, L::Disc, 93.4, 53.4, 1.7, 1.7},
    {8, 3, L::Disc, 93.41, 53.45, 1.7, 1.7},
    {8, 3, L::Disc, 93.42, 53.5, 1.7, 1.7},
    {8, 3, L::Disc, 93.43, 53.55, 1.7, 1.7},
    {8, 3, L::Disc, 93.45, 53.6, 1.7, 1.7},
    {8, 3, L::Disc, 93.46, 53.65, 1.7, 1.7},
    {8, 3, L::Disc, 93.47, 53.7, 1.7, 1.7},
    {8, 3, L::Disc, 93.48, 53.75, 1.7, 1.7},
    {8, 3, L::Disc, 93.49, 53.8, 1.7, 1.7},
    {8, 3, L::Disc, 93.5, 53.85, 1.7, 1.7},
    {8, 3, L::Disc, 93.51, 53.9, 1.7, 1.7},
    {8, 3, L::Disc, 93.52, 53.95, 1.7, 1.7},
    {8, 3, L::Disc, 93.53, 54, 1.7, 1.7},
    {8, 3, L::Disc, 93.54, 54.05, 1.7, 1.7},
    {8, 3, L::Disc, 93.56, 54.1, 1.7, 1.7},
    {3, 1, L::Disc, 56.75, 28.75, 1.7, 1.7},
    {3, 2, L::Disc, 52.35, 33.35, 1.7, 1.7},
    {3, 3, L::Disc, 47.95, 37.95, 1.7, 1.7},
    {3, 4, L::Disc, 43.55, 42.55, 1.7, 1.7},
    {4, 1, L::Disc, 74.15, 33.65, 1.7, 1.7},
    {4, 2, L::Disc, 74.15, 38.65, 1.7, 1.7},
    {4, 3, L::Disc, 74.15, 43.65, 1.7, 1.7},
    {4, 4, L::Disc, 74.15, 48.65, 1.7, 1.7},
    {5, 1, L::Disc, 91.55, 28.75, 1.7, 1.7},
    {5, 2, L::Disc, 95.95, 33.35, 1.7, 1.7},
    {5, 3, L::Disc, 100.35, 37.95, 1.7, 1.7},
    {5, 4, L::Disc, 104.75, 42.55, 1.7, 1.7},
    {11, 1, L::Disc, 45.25, 50.55, 1.7, 1.7},
    {11, 2, L::Disc, 51.85, 51.95, 1.7, 1.7},
    {11, 3, L::Disc, 58.45, 53.35, 1.7, 1.7},
    {11, 4, L::Disc, 65.05, 54.75, 1.7, 1.7},
    {0, 4, L::Disc, 103.05, 50.55, 1.7, 1.7},
    {0, 3, L::Disc, 96.45, 51.95, 1.7, 1.7},
    {0, 2, L::Disc, 89.85, 53.35, 1.7, 1.7},
    {0, 1, L::Disc, 83.25, 54.75, 1.7, 1.7},
    {10, 4, L::Disc, 42.35, 55.75, 1.7, 1.7},
    {10, 3, L::Disc, 45.55, 60.35, 1.7, 1.7},
    {10, 2, L::Disc, 48.75, 64.95, 1.7, 1.7},
    {10, 1, L::Disc, 51.95, 69.55, 1.7, 1.7},
    {2, 4, L::Disc, 65.15, 76.15, 1.7, 1.7},
    {2, 3, L::Disc, 71.15, 76.15, 1.7, 1.7},
    {2, 2, L::Disc, 77.15, 76.15, 1.7, 1.7},
    {2, 1, L::Disc, 83.15, 76.15, 1.7, 1.7},
    {1, 1, L::Disc, 106.95, 55.75, 1.7, 1.7},
    {1, 2, L::Disc, 103.75, 60.35, 1.7, 1.7},
    {1, 3, L::Disc, 100.55, 64.95, 1.7, 1.7},
    {1, 4, L::Disc, 97.35, 69.55, 1.7, 1.7},
};
constexpr Scale kHeadToHeadBasketballScale{7.6, -167.6, -18};

Game::Outputs wire_head_to_head_basketball(std::uint32_t r, std::uint32_t o) {
  // R6 and R7 each carry half of the grids
  const std::uint32_t columns = r & 0x3F;
  const std::uint32_t grids = ((r & 0x40) != 0 ? columns : 0) | ((r & 0x80) != 0 ? columns << 6 : 0);
  return {grids, (o >> 1) & 0x7F, r & 0x0F, binary_speaker(r & 0x100)};
}

TiGame make_head_to_head_basketball() {
  TiGame made;
  Game& game = made.game;
  game.id = "h2hbaskb";
  game.name = "Head to Head Basketball";
  game.maker = "Coleco";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 12;
  game.share = 14;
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
      key("Start/Display", "Return, Pad1 Start", 1, 2, 350, 690, 96, 64, "Display"),
      key("P2 Defense Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 28, 690, 96, 64, "<"),
      key("P2 Defense Right", "D, Pad2 Right, Pad2 LStickRight", 2, 1, 134, 690, 96, 64, ">"),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 4}}, 250, 704, 60, 16),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 4}}, 250, 740, 60, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp3320a", 1024, "14a765e42a39f8d3a465c990e09dd651e595a1c5"};
  made.output_array = {"tms1000_h2hbaskb_output.pla", 365, "96303eb22375129b0dfbfcd823c8ca5b919511bc"};
  made.extra = Extra::Capacitor;
  made.wire = wire_head_to_head_basketball;
  return made;
}

// ---- Head to Head Hockey ----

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

Game::Outputs wire_head_to_head_hockey(std::uint32_t r, std::uint32_t o) {
  // R6 and R7 each carry half of the grids
  const std::uint32_t columns = r & 0x3F;
  const std::uint32_t grids = ((r & 0x40) != 0 ? columns : 0) | ((r & 0x80) != 0 ? columns << 6 : 0);
  return {grids, (o >> 1) & 0x7F, r & 0x0F, binary_speaker(r & 0x100)};
}

TiGame make_head_to_head_hockey() {
  TiGame made;
  Game& game = made.game;
  game.id = "h2hhockey";
  game.name = "Head to Head Hockey";
  game.maker = "Coleco";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 12;
  game.share = 14;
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
      key("Start/Display", "Return, Pad1 Start", 1, 2, 350, 690, 96, 64, "Display"),
      key("P2 Defense Left", "A, Pad2 Left, Pad2 LStickLeft", 2, 2, 28, 690, 96, 64, "<"),
      key("P2 Defense Right", "D, Pad2 Right, Pad2 LStickRight", 2, 1, 134, 690, 96, 64, ">"),
      key("P2 Goalie Left", "Q, Pad2 LB", 3, 2, 28, 764, 96, 50, "< Goalie", {226, 190, 52}),
      key("P2 Goalie Right", "E, Pad2 RB", 3, 1, 134, 764, 96, 50, "Goalie >", {226, 190, 52}),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 0}, {"2", 0, 4}}, 250, 704, 60, 16),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 2, 0}, {"2", 2, 4}}, 250, 740, 60, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp3321a", 1024, "ed740c98ce96ad70ee5237eccae1f54a75ad8100"};
  made.output_array = {"tms1000_h2hhockey_output.pla", 365, "96303eb22375129b0dfbfcd823c8ca5b919511bc"};
  made.extra = Extra::Capacitor;
  made.wire = wire_head_to_head_hockey;
  return made;
}

// ---- Head to Head Baseball ----

constexpr Print kHeadToHeadBaseballPrints[] = {
    {P::Box, 12.3, 6.7, 54.4, 35.6, {209, 209, 209}},
    {P::Box, 12.7, 7.1, 53.6, 13.5, {28, 153, 79}},
    {P::Box, 12.7, 21, 53.6, 13.5, {0, 0, 0}},
    {P::Box, 12.7, 34.9, 53.6, 7, {28, 153, 79}},
    {P::Text, 14, 7.1, 3, 13.5, {230, 230, 230}, "BALLS"},
    {P::Text, 20, 7.1, 3, 13.5, {230, 230, 230}, "STRIKES"},
    {P::Text, 26, 7.1, 3, 13.5, {230, 230, 230}, "OUTS"},
    {P::Text, 32, 7.1, 3, 13.5, {230, 230, 230}, "INNING"},
    {P::Text, 38, 11.7, 28, 4.3, {230, 230, 230}, "SCOREBOARD"},
    {P::Text, 38, 11.7, 28, 4.3, {230, 230, 230}, "SCOREBOARD"},
    {P::Text, 13, 36.8, 11, 3, {230, 230, 230}, "AWAY"},
    {P::Text, 25, 36.8, 11, 3, {230, 230, 230}, "HOME"},
    {P::Box, 12.7, 21, 53.6, 13.5, {51, 76, 255}},
    {P::Box, 18.3, 6.8, 0.4, 28, {209, 209, 209}},
    {P::Box, 24.3, 6.8, 0.4, 35.4, {209, 209, 209}},
    {P::Box, 30.3, 6.8, 0.4, 28, {209, 209, 209}},
    {P::Box, 36.3, 6.8, 0.4, 35.4, {209, 209, 209}},
    {P::Disc, 0, 50, 80, 80, {209, 209, 209}},
    {P::Disc, 1, 51, 78, 78, {196, 178, 51}},
    {P::Disc, 10.5, 60.5, 59, 59, {209, 209, 209}},
    {P::Disc, 11.5, 61.5, 57, 57, {196, 178, 51}},
    {P::Disc, 15, 65, 50, 50, {209, 209, 209}},
    {P::Disc, 16, 66, 48, 48, {28, 153, 79}},
    {P::Disc, 33, 76, 14, 14, {209, 209, 209}},
    {P::Disc, 34, 77, 12, 12, {0, 0, 0}},
    {P::Box, 34, 85, 12, 30, {209, 209, 209}},
    {P::Disc, 34, 77.5, 12, 12, {0, 0, 0}},
    {P::Disc, 15, 100, 50, 35.5, {209, 209, 209}},
    {P::Disc, 16, 101, 48, 34.5, {0, 0, 0}},
    {P::Box, 35, 84, 10, 30, {0, 0, 0}},
    {P::Box, 15, 125, 50, 10.5, {209, 209, 209}},
    {P::Box, 16, 124.9, 48, 10.6, {0, 0, 0}},
    {P::Box, 35, 53, 10, 10, {209, 209, 209}},
    {P::Box, 36, 54, 8, 8, {0, 0, 0}},
    {P::Box, 3, 85, 10, 10, {209, 209, 209}},
    {P::Box, 4, 86, 8, 8, {0, 0, 0}},
    {P::Box, 67, 85, 10, 10, {209, 209, 209}},
    {P::Box, 68, 86, 8, 8, {0, 0, 0}},
    {P::Disc, 36.5, 79.5, 7, 7, {201, 201, 201}},
    {P::Disc, 37.1, 80.1, 5.8, 5.8, {0, 0, 0}},
    {P::Disc, 36.5, 116, 7, 7, {209, 209, 209}},
    {P::Disc, 37.5, 117, 5, 5, {0, 0, 0}},
    {P::Box, 36.5, 116, 7, 3.5, {209, 209, 209}},
    {P::Box, 37.5, 117, 5, 3.51, {0, 0, 0}},
    {P::Box, 47, 116, 7, 7, {209, 209, 209}},
    {P::Box, 48, 117, 5, 5, {0, 0, 0}},
    {P::Box, 26, 116, 7, 7, {209, 209, 209}},
    {P::Box, 27, 117, 5, 5, {0, 0, 0}},
    {P::Text, 30, 71.7, 20, 3.6, {232, 232, 232}, "PITCHER"},
    {P::Text, 60, 88.85, 3.5, 2.3, {235, 235, 235}, "1ST"},
    {P::Text, 37, 66.5, 6, 2.3, {235, 235, 235}, "2ND"},
    {P::Text, 16.5, 88.85, 4, 2.3, {235, 235, 235}, "3RD"},
    {P::Text, 30, 124, 20, 3.6, {230, 230, 230}, "HOME"},
};
constexpr Lamp kHeadToHeadBaseballLamps[] = {
    {0, 0, L::Digit, 13, 24, 5, 7.5},           {1, 0, L::Digit, 19, 24, 5, 7.5},
    {2, 0, L::Digit, 25, 24, 5, 7.5},           {3, 0, L::Digit, 31, 24, 5, 7.5},
    {4, 0, L::Digit, 43, 24, 5, 7.5},           {5, 0, L::Digit, 49, 24, 5, 7.5},
    {6, 0, L::Digit, 55, 24, 5, 7.5},           {7, 0, L::Digit, 61, 24, 5, 7.5},
    {0, 8, L::Disc, 37.62, 80.62, 4.76, 4.76},  {1, 8, L::Disc, 37.62, 92.62, 4.76, 4.76},
    {2, 8, L::Disc, 37.62, 104.62, 4.76, 4.76}, {3, 8, L::Disc, 37.62, 117.12, 4.76, 4.76},
    {4, 8, L::Disc, 37.62, 129.12, 4.76, 4.76}, {5, 8, L::Disc, 48.12, 117.12, 4.76, 4.76},
    {6, 8, L::Disc, 69.62, 87.62, 4.76, 4.76},  {7, 8, L::Disc, 37.62, 55.62, 4.76, 4.76},
    {8, 8, L::Disc, 5.62, 87.62, 4.76, 4.76},
};
constexpr Scale kHeadToHeadBaseballScale{5.8, 39, 10};

Game::Outputs wire_head_to_head_baseball(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {(r & 0xFF) | ((r >> 1) & 0x100), (r & 0x100) | (o & 0x7F), ((r >> 4) & 0x0F) | kAlways,
          binary_speaker(r & 0x400)};
}

TiGame make_head_to_head_baseball() {
  TiGame made;
  Game& game = made.game;
  game.id = "h2hbaseb";
  game.name = "Head to Head Baseball";
  game.maker = "Coleco";
  game.clock_hz = 2'800'000;
  game.cycles = 48;
  game.grids = 9;
  game.share = 11;
  game.width = 560;
  game.height = 960;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{28, 153, 79},
                        {"HEAD TO HEAD BASEBALL", {280, 816}, 18},
                        kHeadToHeadBaseballScale,
                        kHeadToHeadBaseballPrints});
  };
  add_lamps(game.lights, kHeadToHeadBaseballLamps, kHeadToHeadBaseballScale, kRedLight, {60, 240, 240});
  game.buttons = {
      key("P1 Swing", "Space, Pad1 A", kAlwaysRead, 8, 410, 846, 120, 90, "Swing", {198, 44, 38}, kWhite),
      key("P2 Curve", "V, Pad1 LB, Pad2 X", 3, 1, 30, 846, 100, 42, "Curve"),
      key("P2 Fast Pitch", "F, Pad2 Y, Pad1 Y", 3, 2, 30, 896, 100, 42, "Fast"),
      key("Button N", "N, Pad1 B", 0, 4, 150, 846, 52, 42, "N", {226, 190, 52}),
      key("Button B", "B, Pad1 RB", 1, 1, 214, 846, 52, 42, "B", {226, 190, 52}),
      key("Button P", "P, Pad2 A, Pad1 Back", 2, 1, 150, 896, 52, 42, "P", {226, 190, 52}),
      key("Button S", "S, Pad1 Start", 2, 2, 214, 896, 52, 42, "S", {226, 190, 52}),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", kAlwaysRead, 0, 48}, {"2", kAlwaysRead, 1, 42}}, 310,
            884, 60, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1525", 2048, "2cc9f35f077c1209c46d16ec853af87e4725c2fd"};
  made.output_array = {"tms1100_h2hbaseb_output.pla", 365, "6ab4a7c52e6010b7c7158463cb499973e52ff556"};
  made.wire = wire_head_to_head_baseball;
  return made;
}

// ---- Total Control 4 ----

constexpr Print kTotalControl4Prints[] = {
    {P::Box, 0.05, 1.9, 10.9, 7.95, {12, 12, 14}}, {P::Box, 0.05, 3.95, 10.9, 0.04, {178, 178, 178}},
    {P::Box, 3, 5.05, 0.02, 4.7, {70, 72, 76}},    {P::Box, 4, 5.05, 0.02, 4.7, {70, 72, 76}},
    {P::Box, 5, 5.05, 0.02, 4.7, {70, 72, 76}},    {P::Box, 6, 5.05, 0.02, 4.7, {70, 72, 76}},
    {P::Box, 7, 5.05, 0.02, 4.7, {70, 72, 76}},    {P::Box, 8, 5.05, 0.02, 4.7, {70, 72, 76}},
    {P::Box, 9, 5.05, 0.02, 4.7, {70, 72, 76}},    {P::Box, 10, 5.05, 0.02, 4.7, {70, 72, 76}},
    {P::Box, 2, 5.05, 0.03, 4.7, {178, 178, 178}}, {P::Box, 10, 5.05, 0.03, 4.7, {178, 178, 178}},
};
constexpr Lamp kTotalControl4Lamps[] = {
    {7, 7, L::Disc, 1.23, 2.73, 0.55, 0.55},  {8, 7, L::Disc, 2.23, 2.73, 0.55, 0.55},
    {9, 7, L::Disc, 3.23, 2.73, 0.55, 0.55},  {5, 7, L::Disc, 4.22, 2.73, 0.55, 0.55},
    {5, 0, L::Digit, 5.5, 2, 1, 1.5},         {9, 0, L::Digit, 6.5, 2, 1, 1.5},
    {8, 0, L::Digit, 8, 2, 1, 1.5},           {7, 0, L::Digit, 9, 2, 1, 1.5},
    {0, 0, L::Disc, 1.23, 5.22, 0.55, 0.55},  {0, 1, L::Disc, 2.23, 5.22, 0.55, 0.55},
    {0, 2, L::Disc, 3.23, 5.22, 0.55, 0.55},  {0, 3, L::Disc, 4.22, 5.22, 0.55, 0.55},
    {0, 4, L::Disc, 5.22, 5.22, 0.55, 0.55},  {0, 5, L::Disc, 6.22, 5.22, 0.55, 0.55},
    {0, 6, L::Disc, 7.22, 5.22, 0.55, 0.55},  {0, 7, L::Disc, 8.22, 5.22, 0.55, 0.55},
    {0, 8, L::Disc, 9.22, 5.22, 0.55, 0.55},  {1, 0, L::Disc, 1.23, 6.22, 0.55, 0.55},
    {1, 1, L::Disc, 2.23, 6.22, 0.55, 0.55},  {1, 2, L::Disc, 3.23, 6.22, 0.55, 0.55},
    {1, 3, L::Disc, 4.22, 6.22, 0.55, 0.55},  {1, 4, L::Disc, 5.22, 6.22, 0.55, 0.55},
    {1, 5, L::Disc, 6.22, 6.22, 0.55, 0.55},  {1, 6, L::Disc, 7.22, 6.22, 0.55, 0.55},
    {1, 7, L::Disc, 8.22, 6.22, 0.55, 0.55},  {1, 8, L::Disc, 9.22, 6.22, 0.55, 0.55},
    {8, 8, L::Disc, 0.22, 7.22, 0.55, 0.55},  {2, 0, L::Disc, 1.23, 7.22, 0.55, 0.55},
    {2, 1, L::Disc, 2.23, 7.22, 0.55, 0.55},  {2, 2, L::Disc, 3.23, 7.22, 0.55, 0.55},
    {2, 3, L::Disc, 4.22, 7.22, 0.55, 0.55},  {2, 4, L::Disc, 5.22, 7.22, 0.55, 0.55},
    {2, 5, L::Disc, 6.22, 7.22, 0.55, 0.55},  {2, 6, L::Disc, 7.22, 7.22, 0.55, 0.55},
    {2, 7, L::Disc, 8.22, 7.22, 0.55, 0.55},  {2, 8, L::Disc, 9.22, 7.22, 0.55, 0.55},
    {7, 8, L::Disc, 10.22, 7.22, 0.55, 0.55}, {3, 0, L::Disc, 1.23, 8.22, 0.55, 0.55},
    {3, 1, L::Disc, 2.23, 8.22, 0.55, 0.55},  {3, 2, L::Disc, 3.23, 8.22, 0.55, 0.55},
    {3, 3, L::Disc, 4.22, 8.22, 0.55, 0.55},  {3, 4, L::Disc, 5.22, 8.22, 0.55, 0.55},
    {3, 5, L::Disc, 6.22, 8.22, 0.55, 0.55},  {3, 6, L::Disc, 7.22, 8.22, 0.55, 0.55},
    {3, 7, L::Disc, 8.22, 8.22, 0.55, 0.55},  {3, 8, L::Disc, 9.22, 8.22, 0.55, 0.55},
    {4, 0, L::Disc, 1.23, 9.22, 0.55, 0.55},  {4, 1, L::Disc, 2.23, 9.22, 0.55, 0.55},
    {4, 2, L::Disc, 3.23, 9.22, 0.55, 0.55},  {4, 3, L::Disc, 4.22, 9.22, 0.55, 0.55},
    {4, 4, L::Disc, 5.22, 9.22, 0.55, 0.55},  {4, 5, L::Disc, 6.22, 9.22, 0.55, 0.55},
    {4, 6, L::Disc, 7.22, 9.22, 0.55, 0.55},  {4, 7, L::Disc, 8.22, 9.22, 0.55, 0.55},
    {4, 8, L::Disc, 9.22, 9.22, 0.55, 0.55},
};
constexpr Scale kTotalControl4Scale{62, 59, -107.8};

Game::Outputs wire_total_control_4(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, (o & 0xFF) | ((r << 2) & 0x100), r & 0x23F, binary_speaker(r & 0x400)};
}

TiGame make_total_control_4() {
  TiGame made;
  Game& game = made.game;
  game.id = "tc4";
  game.name = "Total Control 4";
  game.maker = "Coleco";
  game.clock_hz = 450'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 800;
  game.height = 760;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{56, 60, 70}, {"TOTAL CONTROL 4", {400, 508}, 12}, kTotalControl4Scale, kTotalControl4Prints});
  };
  add_lamps(game.lights, kTotalControl4Lamps, kTotalControl4Scale);
  game.buttons = {
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 4, 4, 72, 528, 50, 42, "^"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 4, 8, 72, 616, 50, 42, "V"),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 4, 2, 20, 572, 50, 42, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 4, 1, 124, 572, 50, 42, ">"),
      key("P2 Aim Up", "T, Pad2 RStickUp", 3, 4, 232, 528, 50, 42, "^", {226, 190, 52}),
      key("P2 Aim Down", "G, Pad2 RStickDown", 3, 8, 232, 616, 50, 42, "V", {226, 190, 52}),
      key("P2 Aim Left", "F, Pad2 RStickLeft", 3, 2, 180, 572, 50, 42, "<", {226, 190, 52}),
      key("P2 Aim Right", "H, Pad2 RStickRight", 3, 1, 284, 572, 50, 42, ">", {226, 190, 52}),
      key("P2 Pass/Shoot 1", "Q, Pad2 X", 5, 2, 20, 672, 72, 54, "1", {198, 44, 38}, kWhite),
      key("P2 Pass/Shoot 2", "E, Pad2 A", 5, 4, 98, 672, 72, 54, "2", {198, 44, 38}, kWhite),
      key("P2 Pass/Shoot 3", "R, Pad2 B", 5, 1, 176, 672, 72, 54, "3", {198, 44, 38}, kWhite),
      key("P2 D/K", "V, Pad2 Y", 5, 8, 254, 672, 72, 54, "D/K", {52, 98, 186}, kWhite),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 4, 522, 528, 50, 42, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 8, 522, 616, 50, 42, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 2, 470, 572, 50, 42, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 1, 574, 572, 50, 42, ">"),
      key("P1 Aim Up", "I, Pad1 RStickUp", 2, 4, 682, 528, 50, 42, "^", {226, 190, 52}),
      key("P1 Aim Down", "K, Pad1 RStickDown", 2, 8, 682, 616, 50, 42, "V", {226, 190, 52}),
      key("P1 Aim Left", "J, Pad1 RStickLeft", 2, 2, 630, 572, 50, 42, "<", {226, 190, 52}),
      key("P1 Aim Right", "L, Pad1 RStickRight", 2, 1, 734, 572, 50, 42, ">", {226, 190, 52}),
      key("P1 Pass/Shoot 1", "Space, Pad1 X", 0, 2, 470, 672, 72, 54, "1", {198, 44, 38}, kWhite),
      key("P1 Pass/Shoot 2", "N, Pad1 A", 0, 4, 548, 672, 72, 54, "2", {198, 44, 38}, kWhite),
      key("P1 Pass/Shoot 3", "M, Pad1 B", 0, 1, 626, 672, 72, 54, "3", {198, 44, 38}, kWhite),
      key("P1 D/K", "B, Pad1 Y", 0, 8, 704, 672, 72, 54, "D/K", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Cartridge", "4, Pad1 Back", "Cartridge",
            {{"Football", 9, 8}, {"Hockey", 9, 4}, {"Soccer", 9, 2}, {"Basketball", 9, 1}}, 366, 560, 16, 92),
  };
  made.chip = Model::Tms1400;
  made.program = {"mp7334", 4096, "a9ae342d7ff8dae1dedcd1e4984bcfae68586581"};
  made.output_array = {"tms1400_tc4_output.pla", 557, "f83bf5faa5b3cb51f87adc1639b00d6f9a71ad19"};
  made.wire = wire_total_control_4;
  return made;
}

} // namespace

std::vector<const TiGame*> coleco_games() {
  static const TiGame kHeadToHeadBasketball = make_head_to_head_basketball();
  static const TiGame kHeadToHeadHockey = make_head_to_head_hockey();
  static const TiGame kHeadToHeadBaseball = make_head_to_head_baseball();
  static const TiGame kTotalControl4 = make_total_control_4();
  return {&kHeadToHeadBasketball, &kHeadToHeadHockey, &kHeadToHeadBaseball, &kTotalControl4};
}

} // namespace vitrine::cores::tms1000
