// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "host/input/binding.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// What an analogue control is bound to: host axes separated by commas, each reversed by a '-' before it. The one that
// is furthest from its middle counts: "Pad1 LStickX, Pad1 DPadX". Two keys do for an axis too, the first for left or
// up: "Keypad 4 to Keypad 6".
class AxisBinding {
public:
  AxisBinding() = default;
  [[nodiscard]] static AxisBinding parse(std::string_view text);

  // -1 to 1. 0 while every stick is at rest, for which the middle's play is left out.
  [[nodiscard]] float value(const HostInput& input) const;
  [[nodiscard]] bool empty() const { return parts_.empty(); }
  [[nodiscard]] std::string to_string() const; // canonical: "Pad1 LStickX, -Pad2 LStickX"
  [[nodiscard]] std::vector<std::string> names() const;

private:
  struct Part {
    std::string name;
    bool reversed = false;
    std::string high; // the second key of a pair, whose first is `name`; empty: an axis
  };
  std::vector<Part> parts_;
};

// A position of -1 to 1 as a control's value, with 0 at its neutral one.
[[nodiscard]] std::int32_t axis_position(const emu::AxisSpec& spec, float value);

// The controls that the host's pointer moves by where it is over the picture: light pens and guns, touch panels, the first
// player's paddles, and a first joystick that the machine has no keys for.
struct PointerAxis {
  std::size_t axis = 0;
  bool x = false;
};
[[nodiscard]] std::vector<PointerAxis> pointer_axes(const emu::ControllerDefinition& controls);

// "P1 Stick X" by "P1 Left" and "P1 Right", which put a joystick at its ends, or "P1 Knob" by "P1 Knob Left", which turn it.
[[nodiscard]] bool has_direction_buttons(const emu::ControllerDefinition& controls, const std::string& prefix);
// Light pens, guns and touch panels: where they are on the picture.
[[nodiscard]] bool points_at_picture(const std::string& axis);

} // namespace vitrine::host
