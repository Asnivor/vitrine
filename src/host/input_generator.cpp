// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input_generator.h"

namespace vitrine::host {

namespace {

constexpr std::uint64_t kButtonRunFrames = 8;
constexpr std::uint64_t kAxisRunFrames = 16;

std::uint64_t splitmix64(std::uint64_t x) {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

std::uint64_t mix(std::uint64_t seed, std::uint64_t control, std::uint64_t run) {
  return splitmix64(seed ^ splitmix64(control ^ splitmix64(run)));
}

} // namespace

RandomInput::RandomInput(const emu::ControllerDefinition& def, std::uint64_t seed) : seed_(seed) {
  const auto buttons = def.buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].category != "Power") {
      buttons_.push_back(i);
    }
  }
  const auto axes = def.axes();
  for (std::size_t i = 0; i < axes.size(); ++i) {
    axes_.push_back({i, axes[i].spec.min, axes[i].spec.max});
  }
}

void RandomInput::fill(emu::InputFrame& input, std::uint64_t frame) const {
  input.clear();
  for (const std::size_t b : buttons_) {
    // Each button is down for roughly a quarter of its runs.
    input.set_pressed(b, mix(seed_, b, frame / kButtonRunFrames) % 4 == 0);
  }
  for (const Axis& a : axes_) {
    const auto span = static_cast<std::uint64_t>(static_cast<std::int64_t>(a.max) - a.min) + 1;
    const auto offset = mix(seed_, 0x10000 + a.index, frame / kAxisRunFrames) % span;
    input.set_axis(a.index, static_cast<std::int32_t>(a.min + static_cast<std::int64_t>(offset)));
  }
}

} // namespace vitrine::host
