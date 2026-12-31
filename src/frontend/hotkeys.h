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

// Who gets a key that is both a hotkey and a control of the machine (BizHawk's key priority). Each machine has its own.
enum class KeyPriority { Vitrine, Machine, Both };

[[nodiscard]] const char* to_string(KeyPriority priority); // as the configuration has it
[[nodiscard]] const char* label(KeyPriority priority);     // as the user sees it
[[nodiscard]] KeyPriority key_priority(std::string_view text); // Vitrine if it is none
[[nodiscard]] KeyPriority next(KeyPriority priority);

// Shift, Ctrl, Alt or the system key, either one's or both's.
[[nodiscard]] bool is_modifier(std::string_view name);

struct HotkeyInfo {
  const char* id;               // config key
  const char* label;
  const char* default_binding;  // F-keys by default: ZX/CPC need the rest of the keyboard
};

[[nodiscard]] const HotkeyInfo& hotkey_info(Hotkey hotkey);
// nullopt if no hotkey has that config id.
[[nodiscard]] std::optional<Hotkey> find_hotkey(std::string_view id);

// Host actions bound to keys, polled once per loop. When one hotkey's chord contains
// another's (Shift+F6 vs F6), only the more specific one fires.
class Hotkeys {
public:
  Hotkeys();

  void load(const host::Config& config);   // "hotkeys/<id>", default when absent
  void save(host::Config& config) const;

  // Call once per loop with the current host input. machine_keys: the names that the machine's controls use. With the
  // machine first, a hotkey on one of them doesn't fire, except the priority's own, so the user can always switch
  // back, and the menu's button on a gamepad. A gamepad has too few buttons to share: those are always the machine's.
  void update(const host::HostInput& input, const std::unordered_set<std::string>& machine_keys = {},
              KeyPriority priority = KeyPriority::Vitrine);
  // The key that went down this update and that both a hotkey and the machine want. Empty: none.
  [[nodiscard]] const std::string& clash() const { return clash_; }
  [[nodiscard]] bool pressed(Hotkey h) const { return pressed_[index(h)]; }  // went down this update
  [[nodiscard]] bool released(Hotkey h) const { return released_[index(h)]; }
  [[nodiscard]] bool held(Hotkey h) const { return held_[index(h)]; }

  [[nodiscard]] std::string binding_text(Hotkey h) const { return bindings_[index(h)].to_string(); }
  void set_binding(Hotkey h, const std::string& text) { bindings_[index(h)] = host::Binding::parse(text); }
  void restore_default(Hotkey h) { set_binding(h, hotkey_info(h).default_binding); }
  // Absorbs the current input without reporting edges (after a key-capture, say).
  void resync(const host::HostInput& input);

  // The first key of a hotkey's binding, for on-screen hints ("F10").
  [[nodiscard]] std::string primary(Hotkey h) const;

  // Which hotkeys use `name` (for clash warnings when rebinding).
  [[nodiscard]] std::vector<Hotkey> using_name(const std::string& name) const;

  // Removes the keys that hold the current hotkeys down, so that the machine doesn't see them. A chord's modifiers stay:
  // the machine has seen Shift go down before the hotkey's other key.
  void strip_held(host::HostInput& input) const;

private:
  static constexpr std::size_t kCount = static_cast<std::size_t>(Hotkey::Count);
  static constexpr std::size_t index(Hotkey h) { return static_cast<std::size_t>(h); }

  std::array<host::Binding, kCount> bindings_;
  std::array<bool, kCount> held_{};
  std::array<bool, kCount> pressed_{};
  std::array<bool, kCount> released_{};
  std::unordered_set<std::string> clashing_; // the keys held that both want
  std::string clash_;
};

} // namespace vitrine::frontend
