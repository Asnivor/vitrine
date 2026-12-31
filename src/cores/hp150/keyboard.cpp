// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Pascal Gervaix
// Derived from: MAME @ 9c3f2240e3 src/mame/hp/hp150.cpp (the keyboard processor's answers, the keys' addresses)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine, with the commands
// that scan, click and reset, from HP's Technical Reference Manual (45625-90001).

#include "cores/hp150/keyboard.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::hp150 {

namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr int kControlKey = 0x3B, kLeftShiftKey = 0x41, kRightShiftKey = 0x42, kResetKey = 0x57;
constexpr int kExtendLeftKey = 0x36, kExtendRightKey = 0x35, kCapsKey = 0x43;
constexpr std::uint8_t kReleased = 0x80;
// The click's sound is not in the manual.
constexpr int kClickHz = 2000;
constexpr int kClickMilliseconds = 2;

constexpr MatrixKey key(int address, const char* control, const char* label, const char* shifted, const char* host,
                        float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", address / 8, address % 8, host, width, look};
}
constexpr MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width, kPlain}; }

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(kResetKey, "Key Reset/Break", "RESET BREAK", "", "Pause", 1.0f, kModifier),
        key(0x3A, "Key Stop", "STOP", "", "NumLock", 1.0f, kModifier), gap(0.5f),
        key(0x3D, "Key f1", "f1", "", "F1", 1.25f, kModifier), key(0x3E, "Key f2", "f2", "", "F2", 1.25f, kModifier),
        key(0x3F, "Key f3", "f3", "", "F3", 1.25f, kModifier), key(0x38, "Key f4", "f4", "", "F4", 1.25f, kModifier),
        key(0x08, "Key Menu", "MENU", "", "F11", 1.0f, kModifier),
        key(0x0F, "Key User/System", "USER SYSTEM", "", "F12", 1.0f, kModifier),
        key(0x0E, "Key f5", "f5", "", "F5", 1.25f, kModifier), key(0x0D, "Key f6", "f6", "", "F6", 1.25f, kModifier),
        key(0x0C, "Key f7", "f7", "", "F7", 1.25f, kModifier), key(0x0B, "Key f8", "f8", "", "F8", 1.25f, kModifier),
        gap(0.25f), key(0x0A, "Key Clear Line", "CLEAR LINE", "", "F9", 1.0f, kModifier),
        key(0x09, "Key Clear Display", "CLEAR DSPLY", "", "F10", 1.0f, kModifier)}},
      {{key(0x3C, "Key `", "`", "~", "`"),
        key(0x2C, "Key 1", "1", "!", "1"),
        key(0x51, "Key 2", "2", "@", "2"),
        key(0x44, "Key 3", "3", "#", "3"),
        key(0x45, "Key 4", "4", "$", "4"),
        key(0x46, "Key 5", "5", "%", "5"),
        key(0x47, "Key 6", "6", "^", "6"),
        key(0x40, "Key 7", "7", "&", "7"),
        key(0x10, "Key 8", "8", "*", "8"),
        key(0x17, "Key 9", "9", "(", "9"),
        key(0x16, "Key 0", "0", ")", "0"),
        key(0x15, "Key -", "-", "_", "-"),
        key(0x14, "Key =", "=", "+", "="),
        key(0x13, "Key Back Space", "BACK SPACE", "", "Backspace", 1.75f, kModifier),
        key(0x12, "Key Insert Line", "INS LINE", "", "Home", 1.0f, kModifier),
        key(0x11, "Key Delete Line", "DEL LINE", "", "Right Ctrl", 1.0f, kModifier),
        key(0x67, "Key Pad *", "*", "", "Keypad *"),
        key(0x65, "Key Pad /", "/", "", "Keypad /"),
        key(0x63, "Key Pad +", "+", "", "Keypad +"),
        key(0x61, "Key Pad -", "-", "", "Keypad -")}},
      {{key(0x49, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier),
        key(0x4A, "Key Q", "Q", "", "Q"),
        key(0x4B, "Key W", "W", "", "W"),
        key(0x4C, "Key E", "E", "", "E"),
        key(0x4D, "Key R", "R", "", "R"),
        key(0x4E, "Key T", "T", "", "T"),
        key(0x4F, "Key Y", "Y", "", "Y"),
        key(0x48, "Key U", "U", "", "U"),
        key(0x18, "Key I", "I", "", "I"),
        key(0x1F, "Key O", "O", "", "O"),
        key(0x1E, "Key P", "P", "", "P"),
        key(0x1D, "Key [", "[", "{", "["),
        key(0x1C, "Key ]", "]", "}", "]"),
        key(0x1B, "Key \\", "\\", "|", "\\", 1.25f),
        key(0x1A, "Key Insert Char", "INS CHAR", "", "Insert", 1.0f, kModifier),
        key(0x19, "Key Delete Char", "DEL CHAR", "", "Delete", 1.0f, kModifier),
        key(0x5F, "Key Pad 7", "7", "", "Keypad 7"),
        key(0x5D, "Key Pad 8", "8", "", "Keypad 8"),
        key(0x5B, "Key Pad 9", "9", "", "Keypad 9"),
        key(0x59, "Key Send", "SEND", "", "Keypad =", 1.0f, kModifier)}},
      {{key(kControlKey, "Key Ctrl", "CTRL", "", "Left Ctrl", 1.75f, kShift), key(0x53, "Key A", "A", "", "A"),
        key(0x54, "Key S", "S", "", "S"), key(0x55, "Key D", "D", "", "D"), key(0x56, "Key F", "F", "", "F"),
        key(0x39, "Key G", "G", "", "G"), key(0x50, "Key H", "H", "", "H"), key(0x20, "Key J", "J", "", "J"),
        key(0x27, "Key K", "K", "", "K"), key(0x26, "Key L", "L", "", "L"), key(0x25, "Key ;", ";", ":", ";"),
        key(0x24, "Key '", "'", "\"", "'"), key(0x23, "Key Return", "RETURN", "", "Return", 2.0f, kModifier),
        key(0x21, "Key Prev", "PREV", "", "PageUp", 1.0f, kModifier),
        key(0x29, "Key Next", "NEXT", "", "PageDown", 1.0f, kModifier), key(0x5E, "Key Pad 4", "4", "", "Keypad 4"),
        key(0x5C, "Key Pad 5", "5", "", "Keypad 5"), key(0x5A, "Key Pad 6", "6", "", "Keypad 6"),
        key(0x58, "Key Pad ,", ",", "", "Keypad ,")}},
      {{key(kLeftShiftKey, "Key Left Shift", "SHIFT", "", "Left Shift", 2.25f, kShift),
        key(0x73, "Key Z", "Z", "", "Z"),
        key(0x74, "Key X", "X", "", "X"),
        key(0x75, "Key C", "C", "", "C"),
        key(0x76, "Key V", "V", "", "V"),
        key(0x77, "Key B", "B", "", "B"),
        key(0x70, "Key N", "N", "", "N"),
        key(0x28, "Key M", "M", "", "M"),
        key(0x2F, "Key ,", ",", "<", ","),
        key(0x2E, "Key .", ".", ">", "."),
        key(0x2D, "Key /", "/", "?", "/"),
        key(kRightShiftKey, "Key Right Shift", "SHIFT", "", "Right Shift", 1.75f, kShift),
        gap(0.5f),
        key(0x2A, "Key Up", "▲", "", "Up", 1.0f, kModifier),
        key(0x2B, "Key Select", "SELECT", "", "End", 1.0f, kModifier),
        gap(0.25f),
        key(0x66, "Key Pad 1", "1", "", "Keypad 1"),
        key(0x64, "Key Pad 2", "2", "", "Keypad 2"),
        key(0x62, "Key Pad 3", "3", "", "Keypad 3"),
        key(0x60, "Key Pad Enter", "ENTER", "", "Keypad Enter", 1.0f, kModifier)}},
      {{key(kCapsKey, "Key Caps", "CAPS", "", "CapsLock", 1.25f, kModifier),
        key(0x71, "Key Esc", "ESC", "DEL", "Escape, ScrollLock", 1.0f, kModifier),
        key(kExtendLeftKey, "Key Left Extend", "EXTEND CHAR", "", "Left Alt", 1.25f, kShift),
        key(0x37, "Key Space", "", "", "Space", 6.0f),
        key(kExtendRightKey, "Key Right Extend", "EXTEND CHAR", "", "Right Alt", 1.25f, kShift),
        key(0x72, "Key Print", "ENTER PRINT", "", "PrintScreen", 1.25f, kModifier), gap(0.5f),
        key(0x33, "Key Left", "◀", "", "Left", 1.0f, kModifier),
        key(0x32, "Key Down", "▼", "", "Down", 1.0f, kModifier),
        key(0x31, "Key Right", "▶", "", "Right", 1.0f, kModifier), gap(0.25f),
        key(0x6E, "Key Pad 0", "0", "", "Keypad 0", 2.0f), key(0x6A, "Key Pad .", ".", "", "Keypad .")}},
  };
}

// ---- the processor ----

void KeyboardProcessor::power_on() {
  initialise(kPowerOn);
  reset_ = false;
}

void KeyboardProcessor::initialise(Kind kind) {
  waiting_ = 0;
  idle_kind_ = kind;
  interrupt_ = false;
  scanning_ = false;
  click_ = true;
  hard_reset_ = true;
  keys_.fill(0);
  touch_row_ = touch_column_ = -1;
  repeating_ = -1;
  repeat_at_ = kNever;
  tone_ = 0;
  tone_ends_ = kNever;
}

bool KeyboardProcessor::take_reset() {
  const bool asked = reset_;
  reset_ = false;
  return asked;
}

void KeyboardProcessor::queue(std::uint8_t value, std::uint8_t kind, bool interrupts) {
  if (waiting_ < kQueue) {
    data_[waiting_] = value;
    kinds_[waiting_] = kind;
    ++waiting_;
    interrupt_ = interrupt_ || interrupts;
  }
}

std::uint8_t KeyboardProcessor::status() const {
  constexpr std::uint8_t kFull = 0x01;
  return static_cast<std::uint8_t>((waiting_ != 0 ? kinds_[0] : idle_kind_) << 4 | (waiting_ != 0 ? kFull : 0));
}

std::uint8_t KeyboardProcessor::read_data() {
  const std::uint8_t value = data_[0];
  if (waiting_ != 0) {
    std::copy(data_.begin() + 1, data_.end(), data_.begin());
    std::copy(kinds_.begin() + 1, kinds_.end(), kinds_.begin());
    --waiting_;
  }
  interrupt_ = interrupt_ && waiting_ != 0;
  return value;
}

void KeyboardProcessor::command(std::uint8_t value, std::int64_t now) {
  constexpr int kBellMilliseconds = 100;
  if ((value & 0xF0) == 0x30) { // the bell: the manual gives 290 Hz for 30 and 1.7 kHz for 3F
    sound(290 + (value & 0x0F) * 94, kBellMilliseconds, now);
    return;
  }
  switch (value) {
  case 0x08:
    tone_ = 0;
    tone_ends_ = kNever;
    break;
  case 0x10: // let the interrupt go, until there is another byte
    interrupt_ = waiting_ != 0;
    break;
  case 0x20:
    initialise(kInitialised);
    reset_ = true;
    break;
  case 0x21: // the keyboard's identity, whose status is not 0 if the touch screen works
    queue(0x7F, kPowerOn, true);
    break;
  case 0x22:
  case 0x23:
    click_ = (value & 1) != 0;
    break;
  case 0x24:
    scanning_ = true;
    break;
  case 0x25:
    initialise(kInitialised);
    break;
  case 0x26:
    queue(0xF9, kPowerOn, false); // its own test: passed
    break;
  case 0x28:
    repeating_ = -1;
    repeat_at_ = kNever;
    break;
  case 0x2A:
  case 0x2B:
    hard_reset_ = (value & 1) != 0;
    break;
  case 0x40:
    if (click_) {
      sound(kClickHz, kClickMilliseconds, now);
    }
    break;
  case 0x60: // the beams that were blocked at the start: none
    queue(0xFF, kPowerOn, false);
    queue(0xFF, kPowerOn, false);
    break;
  default:
    break;
  }
}

void KeyboardProcessor::sound(int hz, int milliseconds, std::int64_t now) {
  tone_ = hz;
  tone_ends_ = after(now, milliseconds);
}

void KeyboardProcessor::set_keys(const Lines& keys, std::int64_t now) {
  if (!scanning_) {
    return;
  }
  const auto down = [&](int address) {
    return (keys[static_cast<std::size_t>(address / 8)] >> (address % 8) & 1) != 0;
  };
  if (hard_reset_ && down(kResetKey) && down(kControlKey) && (down(kLeftShiftKey) || down(kRightShiftKey))) {
    initialise(kInitialised);
    reset_ = true;
    return;
  }
  for (std::size_t line = 0; line < kKeyLines; ++line) {
    for (int bit = 0; bit < 8; ++bit) {
      const auto mask = static_cast<std::uint8_t>(1 << bit);
      if (((keys[line] ^ keys_[line]) & mask) == 0) {
        continue;
      }
      if (waiting_ >= kQueue) {
        return; // no room: the key is told of when there is
      }
      keys_[line] ^= mask;
      key(static_cast<int>(line) * 8 + bit, (keys[line] & mask) != 0, now);
    }
  }
}

// The key pressed last repeats, until it is let go or another comes.
void KeyboardProcessor::key(int address, bool down, std::int64_t now) {
  constexpr int kFirstRepeat = 500;
  queue(static_cast<std::uint8_t>(address | (down ? 0 : kReleased)), kKey, true);
  if (down) {
    repeating_ = address;
    repeat_at_ = after(now, kFirstRepeat);
    if (click_) {
      sound(kClickHz, kClickMilliseconds, now);
    }
  } else if (address == repeating_) {
    repeating_ = -1;
    repeat_at_ = kNever;
  }
}

void KeyboardProcessor::set_touch(int row, int column) {
  if (!scanning_ || (row == touch_row_ && column == touch_column_) || waiting_ + 2 > static_cast<int>(kQueue)) {
    return;
  }
  touch_row_ = row;
  touch_column_ = column;
  if (row < 0) {
    queue(0, kTouchEnd, true);
  } else {
    queue(static_cast<std::uint8_t>(row), kTouchRow, true);
    queue(static_cast<std::uint8_t>(column), kTouchColumn, true);
  }
}

void KeyboardProcessor::run_to(std::int64_t now) {
  constexpr int kRepeat = 100;
  if (now >= tone_ends_) {
    tone_ = 0;
    tone_ends_ = kNever;
  }
  if (now >= repeat_at_) {
    queue(static_cast<std::uint8_t>(repeating_), kKey, true);
    repeat_at_ = after(repeat_at_, kRepeat);
  }
}

std::int64_t KeyboardProcessor::next_event() const { return std::min(tone_ends_, repeat_at_); }

void KeyboardProcessor::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard_processor", 1, [&] {
    archive.sync_array("data", std::span(data_));
    archive.sync_array("kinds", std::span(kinds_));
    archive.sync("waiting", waiting_);
    archive.sync("idle_kind", idle_kind_);
    archive.sync("interrupt", interrupt_);
    archive.sync("scanning", scanning_);
    archive.sync("click", click_);
    archive.sync("hard_reset", hard_reset_);
    archive.sync("reset", reset_);
    archive.sync_array("keys", std::span(keys_));
    archive.sync("touch_row", touch_row_);
    archive.sync("touch_column", touch_column_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync("tone", tone_);
    archive.sync("tone_ends", tone_ends_);
    waiting_ = std::min(waiting_, static_cast<std::uint8_t>(kQueue));
  });
}

} // namespace vitrine::cores::hp150
