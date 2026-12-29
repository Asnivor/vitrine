// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/keyboard.h"

#include <span>

namespace vitrine::cores {

namespace {

constexpr std::uint8_t kModifier = MatrixKey::kModifier;
constexpr std::uint8_t kSticky = static_cast<std::uint8_t>(MatrixKey::kModifier | MatrixKey::kSticky);
constexpr std::uint8_t kAccent = MatrixKey::kAccent;

MatrixKey key(const char* control, const char* label, const char* shifted, int line, int bit, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = line;
  made.bit = bit;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}

// The LX387's keys in the rows of its Italian face (the article's photograph, of it). Each has its own
// contact of the encoder, whose codes are kCodes.
std::vector<MatrixRow> lx387_rows() {
  return {
      {{key("Key Backslash", "\\", "|", 7, 10, "Backslash"), key("Key 1", "1", "!", 7, 8, "1"),
        key("Key 2", "2", "\"", 7, 7, "2"), key("Key 3", "3", "#", 7, 6, "3"), key("Key 4", "4", "$", 7, 5, "4"),
        key("Key 5", "5", "%", 7, 4, "5"), key("Key 6", "6", "&", 7, 3, "6"), key("Key 7", "7", "/", 7, 2, "7"),
        key("Key 8", "8", "(", 7, 1, "8"), key("Key 9", "9", ")", 7, 0, "9"), key("Key 0", "0", "=", 3, 0, "0"),
        key("Key Apostrophe", "'", "?", 4, 1, "'"), key("Key Caret", "^", "~", 7, 9, "Left Shift+6"),
        key("Key Backspace", "BS", "", 3, 5, "Backspace", 1.6f, kModifier)}},
      {{key("Key Line Feed", "LF", "", 3, 9, "Tab", 1.6f, kModifier), key("Key Q", "Q", "", 6, 8, "Q"),
        key("Key W", "W", "", 6, 7, "W"), key("Key E", "E", "", 6, 6, "E"), key("Key R", "R", "", 6, 5, "R"),
        key("Key T", "T", "", 6, 4, "T"), key("Key Y", "Y", "", 6, 3, "Y"), key("Key U", "U", "", 6, 2, "U"),
        key("Key I", "I", "", 6, 1, "I"), key("Key O", "O", "", 6, 0, "O"), key("Key P", "P", "", 3, 2, "P"),
        key("Key Bracket Left", "[", "{", 3, 6, "["), key("Key Bracket Right", "]", "}", 3, 7, "]"),
        key("Key Return", "Return", "", 3, 8, "Return", 1.6f, kAccent)}},
      {{key("Key Shift Lock", "SHIFT\nLOCK", "", -1, 0, "Caps Lock", 1.8f, kSticky), key("Key A", "A", "", 5, 8, "A"),
        key("Key S", "S", "", 5, 7, "S"), key("Key D", "D", "", 5, 6, "D"), key("Key F", "F", "", 5, 5, "F"),
        key("Key G", "G", "", 5, 4, "G"), key("Key H", "H", "", 5, 3, "H"), key("Key J", "J", "", 5, 2, "J"),
        key("Key K", "K", "", 5, 1, "K"), key("Key L", "L", "", 5, 0, "L"),
        key("Key At", "@", "`", 3, 4, "Left Shift+2"), key("Key Plus", "+", "*", 3, 1, "Left Shift+=")}},
      {{key("Shift", "Shift", "", -1, 0, "Left Shift, Right Shift", 1.6f, kModifier),
        key("Key Less", "<", ">", 2, 5, "Left Shift+,"), key("Key Z", "Z", "", 4, 10, "Z"),
        key("Key X", "X", "", 4, 9, "X"), key("Key C", "C", "", 4, 8, "C"), key("Key V", "V", "", 4, 7, "V"),
        key("Key B", "B", "", 4, 6, "B"), key("Key N", "N", "", 4, 5, "N"), key("Key M", "M", "", 4, 4, "M"),
        key("Key Comma", ",", ";", 4, 3, ","), key("Key Period", ".", ":", 4, 2, "."),
        key("Key Minus", "-", "_", 2, 0, "-"), key("Shift", "Shift", "", -1, 0, "", 1.6f, kModifier)}},
      {{key("Ctrl", "Ctrl", "", -1, 0, "Left Ctrl, Right Ctrl", 1.3f, kModifier),
        key("Break", "BREAK", "", -1, 0, "End", 1.6f, kAccent), key("Key Space", "Space", "", 2, 8, "Space", 5.0f),
        key("Break", "BREAK", "", -1, 0, "", 1.6f, kAccent), key("Ctrl", "Ctrl", "", -1, 0, "", 1.3f, kModifier)}},
  };
}

// The LX387's codes by line and contact, from z80ne.com's table of the keyboard: plain, with Shift and with Ctrl.
constexpr devices::Kr2376::Mask kCodes{
    {{
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x2D, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x00, 0x20, 0x00, 0x00},
        {0x30, 0x2B, 0x70, 0x00, 0x40, 0x08, 0x5B, 0x5D, 0x0D, 0x0A, 0x00},
        {0x00, 0x27, 0x2E, 0x2C, 0x6D, 0x6E, 0x62, 0x76, 0x63, 0x78, 0x7A},
        {0x6C, 0x6B, 0x6A, 0x68, 0x67, 0x66, 0x64, 0x73, 0x61, 0x00, 0x00},
        {0x6F, 0x69, 0x75, 0x79, 0x74, 0x72, 0x65, 0x77, 0x71, 0x00, 0x00},
        {0x39, 0x38, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31, 0x5E, 0x5C},
    }},
    {{
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x5F, 0x00, 0x00, 0x00, 0x00, 0x3E, 0x00, 0x00, 0x20, 0x00, 0x00},
        {0x3D, 0x2A, 0x50, 0x00, 0x60, 0x08, 0x7B, 0x7D, 0x0D, 0x0A, 0x00},
        {0x00, 0x3F, 0x3A, 0x3B, 0x4D, 0x4E, 0x42, 0x56, 0x43, 0x58, 0x5A},
        {0x4C, 0x4B, 0x4A, 0x48, 0x47, 0x46, 0x44, 0x53, 0x41, 0x00, 0x00},
        {0x4F, 0x49, 0x55, 0x59, 0x54, 0x52, 0x45, 0x57, 0x51, 0x00, 0x00},
        {0x29, 0x28, 0x2F, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21, 0x7E, 0x7C},
    }},
    {{
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00},
        {0x00, 0x00, 0x10, 0x00, 0x00, 0x08, 0x1B, 0x1D, 0x0D, 0x0A, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x0D, 0x0E, 0x02, 0x16, 0x03, 0x18, 0x1A},
        {0x0C, 0x0B, 0x0A, 0x08, 0x07, 0x06, 0x04, 0x13, 0x01, 0x00, 0x00},
        {0x0F, 0x09, 0x15, 0x19, 0x14, 0x12, 0x05, 0x17, 0x11, 0x00, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1E, 0x1C},
    }},
};

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : keyboard_(controller, lx387_rows()), encoder_(kCodes) {
  shift_index_ = keyboard_.key_index("Shift");
  shift_lock_index_ = keyboard_.key_index("Key Shift Lock");
  ctrl_index_ = keyboard_.key_index("Ctrl");
  break_index_ = keyboard_.key_index("Break");
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(lx387_rows()); }

void Keyboard::reset() {
  encoder_.reset();
  shift_lock_ = false;
  shift_lock_held_ = false;
  break_edge_ = false;
  shift_down_ = false;
  ctrl_down_ = false;
  break_down_ = false;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keyboard_.sample(input);
  shift_down_ = keyboard_.pressed(shift_index_);
  const bool lock = keyboard_.pressed(shift_lock_index_);
  if (lock && !shift_lock_held_) {
    shift_lock_ = !shift_lock_;
  }
  shift_lock_held_ = lock;
  ctrl_down_ = keyboard_.pressed(ctrl_index_);
  const bool brk = keyboard_.pressed(break_index_);
  break_edge_ = brk && !break_down_;
  break_down_ = brk;
}

void Keyboard::scan(std::int64_t now) {
  for (std::size_t line = 0; line < lines_.size(); ++line) {
    lines_[line] = keyboard_.line(line);
  }
  encoder_.scan(lines_, shift_down_ || shift_lock_, ctrl_down_, now, kStrobeGap);
}

std::uint8_t Keyboard::read(std::int64_t now) {
  scan(now);
  std::uint8_t value = encoder_.code();
  if (encoder_.strobe(now)) {
    value = static_cast<std::uint8_t>(value | 0x80);
  }
  return value;
}

std::uint8_t Keyboard::read_pio(std::int64_t now) {
  scan(now);
  std::uint8_t code = encoder_.code();
  std::uint8_t value = static_cast<std::uint8_t>(~code & 0x7F);
  if (!encoder_.strobe(now)) {
    value = static_cast<std::uint8_t>(value | 0x80);
  }
  return value;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("lx387", 1, [&] {
    archive.sync("shift_lock", shift_lock_);
    archive.sync("shift_lock_held", shift_lock_held_);
    archive.sync("shift_down", shift_down_);
    archive.sync("ctrl_down", ctrl_down_);
    archive.sync("break_down", break_down_);
    encoder_.sync_state(archive);
    // The keys the machine holds down are input, not state: they come again each frame.
    if (archive.is_reading()) {
      shift_down_ = false;
      ctrl_down_ = false;
      break_edge_ = false;
    }
  });
}

} // namespace vitrine::cores
