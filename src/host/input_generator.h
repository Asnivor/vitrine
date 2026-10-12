// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"

#include <cstdint>
#include <vector>

namespace vitrine::host {

// Deterministic pseudo-random input for soak runs and the determinism check. Stateless: the input
// for a frame is a pure function of (seed, frame), so a replay from any frame reproduces it
// exactly. Buttons are held in runs of several frames, like a person would.
//
// Controls in the "Power" category (Reset, Power...) are never pressed.
class RandomInput {
public:
  RandomInput(const emu::ControllerDefinition& def, std::uint64_t seed);

  void fill(emu::InputFrame& input, std::uint64_t frame) const;

private:
  struct Axis {
    std::size_t index;
    std::int32_t min;
    std::int32_t max;
  };

  std::uint64_t seed_;
  std::vector<std::size_t> buttons_;
  std::vector<Axis> axes_;
};

} // namespace vitrine::host
