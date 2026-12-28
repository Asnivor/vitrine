// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/coleco/controls.h"

#include <utility>

namespace vitrine::cores::coleco {
namespace {

constexpr int kHeld = 2 * ColecoSpinner::kCounts; // a button or a stick turns two steps in a frame

struct Cap {
  const char* controls[2];
  const char* label;
  const char* hosts[2];
};

// The two keypads, side by side as they lie in the console. Most games ask for a number before anything else.
std::vector<MatrixRow> key_rows() {
  static constexpr std::array<std::array<Cap, 3>, 4> kCaps = {{
      {{{{"P1 Keypad 1", "P2 Keypad 1"}, "1", {"1, Keypad 1, Pad1 Start", "Pad2 Start"}},
        {{"P1 Keypad 2", "P2 Keypad 2"}, "2", {"2, Keypad 2, Pad1 RB", "Pad2 RB"}},
        {{"P1 Keypad 3", "P2 Keypad 3"}, "3", {"3, Keypad 3, Pad1 RT", "Pad2 RT"}}}},
      {{{{"P1 Keypad 4", "P2 Keypad 4"}, "4", {"4, Keypad 4", ""}},
        {{"P1 Keypad 5", "P2 Keypad 5"}, "5", {"5, Keypad 5", ""}},
        {{"P1 Keypad 6", "P2 Keypad 6"}, "6", {"6, Keypad 6", ""}}}},
      {{{{"P1 Keypad 7", "P2 Keypad 7"}, "7", {"7, Keypad 7", ""}},
        {{"P1 Keypad 8", "P2 Keypad 8"}, "8", {"8, Keypad 8", ""}},
        {{"P1 Keypad 9", "P2 Keypad 9"}, "9", {"9, Keypad 9", ""}}}},
      {{{{"P1 Keypad *", "P2 Keypad *"}, "*", {"-, Keypad *, Pad1 Back", "Pad2 Back"}},
        {{"P1 Keypad 0", "P2 Keypad 0"}, "0", {"0, Keypad 0", ""}},
        {{"P1 Keypad #", "P2 Keypad #"}, "#", {"=, Keypad Enter, Pad1 LB", "Pad2 LB"}}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (std::size_t player = 0; player < 2; ++player) {
      if (player != 0) {
        row.keys.emplace_back();
      }
      for (const Cap& cap : caps) {
        MatrixKey key;
        key.control = cap.controls[player];
        key.label = cap.label;
        key.host = cap.hosts[player];
        row.keys.push_back(key);
      }
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

int held(const emu::InputFrame& input, std::size_t less, std::size_t more) {
  return (input.pressed(more) ? kHeld : 0) - (input.pressed(less) ? kHeld : 0);
}

} // namespace

Plugged plugged_by_name(std::string_view value) {
  return value == "super_action" ? Plugged::SuperAction
         : value == "driving"    ? Plugged::Driving
         : value == "roller"     ? Plugged::Roller
                                 : Plugged::Hand;
}

Controls::Controls(emu::ControllerDefinition& controller, Plugged plugged)
    : plugged_(plugged), keys_(controller, key_rows()),
      pads_{ColecoPad(controller, 1, true), ColecoPad(controller, 2, true)}, turning_([&] {
        std::array<Turning, 2> turning{};
        for (std::size_t player = 0; player < turning.size(); ++player) {
          const std::string name = "P" + std::to_string(player + 1) + " Turn ";
          turning[player] = {
              controller.add_button(name + "Left", "Turning"), controller.add_button(name + "Right", "Turning"),
              controller.add_button(name + "Up", "Turning"), controller.add_button(name + "Down", "Turning")};
        }
        return turning;
      }()),
      mouse_x_(controller.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse")),
      mouse_y_(controller.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse")),
      wheel_left_(controller.find_button("P1 Left").value()), wheel_right_(controller.find_button("P1 Right").value()) {
}

void Controls::begin_frame(const emu::InputFrame& input, std::int64_t clock, int frame_cycles) {
  for (ColecoPad& pad : pads_) {
    pad.sample(input);
  }
  if (!turning()) {
    return;
  }
  const Turning& first = turning_[0];
  int across = held(input, first.left, first.right) + static_cast<int>(input.axis(mouse_x_));
  int second = 0;
  switch (plugged_) {
  case Plugged::Driving:
    across += held(input, wheel_left_, wheel_right_);
    break;
  case Plugged::Roller:
    second = held(input, first.up, first.down) + static_cast<int>(input.axis(mouse_y_));
    break;
  default:
    second = -held(input, turning_[1].left, turning_[1].right);
    break;
  }
  spinners_[0].turn(-across); // to the right counts down, as Turbo and Slither have it
  spinners_[1].turn(second);
  // The two sockets share the interrupt, and the routine in ROM looks at both: their steps are kept apart
  constexpr int kLead = 500;
  spinners_[0].begin_frame(clock, frame_cycles, kLead);
  spinners_[1].begin_frame(clock, frame_cycles, kLead + frame_cycles / 16);
}

std::uint8_t Controls::read(std::size_t socket, bool sticks, std::int64_t clock) const {
  const std::uint8_t pad = pads_[socket].lines(sticks);
  if (plugged_ != Plugged::Driving) {
    return sticks && turning() ? spinners_[socket].on(pad, clock) : pad;
  }
  if (socket == 0) { // the pedal is the first button
    return sticks ? spinners_[0].on(static_cast<std::uint8_t>(pad | (ColecoPad::kIdle & ~ColecoPad::kButton)), clock)
                  : ColecoPad::kIdle;
  }
  // One driver holds the wheel and the other controller: what the first player's controls have beyond the wheel and the
  // pedal is on it too
  constexpr unsigned kTaken = ColecoPad::kLeft | ColecoPad::kRight | ColecoPad::kButton;
  return static_cast<std::uint8_t>(pad & (pads_[0].lines(sticks) | (sticks ? kTaken : 0u)));
}

std::map<std::string, std::string> Controls::bindings() {
  std::map<std::string, std::string> all;
  ColecoPad::bind(all);
  for (auto& [control, hosts] : MatrixKeyboard::bindings(key_rows())) {
    all[control] = hosts;
  }
  for (const char* way : {"Up", "Down", "Left", "Right"}) {
    const std::string to = way;
    all["P1 " + to] = to + ", Pad1 " + to + ", Pad1 LStick" + to;
    for (const char* player : {"1", "2"}) {
      all[std::string("P") + player + " Turn " + to] = std::string("Pad") + player + " RStick" + to;
    }
  }
  all["P1 B1"] = "Space, Pad1 A";
  all["P1 B2"] = "Left Ctrl, Pad1 B";
  all["P1 B3"] = "Z, Pad1 X";
  all["P1 B4"] = "X, Pad1 Y";
  all["P2 B3"] = "Pad2 X";
  all["P2 B4"] = "Pad2 Y";
  return all;
}

void Controls::sync_state(emu::StateArchive& archive) {
  spinners_[0].sync_state(archive, "spinner1");
  spinners_[1].sync_state(archive, "spinner2");
}

} // namespace vitrine::cores::coleco
