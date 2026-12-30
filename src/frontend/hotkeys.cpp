// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/hotkeys.h"

#include <algorithm>
#include <string>

namespace vitrine::frontend {

namespace {

constexpr std::array<HotkeyInfo, static_cast<std::size_t>(Hotkey::Count)> kHotkeys = {{
    {"menu", "Menu", "F12, Pad1 Guide"},
    {"pause", "Pause", "Pause, F9"},
    {"frame_advance", "Frame advance", "F10"},
    {"fast_forward", "Fast forward (hold)", "F8, Pad1 RT"},
    {"turbo", "Turbo (hold): unthrottled, skipping frames", "Shift+F8"},
    {"toggle_throttle", "Toggle throttle", "F3"},
    {"decrease_speed", "Decrease speed", "F1"},
    {"increase_speed", "Increase speed", "F2"},
    {"rewind", "Rewind (hold)", "F4, Pad1 LT"},
    {"toggle_rewind", "Toggle rewind (suspend or resume capture)", "Shift+F4"},
    {"save_state", "Save state to the current slot", "F5"},
    {"load_state", "Load state from the current slot", "F7"},
    {"next_slot", "Next state slot", "F6"},
    {"previous_slot", "Previous state slot", "Shift+F6"},
    {"toggle_read_only", "Movie: toggle read-only", "Shift+F9"},
    {"toggle_input_priority", "Cycle input priority (hotkeys / machine / both)", "ScrollLock"},
    {"fullscreen", "Fullscreen", "F11, Alt+Return"},
    {"debug_tools", "Debug tools (CPU, memory, trace)", "Shift+F12"},
    {"toggle_keyboard", "Show or hide the on-screen keyboard", "Shift+F10"},
    {"toggle_tape_panel", "Show or hide the tape panel", "Shift+F7"},
    {"toggle_disk_panel", "Show or hide the disk panel", "Shift+F5"},
    {"swap_ports", "Swap the joystick ports (remembered for the game)", "Shift+F1"},
    {"keyboard_joystick", "Play the joystick with the cursor keys and Right Ctrl (remembered for the game)",
     "Shift+F2"},
}};

} // namespace

const HotkeyInfo& hotkey_info(Hotkey hotkey) { return kHotkeys[static_cast<std::size_t>(hotkey)]; }

std::optional<Hotkey> find_hotkey(std::string_view id) {
  for (std::size_t i = 0; i < kHotkeys.size(); ++i) {
    if (id == kHotkeys[i].id) {
      return static_cast<Hotkey>(i);
    }
  }
  return std::nullopt;
}

void Hotkeys::resync(const host::HostInput& input) {
  for (std::size_t i = 0; i < kCount; ++i) {
    held_[i] = bindings_[i].active(input);
    pressed_[i] = false;
    released_[i] = false;
  }
}

Hotkeys::Hotkeys() {
  for (std::size_t i = 0; i < kCount; ++i) {
    bindings_[i] = host::Binding::parse(kHotkeys[i].default_binding);
  }
}

void Hotkeys::load(const host::Config& config) {
  for (std::size_t i = 0; i < kCount; ++i) {
    std::string text = config.get_string(std::string("hotkeys/") + kHotkeys[i].id, kHotkeys[i].default_binding);
    // Migration: Escape was the menu key until full-keyboard machines needed it.
    if (i == static_cast<std::size_t>(Hotkey::Menu) && text == "Escape, F12, Pad1 Guide") {
      text = kHotkeys[i].default_binding;
    }
    bindings_[i] = host::Binding::parse(text);
  }
}

std::vector<Hotkey> Hotkeys::using_name(const std::string& name) const {
  std::vector<Hotkey> out;
  for (std::size_t i = 0; i < kCount; ++i) {
    const auto names = bindings_[i].names();
    if (std::find(names.begin(), names.end(), name) != names.end()) {
      out.push_back(static_cast<Hotkey>(i));
    }
  }
  return out;
}

void Hotkeys::save(host::Config& config) const {
  for (std::size_t i = 0; i < kCount; ++i) {
    config.set_string(std::string("hotkeys/") + kHotkeys[i].id, bindings_[i].to_string());
  }
}

void Hotkeys::update(const host::HostInput& input, const std::unordered_set<std::string>* reserved) {
  std::array<const std::vector<std::string>*, kCount> matched{};
  for (std::size_t i = 0; i < kCount; ++i) {
    matched[i] = bindings_[i].matched(input);
    // The menu's button on a gamepad opens it whatever the machine is.
    const bool always = i == index(Hotkey::ToggleInputPriority) ||
                        (i == index(Hotkey::Menu) && matched[i] != nullptr && matched[i]->front().starts_with("Pad"));
    if (matched[i] != nullptr && reserved != nullptr && !always) {
      const bool machine_key = std::any_of(matched[i]->begin(), matched[i]->end(),
                                           [&](const std::string& n) { return reserved->contains(n); });
      if (machine_key) {
        matched[i] = nullptr;
      }
    }
  }
  // A chord that is a strict subset of another active hotkey's chord yields to it.
  for (std::size_t i = 0; i < kCount; ++i) {
    for (std::size_t j = 0; j < kCount && matched[i] != nullptr; ++j) {
      if (i == j || matched[j] == nullptr || matched[j]->size() <= matched[i]->size()) {
        continue;
      }
      const bool subset = std::all_of(matched[i]->begin(), matched[i]->end(), [&](const std::string& n) {
        return std::find(matched[j]->begin(), matched[j]->end(), n) != matched[j]->end();
      });
      if (subset) {
        matched[i] = nullptr;
      }
    }
  }
  for (std::size_t i = 0; i < kCount; ++i) {
    const bool now = matched[i] != nullptr;
    pressed_[i] = now && !held_[i];
    released_[i] = !now && held_[i];
    held_[i] = now;
  }
}

std::string Hotkeys::primary(Hotkey h) const {
  const std::string text = bindings_[index(h)].to_string();
  return text.substr(0, text.find(','));
}

void Hotkeys::strip_held(host::HostInput& input) const {
  for (std::size_t i = 0; i < kCount; ++i) {
    if (held_[i]) {
      for (const auto& name : bindings_[i].names()) {
        input.pressed.erase(name);
      }
    }
  }
}

} // namespace vitrine::frontend
