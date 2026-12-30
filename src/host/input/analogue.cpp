// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/analogue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace vitrine::host {

namespace {

// A stick at rest is a little off its middle, and pushed into a corner it doesn't reach either end.
constexpr float kPlay = 0.12f;
constexpr float kEnd = 0.92f;

constexpr std::string_view kTo = " to "; // between the two keys of a pair

std::string one_name(std::string_view text) { // as the frontend spells it
  const auto names = Binding::parse(text).names();
  return names.size() == 1 ? names.front() : std::string();
}

} // namespace

AxisBinding AxisBinding::parse(std::string_view text) {
  AxisBinding out;
  for (auto name : Binding::parse(text).names()) {
    if (const auto to = name.find(kTo); to != std::string::npos) {
      Part keys{one_name(std::string_view(name).substr(0, to)), false,
                one_name(std::string_view(name).substr(to + kTo.size()))};
      if (!keys.name.empty() && !keys.high.empty()) {
        out.parts_.push_back(std::move(keys));
      }
      continue;
    }
    const bool reversed = name.starts_with('-');
    if (reversed) {
      name.erase(0, 1);
    }
    if (!name.empty()) {
      out.parts_.push_back({std::move(name), reversed, {}});
    }
  }
  return out;
}

float AxisBinding::value(const HostInput& input) const {
  float furthest = 0.0f;
  for (const auto& part : parts_) {
    if (!part.high.empty()) {
      const int keys = (input.is_pressed(part.high) ? 1 : 0) - (input.is_pressed(part.name) ? 1 : 0);
      if (keys != 0) {
        furthest = static_cast<float>(keys);
      }
      continue;
    }
    const auto at = input.axes.find(part.name);
    if (at != input.axes.end() && std::abs(at->second) > std::abs(furthest)) {
      furthest = part.reversed ? -at->second : at->second;
    }
  }
  const float size = std::clamp((std::abs(furthest) - kPlay) / (kEnd - kPlay), 0.0f, 1.0f);
  return furthest < 0.0f ? -size : size;
}

std::string AxisBinding::to_string() const {
  std::string out;
  for (const auto& part : parts_) {
    out += (out.empty() ? "" : ", ") + std::string(part.reversed ? "-" : "") + part.name +
           (part.high.empty() ? "" : std::string(kTo) + part.high);
  }
  return out;
}

std::vector<std::string> AxisBinding::names() const {
  std::vector<std::string> out;
  for (const auto& part : parts_) {
    out.push_back(part.name);
    if (!part.high.empty()) {
      out.push_back(part.high);
    }
  }
  return out;
}

std::int32_t axis_position(const emu::AxisSpec& spec, float value) {
  const auto room = static_cast<float>(value < 0.0f ? spec.neutral - spec.min : spec.max - spec.neutral);
  return std::clamp(spec.neutral + static_cast<std::int32_t>(std::lround(value * room)), spec.min, spec.max);
}

bool has_direction_buttons(const emu::ControllerDefinition& controls, const std::string& prefix) {
  return controls.find_button(prefix + "Left").has_value() || controls.find_button(prefix + "Up").has_value();
}

bool points_at_picture(const std::string& axis) {
  constexpr std::array<std::string_view, 4> kPointers = {"Pen ", "Gun ", "Phazer ", "Touch "};
  return std::ranges::any_of(kPointers, [&](std::string_view p) { return axis.find(p) != std::string::npos; });
}

std::vector<PointerAxis> pointer_axes(const emu::ControllerDefinition& controls) {
  std::vector<PointerAxis> out;
  int first = 0; // the first player with a control of this kind has the pointer
  const auto axes = controls.axes();
  for (std::size_t i = 0; i < axes.size(); ++i) {
    const auto& name = axes[i].name;
    const bool paddles = name.ends_with(" Paddle A") || name.ends_with(" Paddle B");
    const bool x = name.ends_with(" X") || name.ends_with(" Paddle A");
    if (axes[i].category == "Mouse" || (!x && !name.ends_with(" Y") && !paddles)) {
      continue;
    }
    if (!points_at_picture(name)) {
      const int player = emu::player_number(name);
      const std::string prefix = name.substr(0, name.find(' ') + 1);
      if (player == 0 || (first != 0 && player != first) ||
          (name.find("Paddle") == std::string::npos && has_direction_buttons(controls, prefix))) {
        continue;
      }
      first = player;
    }
    out.push_back({i, x});
  }
  return out;
}

} // namespace vitrine::host
