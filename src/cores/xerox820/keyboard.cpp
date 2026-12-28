// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/xerox/x820kb.cpp, x820kb.h (BSD-3-Clause, copyright-holders Curt Coder)

#include "cores/xerox820/keyboard.h"

#include <utility>

namespace vitrine::cores::xerox820 {

namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr int kRamBytes = 64;
constexpr std::int64_t kCrystal = 6'000'000;
constexpr std::int64_t kClocksPerCycle = 15;
constexpr std::int64_t kScale = 1000;

constexpr std::uint8_t kColumn = 0x0F; // port 1
constexpr std::uint8_t kStrobe = 0x10;
constexpr std::uint8_t kModifierColumn = 15;
constexpr std::uint8_t kLockBit = 0x01;

constexpr std::uint8_t kGreeting = 0x9E;
constexpr int kGreetingsPerSecond = 2; // half a second after power-on

constexpr MatrixKey gap(float width) {
  MatrixKey key;
  key.width = width;
  return key;
}

} // namespace

const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Help", "HELP", "", "", 6, 7, "Home", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 6, 6, "1"},
        {"Key 2", "2", "@", "", 6, 5, "2"},
        {"Key 3", "3", "#", "", 6, 4, "3"},
        {"Key 4", "4", "$", "", 6, 3, "4"},
        {"Key 5", "5", "%", "", 6, 2, "5"},
        {"Key 6", "6", "^", "", 6, 1, "6"},
        {"Key 7", "7", "&", "", 6, 0, "7"},
        {"Key 8", "8", "*", "", 5, 0, "8"},
        {"Key 9", "9", "(", "", 5, 1, "9"},
        {"Key 0", "0", ")", "", 5, 2, "0"},
        {"Key -", "-", "_", "", 5, 3, "-"},
        {"Key =", "=", "+", "", 5, 4, "="},
        {"Key Backspace", "BACK SPACE", "", "", 5, 5, "Backspace", 1.5f, kModifier},
        {"Key Del", "DEL", "", "", 5, 6, "Delete", 1.0f, kModifier},
        gap(0.5f),
        {"Key Pad Minus", "-", "", "", 5, 7, "Keypad -"},
        {"Key Pad 7", "7", "", "", 4, 7, "Keypad 7"},
        {"Key Pad 8", "8", "", "", 4, 6, "Keypad 8"},
        {"Key Pad 9", "9", "", "", 4, 4, "Keypad 9"}}},
      {{{"Key Tab", "TAB", "", "", 7, 7, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 7, 6, "Q"},
        {"Key W", "W", "", "", 7, 5, "W"},
        {"Key E", "E", "", "", 7, 4, "E"},
        {"Key R", "R", "", "", 7, 3, "R"},
        {"Key T", "T", "", "", 7, 2, "T"},
        {"Key Y", "Y", "", "", 7, 1, "Y"},
        {"Key U", "U", "", "", 7, 0, "U"},
        {"Key I", "I", "", "", 1, 0, "I"},
        {"Key O", "O", "", "", 1, 1, "O"},
        {"Key P", "P", "", "", 1, 2, "P"},
        {"Key [", "[", "{", "", 1, 3, "["},
        {"Key ]", "]", "}", "", 1, 4, "]"},
        {"Key Esc", "ESC", "", "", 1, 5, "Escape", 2.0f, kModifier},
        gap(0.5f),
        {"Key Pad Plus", "+", "", "", 1, 6, "Keypad Plus"},
        {"Key Pad 4", "4", "", "", 1, 7, "Keypad 4"},
        {"Key Pad 5", "5", "", "", 4, 5, "Keypad 5"},
        {"Key Pad 6", "6", "", "", 4, 3, "Keypad 6"}}},
      {{{"Key Ctrl", "CTRL", "", "", 15, 2, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "", 8, 0, "A"},
        {"Key S", "S", "", "", 8, 1, "S"},
        {"Key D", "D", "", "", 8, 2, "D"},
        {"Key F", "F", "", "", 8, 3, "F"},
        {"Key G", "G", "", "", 8, 4, "G"},
        {"Key H", "H", "", "", 8, 5, "H"},
        {"Key J", "J", "", "", 8, 6, "J"},
        {"Key K", "K", "", "", 8, 7, "K"},
        {"Key L", "L", "", "", 2, 7, "L"},
        {"Key ;", ";", ":", "~", 2, 6, ";"},
        {"Key '", "'", "\"", "`", 2, 5, "'"},
        {"Key Return", "RETURN", "", "", 2, 4, "Return", 1.75f, kModifier},
        {"Key Line Feed", "LINE FEED", "", "", 2, 3, "PageDown, Keypad Enter", 1.0f, kModifier},
        gap(0.5f),
        {"Key Up", "↑", "", "", 2, 2, "Up", 1.0f, kModifier},
        {"Key Pad 1", "1", "", "", 2, 1, "Keypad 1"},
        {"Key Pad 2", "2", "", "", 2, 0, "Keypad 2"},
        {"Key Pad 3", "3", "", "", 4, 0, "Keypad 3"}}},
      {{{"Key Lock", "LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", 15, 1, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 0, 0, "Z"},
        {"Key X", "X", "", "", 0, 1, "X"},
        {"Key C", "C", "", "", 0, 2, "C"},
        {"Key V", "V", "", "", 0, 3, "V"},
        {"Key B", "B", "", "", 0, 4, "B"},
        {"Key N", "N", "", "", 0, 5, "N"},
        {"Key M", "M", "", "", 0, 6, "M"},
        {"Key ,", ",", "<", "", 0, 7, ","},
        {"Key .", ".", ">", "|", 3, 6, "."},
        {"Key /", "/", "?", "\\", 3, 5, "/"},
        {"Key Shift", "SHIFT", "", "", 15, 1, "", 2.25f, kShift},
        gap(0.5f),
        {"Key Left", "←", "", "", 3, 4, "Left", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 3, 3, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 2, "Right", 1.0f, kModifier},
        {"Key Pad 0", "0", "", "", 3, 1, "Keypad 0"},
        {"Key Pad Period", ".", "", "", 3, 0, "Keypad ."}}},
      {{{"Key Space", "", "", "", 3, 7, "Space", 8.0f}}, 3.5f},
  };
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, std::int64_t cpu_hz,
                   bool greets, Listener& listener)
    : keys_(controller, rows()), lock_(keys_.key_index("Key Lock")), rom_(std::move(rom)), greets_(greets),
      listener_(listener), cpu_hz_(cpu_hz), cycle_length_(cpu_hz * kClocksPerCycle * kScale / kCrystal),
      cpu_(Wiring{this}, rom_, kRamBytes) {}

void Keyboard::power_on(std::int64_t now) {
  bus_ = 0xFF;
  port1_ = 0xFF; // so that the reset's own high level isn't a change
  time_ = now * kScale;
  greets_at_ = greets_ ? now + cpu_hz_ / kGreetingsPerSecond : 0;
  cpu_.reset();
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const bool down = keys_.pressed(lock_);
  if (down && !lock_held_) {
    locked_ = !locked_;
  }
  lock_held_ = down;
}

void Keyboard::run_to(std::int64_t time) {
  while (time_ < time * kScale) {
    time_ += cpu_.step() * cycle_length_;
  }
  if (greets_at_ != 0 && time >= greets_at_) {
    greets_at_ = 0;
    const auto before = std::exchange(bus_, kGreeting);
    listener_.keyboard_strobe(false);
    listener_.keyboard_strobe(true);
    bus_ = before;
  }
}

std::uint8_t Keyboard::Wiring::port_in(int port) {
  if (port == 1) {
    return keyboard->port1_;
  }
  const std::uint8_t column = keyboard->port1_ & kColumn;
  auto down = static_cast<std::uint8_t>(keyboard->keys_.line(column));
  if (column == kModifierColumn && keyboard->locked_) {
    down |= kLockBit;
  }
  return static_cast<std::uint8_t>(~down);
}

void Keyboard::Wiring::port_out(int port, std::uint8_t value) {
  if (port != 1) {
    return;
  }
  const auto changed = static_cast<std::uint8_t>(keyboard->port1_ ^ value);
  keyboard->port1_ = value;
  if ((changed & kStrobe) != 0) {
    keyboard->listener_.keyboard_strobe((value & kStrobe) != 0);
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("xerox_keyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("time", time_);
    archive.sync("greets_at", greets_at_);
    archive.sync("port1", port1_);
    archive.sync("bus", bus_);
    archive.sync("locked", locked_);
    archive.sync("lock_held", lock_held_);
  });
}

} // namespace vitrine::cores::xerox820
