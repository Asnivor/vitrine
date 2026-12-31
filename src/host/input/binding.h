// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vitrine::host {

// The host's physical input this instant, by name: keyboard keys ("Z", "Left Shift", "F5"), the
// modifier aliases "Shift"/"Ctrl"/"Alt"/"Gui" (either side), gamepad buttons and axis directions
// ("Pad1 A", "Pad1 Up", "Pad1 LStickLeft") and mouse buttons ("Mouse Left"). The frontend fills it
// from SDL; the host only ever sees names, so bindings are plain strings in config files. How far a stick is pushed is
// there besides, by axis ("Pad1 LStickX", "Pad1 DPadY"): -1 to 1, right and down above 0.
struct HostInput {
  std::unordered_set<std::string> pressed;
  std::unordered_map<std::string, float> axes;

  [[nodiscard]] bool is_pressed(const std::string& name) const { return pressed.contains(name); }
};

// Shift, Ctrl, Alt or the system key, either one's or both's.
[[nodiscard]] bool is_modifier(std::string_view name);

// What a control or hotkey is bound to, in BizHawk's grammar: alternatives separated by commas,
// chords joined with '+'. "Z, Pad1 A, Shift+X" fires on Z, on pad button A, or on Shift with X.
class Binding {
public:
  Binding() = default;
  [[nodiscard]] static Binding parse(std::string_view text);

  [[nodiscard]] bool active(const HostInput& input) const;
  // The largest alternative that is fully pressed, or nullptr if none is.
  [[nodiscard]] const std::vector<std::string>* matched(const HostInput& input) const;
  [[nodiscard]] bool empty() const { return alternatives_.empty(); }
  // Canonical text: "A, B+C".
  [[nodiscard]] std::string to_string() const;
  // The alternatives one by one, each in the same text.
  [[nodiscard]] std::vector<std::string> alternatives() const;
  // Every host name mentioned.
  [[nodiscard]] std::vector<std::string> names() const;

  // The alternatives of one device, and the same binding with those replaced (by none: `with` is empty). An analogue
  // control's binding (AxisBinding) can be taken apart in the same way.
  enum class Device { Keys, Gamepad }; // the keyboard and mouse; a gamepad's part in a chord makes it the gamepad's
  [[nodiscard]] Binding on(Device device) const;
  [[nodiscard]] Binding replaced(Device device, const Binding& with) const;

  friend bool operator==(const Binding&, const Binding&) = default;

private:
  std::vector<std::vector<std::string>> alternatives_;  // OR of ANDs
};

} // namespace vitrine::host
