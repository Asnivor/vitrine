// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/config.h"
#include "host/input/binding.h"

#include <array>
#include <cstddef>
#include <optional>
#include <unordered_set>
#include <string_view>
#include <string>
#include <vector>

namespace vitrine::frontend {

enum class Hotkey : std::size_t {
  Menu,
  Pause,
  FrameAdvance,
  FastForward,
  Turbo,
  ToggleThrottle,
  DecreaseSpeed,
  IncreaseSpeed,
  Rewind,
  ToggleRewind,
  SaveState,
  LoadState,
  NextSlot,
  PreviousSlot,
  ToggleReadOnly,
  ToggleInputPriority,
  Fullscreen,
  DebugTools,
  ToggleKeyboard,
  ToggleTapePanel,
  ToggleDiskPanel,
  SwapPorts,
  KeyboardJoystick,
  Count
};

struct HotkeyInfo {
  const char* id;               // config key
  const char* label;
  const char* default_binding;  // F-keys by default: ZX/CPC need the rest of the keyboard
};

[[nodiscard]] const HotkeyInfo& hotkey_info(Hotkey hotkey);
// nullopt if no hotkey has that config id.
[[nodiscard]] std::optional<Hotkey> find_hotkey(std::string_view id);

// Host actions bound to keys, polled once per loop. A key held for an active hotkey is removed from
// what the emulated machine sees that frame (hotkeys win). When one hotkey's chord contains
// another's (Shift+F6 vs F6), only the more specific one fires.
class Hotkeys {
public:
  Hotkeys();

  void load(const host::Config& config);   // "hotkeys/<id>", default when absent
  void save(host::Config& config) const;

  // Call once per loop with the current host input. Hotkeys whose matched keys are in `reserved`
  // (keys the machine owns, under "machine first" priority) don't fire - except the priority toggle
  // itself, so the user can always switch back, and the menu's button on a gamepad.
  void update(const host::HostInput& input, const std::unordered_set<std::string>* reserved = nullptr);
  [[nodiscard]] bool pressed(Hotkey h) const { return pressed_[index(h)]; }  // went down this update
  [[nodiscard]] bool released(Hotkey h) const { return released_[index(h)]; }
  [[nodiscard]] bool held(Hotkey h) const { return held_[index(h)]; }

  [[nodiscard]] std::string binding_text(Hotkey h) const { return bindings_[index(h)].to_string(); }
  void set_binding(Hotkey h, const std::string& text) { bindings_[index(h)] = host::Binding::parse(text); }
  // Absorbs the current input without reporting edges (after a key-capture, say).
  void resync(const host::HostInput& input);

  // The first key of a hotkey's binding, for on-screen hints ("F10").
  [[nodiscard]] std::string primary(Hotkey h) const;

  // Which hotkeys use `name` (for clash warnings when rebinding).
  [[nodiscard]] std::vector<Hotkey> using_name(const std::string& name) const;

  // Removes the names used by currently-held hotkeys.
  void strip_held(host::HostInput& input) const;

private:
  static constexpr std::size_t kCount = static_cast<std::size_t>(Hotkey::Count);
  static constexpr std::size_t index(Hotkey h) { return static_cast<std::size_t>(h); }

  std::array<host::Binding, kCount> bindings_;
  std::array<bool, kCount> held_{};
  std::array<bool, kCount> pressed_{};
  std::array<bool, kCount> released_{};
};

} // namespace vitrine::frontend
