// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm5205/msm5205.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::array<int, 49> kSteps = {16,  17,  19,  21,  23,  25,   28,   31,   34,   37,  41,  45,  50,
                                        55,  60,  66,  73,  80,  88,   97,   107,  118,  130, 143, 157, 173,
                                        190, 209, 230, 253, 279, 307,  337,  371,  408,  449, 494, 544, 598,
                                        658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};
// By how much a value moves the step, without its sign.
constexpr std::array<int, 8> kStepChanges = {-1, -1, -1, -1, 2, 4, 6, 8};

} // namespace

int Msm5205::sample_clocks() const {
  constexpr std::array<int, 4> kClocks = {96, 48, 64, 0};
  return kClocks[mode_ & 3];
}

int Msm5205::sample() {
  if (reset_) {
    signal_ = 0;
    step_ = 0;
    return 0;
  }
  const bool four_bits = (mode_ & 4) != 0;
  const int value = four_bits ? data_ & 0x0F : (data_ & 0x07) << 1;
  const int step = kSteps[static_cast<std::size_t>(step_)];
  int change = step / 8;
  if ((value & 4) != 0) {
    change += step;
  }
  if ((value & 2) != 0) {
    change += step / 2;
  }
  if ((value & 1) != 0) {
    change += step / 4;
  }
  signal_ = std::clamp(signal_ + ((value & 8) != 0 ? -change : change), -2048, 2047);
  step_ = std::clamp(step_ + kStepChanges[static_cast<std::size_t>(value & 7)], 0, static_cast<int>(kSteps.size()) - 1);
  return level();
}

void Msm5205::sync_state(emu::StateArchive& archive) {
  archive.section("Msm5205", 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("data", data_);
    archive.sync("reset", reset_);
    archive.sync("signal", signal_);
    archive.sync("step", step_);
  });
}

} // namespace vitrine::devices
