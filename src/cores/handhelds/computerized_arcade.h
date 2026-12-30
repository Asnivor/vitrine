// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

namespace vitrine::cores::handhelds {

struct LampAt {
  int grid = 0;
  int segment = 0;
};
struct KeyAt {
  int line = 0;
  int bits = 0;
};

// How a chip is wired to Tandy's Computerized Arcade. The lighted buttons are numbered from 0, down each column in turn.
struct ArcadeWiring {
  LampAt (*lamp)(int pad) = nullptr;
  KeyAt (*button)(int pad) = nullptr;
  KeyAt repeat_2;
  KeyAt space_2;
  KeyAt start;
  KeyAt select;
  KeyAt play_2;
};

// The case, the lamps and the buttons of the Computerized Arcade, which came with a TMS1100 and later with a COP421.
void add_computerized_arcade(Game& game, const ArcadeWiring& wiring);

} // namespace vitrine::cores::handhelds
