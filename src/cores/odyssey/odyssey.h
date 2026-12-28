// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <string_view>

namespace vitrine::cores {

const emu::CoreFactory& odyssey_factory();

namespace odyssey {

// J2 copper links. Net numbers have no significance except equality.
class Card {
public:
  explicit Card(std::string_view links = {});
  bool joins(int first, int second) const { return nets_[first] == nets_[second]; }
  bool feeds(int pin) const { return joins(2, 4) && joins(6, pin); }

private:
  std::array<int, 45> nets_{};
};

Card numbered_card(int number);

enum Knob { Horizontal1, Vertical1, English1, Horizontal2, Vertical2, English2, Speed, Centre, KnobCount };

struct Controls {
  std::array<int, KnobCount> knobs{180, 460, 453, 820, 460, 453, 500, 500};
  int width = 5;
  int height = 2;
  bool revised = false;
  bool overkal = false;
};

// One 703493 output pulse in 1/256 samples, relative to the sync edges.
struct Spot {
  int x, y, width, height;
  bool enabled;
  bool active(int line) const;
  bool touches(const Spot& other, int line) const;
  int coverage(int sample) const;
};

// Master board 703490. Step once per TV line, exposing the four pulses before the summer.
// Only charges surviving a sync and the bistables need storage at a field boundary.
struct Circuit {
  int horizontal = 2800000;
  int vertical = 3080000;
  int roulette_x = 2700000;
  int roulette_y = 3000000;
  bool right = true;
  bool second = false;
  bool crowbar = false;

  void reset(bool player_two);
  std::array<Spot, 4> scan(const Card& card, const Controls& controls, int line);
  void sync(emu::StateArchive& archive);
};

} // namespace odyssey
} // namespace vitrine::cores
