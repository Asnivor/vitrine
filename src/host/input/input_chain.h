// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "host/input/binding.h"

#include <cstddef>
#include <map>
#include <optional>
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
  // Rebinds one control (empty text unbinds it). Returns false for an unknown control.
  bool set_binding(const std::string& control, const std::string& text);

  // Forces a button or axis for the next latched frame only (Lua joypad.set semantics).
  void override_button(std::size_t button, bool pressed);
  void override_axis(std::size_t axis, std::int32_t value);

  // Builds this frame's input and clears the one-frame overrides.
  const emu::InputFrame& latch(const HostInput& host);
  // Builds input from overrides only (headless: there is no physical input).
  const emu::InputFrame& latch_overrides_only();

  [[nodiscard]] const emu::InputFrame& current() const { return frame_; }

private:
  void apply_overrides();

  const emu::ControllerDefinition* def_ = nullptr;
  std::vector<Binding> button_bindings_;
  std::vector<std::optional<bool>> button_overrides_;
  std::vector<std::optional<std::int32_t>> axis_overrides_;
  emu::InputFrame frame_;
};

} // namespace vitrine::host
