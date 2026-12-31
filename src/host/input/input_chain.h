// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "host/input/analogue.h"
#include "host/input/binding.h"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace vitrine::host {

// Turns host input into the InputFrame a core receives, through BizHawk's adapter chain (plan §11):
//
//   host input -> bindings -> overrides (scripts / remote, one frame) -> [movie, phase 4] -> core
//
// The movie stage is last, so a playing movie outranks everything else, as in BizHawk.
class InputChain {
public:
  InputChain() = default;
  explicit InputChain(const emu::ControllerDefinition& def);

  // control name -> binding text. Unknown control names are ignored (a stale config entry, say).
  void set_bindings(const std::map<std::string, std::string>& bindings);
  // Every control, "" for an unbound one (so "unbound" survives a save/load over core defaults).
  [[nodiscard]] std::map<std::string, std::string> bindings() const;
  // Every host input name bound to some control (for hotkey/machine priority).
  [[nodiscard]] std::unordered_set<std::string> bound_names() const;
  // The host's gamepads (1 is Pad1) that play this player's controls ("P2 ..." for player 1, who is counted from 0).
  // Controls that name no player are the first one's. The swapped ports count.
  [[nodiscard]] std::set<int> pads_of(std::size_t player) const;
  // Rebinds one control (empty text unbinds it). Returns false for an unknown control.
  bool set_binding(const std::string& control, const std::string& text);

  // Forces a button or axis for the next latched frame only (Lua joypad.set semantics).
  void override_button(std::size_t button, bool pressed);
  void override_axis(std::size_t axis, std::int32_t value);
  // Whether a stick bound to this control is off its middle.
  [[nodiscard]] bool axis_pushed(std::size_t axis, const HostInput& host) const;

  // Builds this frame's input and clears the one-frame overrides.
  const emu::InputFrame& latch(const HostInput& host);
  // Builds input from overrides only (headless: there is no physical input).
  const emu::InputFrame& latch_overrides_only();

  [[nodiscard]] const emu::InputFrame& current() const { return frame_; }

  // The joystick ports swapped (as moving the plug): each "P1 ..." control the physical input drives becomes the
  // matching "P2 ..." one and back, for a machine whose games disagree on the port they read (the C64's). Only the
  // bindings stage: a script's or the remote's overrides, and a movie, name the ports as the machine sees them.
  [[nodiscard]] bool can_swap_ports() const { return !port_pairs_.empty(); }
  void set_ports_swapped(bool on) { ports_swapped_ = on && can_swap_ports(); }
  [[nodiscard]] bool ports_swapped() const { return ports_swapped_; }

  // While these are given (host::keyboard_joystick()), their host keys play the joystick and nothing else: the
  // machine's own keys that are bound to them stay up. Empty: off. Only the bindings stage, as for the swapped ports.
  void set_keyboard_joystick(const std::map<std::string, std::string>& bindings);
  [[nodiscard]] bool keyboard_joystick() const { return !joystick_buttons_.empty() || !joystick_axes_.empty(); }

private:
  void apply_overrides();
  void apply_bindings(const HostInput& host);

  const emu::ControllerDefinition* def_ = nullptr;
  std::vector<Binding> button_bindings_;
  std::vector<AxisBinding> axis_bindings_;
  std::vector<std::optional<bool>> button_overrides_;
  std::vector<std::optional<std::int32_t>> axis_overrides_;
  emu::InputFrame frame_;
  std::vector<std::pair<std::size_t, std::size_t>> port_pairs_;  // ("P1 x", "P2 x") buttons
  std::vector<std::pair<std::size_t, std::size_t>> axis_pairs_;  // and axes
  bool ports_swapped_ = false;
  std::vector<std::pair<std::size_t, Binding>> joystick_buttons_; // the keyboard joystick's controls
  std::vector<std::pair<std::size_t, AxisBinding>> joystick_axes_;
  std::vector<std::string> joystick_names_; // and the host keys that they take
  std::vector<std::string> chord_keys_;     // held in a chord now (kept for its memory)
};

} // namespace vitrine::host
