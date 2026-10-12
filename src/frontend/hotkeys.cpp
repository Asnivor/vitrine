// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/hotkeys.h"

#include <string>

namespace vitrine::frontend {

namespace {

constexpr std::array<HotkeyInfo, static_cast<std::size_t>(Hotkey::Count)> kHotkeys = {{
    {"menu", "Menu", "Escape, F12, Pad1 Guide"},
    {"pause", "Pause", "Pause, F9"},
    {"frame_advance", "Frame advance", "F10"},
    {"fast_forward", "Fast forward (hold)", "F8, Pad1 RT"},
    {"fullscreen", "Fullscreen", "F11, Alt+Return"},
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
    bindings_[i] =
        host::Binding::parse(config.get_string(std::string("hotkeys/") + kHotkeys[i].id, kHotkeys[i].default_binding));
  }
}

void Hotkeys::save(host::Config& config) const {
  for (std::size_t i = 0; i < kCount; ++i) {
    config.set_string(std::string("hotkeys/") + kHotkeys[i].id, bindings_[i].to_string());
  }
}

void Hotkeys::update(const host::HostInput& input) {
  for (std::size_t i = 0; i < kCount; ++i) {
    const bool now = bindings_[i].active(input);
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
