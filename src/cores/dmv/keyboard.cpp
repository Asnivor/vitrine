// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ncr/dmv.cpp, dmv_keyb.cpp (BSD-3-Clause, copyright-holders Sandro Ronco): the key
//               matrix and how the two 8741s' pins are wired

#include "cores/dmv/keyboard.h"

#include <span>
#include <utility>

namespace vitrine::cores::dmv {

namespace {

constexpr std::uint8_t kModifier = MatrixKey::kModifier; // the function keys, darker
constexpr std::uint8_t kAccent = MatrixKey::kAccent;     // the keys around the letters, of the case's colour
constexpr std::uint8_t kShift = MatrixKey::kSticky;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// The rows are those of a photograph of the keyboard (Wikimedia Commons,
// NCR-Decision-Mate-V--Museum-Enter-6094763.jpg): fifteen function keys over the typewriter's keys and five over the
// numeric pad, whose top row moves the cursor. The contacts are those of MAME's table.
std::vector<MatrixRow> make_rows() {
  constexpr float kPadGap = 0.5f;
  std::vector<MatrixRow> rows(6);
  rows[0].keys = {
      {"Key F1", "F1", "", "", 1, 7, "F1", 1.0f, kModifier},
      {"Key F2", "F2", "", "", 5, 7, "F2", 1.0f, kModifier},
      {"Key F3", "F3", "", "", 4, 7, "F3", 1.0f, kModifier},
      {"Key F4", "F4", "", "", 2, 7, "F4", 1.0f, kModifier},
      {"Key F5", "F5", "", "", 0, 7, "F5", 1.0f, kModifier},
      {"Key F6", "F6", "", "", 3, 7, "F6", 1.0f, kModifier},
      {"Key F7", "F7", "", "", 8, 7, "F7", 1.0f, kModifier},
      {"Key F8", "F8", "", "", 10, 7, "F8", 1.0f, kModifier},
      {"Key F9", "F9", "", "", 12, 7, "F9", 1.0f, kModifier},
      {"Key F10", "F10", "", "", 6, 7, "F10", 1.0f, kModifier},
      {"Key F11", "F11", "", "", 9, 7, "F11", 1.0f, kModifier},
      {"Key F12", "F12", "", "", 11, 7, "F12", 1.0f, kModifier},
      {"Key F13", "F13", "", "", 7, 7, "Left Alt+3", 1.0f, kModifier},
      {"Key F14", "F14", "", "", 7, 0, "Left Alt+4", 1.0f, kModifier},
      {"Key F15", "F15", "", "", 11, 0, "Left Alt+5", 1.0f, kModifier},
      gap(kPadGap),
      {"Key F16", "F16", "", "", 9, 0, "Left Alt+6", 1.0f, kModifier},
      {"Key F17", "F17", "", "", 11, 3, "Left Alt+7", 1.0f, kModifier},
      {"Key F18", "F18", "", "", 9, 3, "Left Alt+8", 1.0f, kModifier},
      {"Key F19", "F19", "", "", 10, 3, "Left Alt+9", 1.0f, kModifier},
      {"Key F20", "F20", "", "", 12, 3, "Left Alt+0", 1.0f, kModifier},
  };
  rows[1].keys = {
      {"Key Esc", "ESC", "", "", 1, 6, "Escape", 1.0f, kAccent},
      {"Key 1", "1", "!", "", 5, 6, "1"},
      {"Key 2", "2", "@", "", 4, 6, "2"},
      {"Key 3", "3", "#", "", 2, 6, "3"},
      {"Key 4", "4", "$", "", 0, 6, "4"},
      {"Key 5", "5", "%", "", 3, 6, "5"},
      {"Key 6", "6", "^", "", 8, 6, "6"},
      {"Key 7", "7", "&", "", 10, 6, "7"},
      {"Key 8", "8", "*", "", 12, 6, "8"},
      {"Key 9", "9", "(", "", 6, 6, "9"},
      {"Key 0", "0", ")", "", 9, 6, "0"},
      {"Key Minus", "-", "_", "", 11, 6, "-"},
      {"Key Equals", "=", "+", "", 7, 6, "="},
      {"Key Backspace", "\xE2\x8C\xAB", "", "", 6, 0, "Backspace", 1.0f, kAccent},
      {"Key Tab", "TAB", "", "", 10, 0, "Tab", 1.0f, kAccent},
      gap(kPadGap),
      {"Key Home", "\xE2\x86\x96", "", "", 12, 0, "Home", 1.0f, kAccent},
      {"Key Left", "\xE2\x86\x90", "", "", 11, 4, "Left", 1.0f, kAccent},
      {"Key Down", "\xE2\x86\x93", "", "", 9, 4, "Down", 1.0f, kAccent},
      {"Key Up", "\xE2\x86\x91", "", "", 10, 4, "Up", 1.0f, kAccent},
      {"Key Right", "\xE2\x86\x92", "", "", 12, 4, "Right", 1.0f, kAccent},
  };
  rows[2].keys = {
      {"Key Left Ctrl", "CONTROL", "", "", 1, 5, "Left Ctrl", 1.5f, kShift | kAccent},
      {"Key Q", "Q", "", "", 5, 5, "Q"},
      {"Key W", "W", "", "", 4, 5, "W"},
      {"Key E", "E", "", "", 2, 5, "E"},
      {"Key R", "R", "", "", 0, 5, "R"},
      {"Key T", "T", "", "", 3, 5, "T"},
      {"Key Y", "Y", "", "", 8, 5, "Y"},
      {"Key U", "U", "", "", 10, 5, "U"},
      {"Key I", "I", "", "", 12, 5, "I"},
      {"Key O", "O", "", "", 6, 5, "O"},
      {"Key P", "P", "", "", 9, 5, "P"},
      {"Key Left Bracket", "[", "{", "", 11, 5, "["},
      {"Key Right Bracket", "]", "}", "", 7, 5, "]"},
      {"Key Right Ctrl", "CONTROL", "", "", 0, 0, "Right Ctrl", 1.5f, kShift | kAccent},
      gap(kPadGap),
      {"Key Clr", "CLR", "", "", 2, 0, "Delete", 1.0f, kAccent},
      {"Key Pad 7", "7", "", "", 0, 3, "Keypad 7"},
      {"Key Pad 8", "8", "", "", 2, 3, "Keypad 8"},
      {"Key Pad 9", "9", "", "", 0, 4, "Keypad 9"},
      {"Key Pad Divide", "/", "", "", 2, 4, "Keypad /", 1.0f, kAccent},
  };
  rows[3].keys = {
      {"Key Caps Lock", "\xE2\x87\xA9", "", "", 1, 1, "CapsLock", 1.75f, kAccent},
      {"Key A", "A", "", "", 5, 1, "A"},
      {"Key S", "S", "", "", 4, 1, "S"},
      {"Key D", "D", "", "", 2, 1, "D"},
      {"Key F", "F", "", "", 0, 1, "F"},
      {"Key G", "G", "", "", 3, 1, "G"},
      {"Key H", "H", "", "", 8, 1, "H"},
      {"Key J", "J", "", "", 10, 1, "J"},
      {"Key K", "K", "", "", 12, 1, "K"},
      {"Key L", "L", "", "", 6, 1, "L"},
      {"Key Semicolon", ";", ":", "", 9, 1, ";"},
      {"Key Apostrophe", "'", "\"", "", 11, 1, "'"},
      {"Key Grave", "`", "~", "", 7, 1, "`"},
      {"Key Return", "\xE2\x86\xB5", "", "", 7, 2, "Return", 1.25f, kAccent},
      gap(kPadGap),
      {"Key Pad Minus", "-", "", "", 8, 0, "Keypad -", 1.0f, kAccent},
      {"Key Pad 4", "4", "", "", 3, 3, "Keypad 4"},
      {"Key Pad 5", "5", "", "", 8, 3, "Keypad 5"},
      {"Key Pad 6", "6", "", "", 3, 4, "Keypad 6"},
      {"Key Pad Multiply", "*", "", "", 8, 4, "Keypad *", 1.0f, kAccent},
  };
  rows[4].keys = {
      {"Key Left Shift", "\xE2\x87\xA7", "", "", 4, 0, "Left Shift", 1.25f, kShift | kAccent},
      {"Key Backslash", "\\", "|", "", 1, 2, "\\"},
      {"Key Z", "Z", "", "", 5, 2, "Z"},
      {"Key X", "X", "", "", 4, 2, "X"},
      {"Key C", "C", "", "", 2, 2, "C"},
      {"Key V", "V", "", "", 0, 2, "V"},
      {"Key B", "B", "", "", 3, 2, "B"},
      {"Key N", "N", "", "", 8, 2, "N"},
      {"Key M", "M", "", "", 10, 2, "M"},
      {"Key Comma", ",", "<", "", 12, 2, ","},
      {"Key Period", ".", ">", "", 6, 2, "."},
      {"Key Slash", "/", "?", "", 9, 2, "/"},
      {"Key Right Shift", "\xE2\x87\xA7", "", "", 11, 2, "Right Shift", 1.5f, kShift | kAccent},
      gap(1.25f),
      gap(kPadGap),
      {"Key Pad Plus", "+", "", "", 5, 0, "Keypad +", 1.0f, kAccent},
      {"Key Pad 1", "1", "", "", 4, 3, "Keypad 1"},
      {"Key Pad 2", "2", "", "", 5, 3, "Keypad 2"},
      {"Key Pad 3", "3", "", "", 5, 4, "Keypad 3"},
      {"Key Pad Enter", "\xE2\x86\xB5", "", "", 4, 4, "Keypad Enter", 1.0f, kAccent},
  };
  rows[5].indent = 3.25f;
  rows[5].keys = {
      {"Key Space", "", "", "", 3, 0, "Space", 8.0f},
      gap(3.75f),
      gap(kPadGap),
      {"Key Pad 0", "0", "", "", 1, 0, "Keypad 0", 2.0f},
      {"Key Pad 00", "00", "", "", 1, 3, "Numlock"},
      {"Key Pad Period", ".", "", "", 1, 4, "Keypad ."},
  };
  return rows;
}

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = make_rows();
  return kRows;
}

Keyboard::Keyboard(std::vector<std::uint8_t> controller_rom, std::vector<std::uint8_t> keyboard_rom)
    : controller_rom_(std::move(controller_rom)), keyboard_rom_(std::move(keyboard_rom)),
      controller_(ControllerWiring{this}, controller_rom_, 64, devices::Mcs48<ControllerWiring>::Variant::Upi41),
      keys_(KeysWiring{this}, keyboard_rom_, 64, devices::Mcs48<KeysWiring>::Variant::Upi41) {}

void Keyboard::reset(std::int64_t time) {
  started_ = false;
  controller_time_ = time;
  keys_time_ = time;
  line_ = 0;
  data_ = true;
  keys_poll_ = true;
  poll_ = false;
  keys_.reset();
  started_ = true;
  controller_.reset(); // its ports go high, and "poll" with them
}

void Keyboard::run_to(std::int64_t time) {
  while (controller_time_ < time || keys_time_ < time) {
    if (controller_time_ <= keys_time_) {
      controller_time_ += controller_.step() * kCyclesPerMachineCycle;
    } else {
      keys_time_ += keys_.step() * kCyclesPerMachineCycle;
    }
  }
}

// The wire reads low on the main board when the keyboard pulls it low and "poll" doesn't hold the receiver off. The
// other pins read low, as MAME has them.
std::uint8_t Keyboard::controller_port1_pins() const { return data_ && !poll_ ? std::uint8_t{0} : std::uint8_t{1}; }

std::uint8_t Keyboard::keys_port2_pins() const {
  return static_cast<std::uint8_t>((data_ || keys_poll_ ? 0x80 : 0x00) | line_);
}

void Keyboard::controller_port_out(int port, std::uint8_t value) {
  if (port == 1) {
    poll_ = (value & 0x02) != 0;
    const bool keys_poll = !poll_;
    // The keyboard's chip has the wire on its write strobe: a fall is a byte from a host, and its interrupt.
    if (keys_poll_ && !keys_poll && started_) {
      keys_.host_write(false, 0);
    }
    keys_poll_ = keys_poll;
    return;
  }
  const bool speaker_changed = ((controller_port2_ ^ value) & 0x01) != 0;
  controller_port2_ = value;
  if (speaker_changed && speaker_listener_ != nullptr) {
    speaker_listener_(speaker_context_, (value & 0x01) != 0, controller_time_);
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("controller_time", controller_time_);
    archive.sync("keys_time", keys_time_);
    archive.sync("poll", poll_);
    archive.sync("keys_poll", keys_poll_);
    archive.sync("data", data_);
    archive.sync("line", line_);
    archive.sync("controller_port2", controller_port2_);
    archive.sync_array("matrix", std::span(matrix_));
    archive.section("controller", 1, [&] { controller_.sync_state(archive); });
    archive.section("keys", 1, [&] { keys_.sync_state(archive); });
  });
}

} // namespace vitrine::cores::dmv
