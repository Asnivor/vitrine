// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/yes/keyboard.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <span>

namespace vitrine::cores::yes {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

// The keys that send no code of their own.
constexpr int kHeldLine = 8;
constexpr int kLockLine = 9;
constexpr int kRightShift = 0;
constexpr int kLeftShift = 1;
constexpr int kControl = 2;
constexpr int kAlternate = 3;
constexpr int kScrollLock = 4;
constexpr int kNumLock = 5;
constexpr int kCapsLock = 6;

constexpr std::uint8_t kAboutModifiers = 0x80;
constexpr std::uint8_t kKind = 0x01; // what a real one sends isn't known; the BIOS only keeps it

MatrixKey wired(int line, int bit, const char* control, const char* label, const char* shifted, const char* host,
                float width, std::uint8_t look) {
  return {control, label, shifted, "", line, bit, host, width, look};
}
MatrixKey key(int scan_code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return wired(scan_code >> 4, scan_code & 15, control, label, shifted, host, width, look);
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// The British keyboard: the codes and legends of the BIOS's own table, the rows from a photograph of the machine. F1 to
// F12 are the host's own keys, so the function keys have left Alt with a digit.
std::vector<MatrixRow> rows() {
  return {
      {{key(0x57, "Key Do", "DO", "", "End", 1.0f, kAccent),
        key(0x3B, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kModifier),
        key(0x3C, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kModifier),
        key(0x3D, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kModifier),
        key(0x3E, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kModifier),
        key(0x3F, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kModifier),
        key(0x40, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kModifier),
        key(0x41, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kModifier),
        key(0x42, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kModifier),
        key(0x43, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kModifier),
        key(0x44, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kModifier),
        key(0x5E, "Key Insert", "INSERT", "", "Insert", 1.0f, kModifier),
        key(0x37, "Key Print", "PRINT SEARCH", "", "PrintScreen", 1.0f, kModifier),
        key(0x46, "Key Break", "BREAK PAUSE", "", "ScrollLock", 1.0f, kModifier),
        key(0x5F, "Key Delete", "DELETE", "", "Delete", 1.0f, kModifier), gap(0.5f),
        key(0x5B, "Key Left", "◄", "", "Left", 1.0f, kModifier), key(0x5A, "Key Up", "▲", "", "Up", 1.0f, kModifier),
        key(0x5D, "Key Right", "►", "", "Right", 1.0f, kModifier)}},
      {{key(0x01, "Key Esc", "ESC", "", "Left Alt + E", 1.0f, kModifier), key(0x02, "Key 1", "1", "!", "1"),
        key(0x03, "Key 2", "2", "\"", "2"), key(0x04, "Key 3", "3", "£", "3"), key(0x05, "Key 4", "4", "$", "4"),
        key(0x06, "Key 5", "5", "%", "5"), key(0x07, "Key 6", "6", "&", "6"), key(0x08, "Key 7", "7", "'", "7"),
        key(0x09, "Key 8", "8", "(", "8"), key(0x0A, "Key 9", "9", ")", "9"), key(0x0B, "Key 0", "0", "=", "0"),
        key(0x0C, "Key -", "-", "_", "-"), key(0x0D, "Key ^", "^", "~", "="),
        key(0x0E, "Key Backspace", "⌫", "", "Backspace", 2.0f, kModifier), gap(0.5f),
        key(0x4A, "Keypad -", "-", "", "Keypad -"), key(0x5C, "Key Down", "▼", "", "Down", 1.0f, kModifier),
        key(0x4E, "Keypad +", "+", "", "Keypad +")}},
      {{key(0x0F, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key(0x10, "Key Q", "Q", "", "Q"),
        key(0x11, "Key W", "W", "", "W"), key(0x12, "Key E", "E", "", "E"), key(0x13, "Key R", "R", "", "R"),
        key(0x14, "Key T", "T", "", "T"), key(0x15, "Key Y", "Y", "", "Y"), key(0x16, "Key U", "U", "", "U"),
        key(0x17, "Key I", "I", "", "I"), key(0x18, "Key O", "O", "", "O"), key(0x19, "Key P", "P", "", "P"),
        key(0x1A, "Key @", "@", "`", "["), key(0x1B, "Key [", "[", "{", "]"),
        key(0x1C, "Key Enter", "↵", "", "Return, Keypad Enter", 1.5f, kModifier), gap(0.5f),
        key(0x47, "Keypad 7", "7", "HOME", "Keypad 7"), key(0x48, "Keypad 8", "8", "↑", "Keypad 8"),
        key(0x49, "Keypad 9", "9", "PG↑", "Keypad 9")}},
      {{wired(kHeldLine, kControl, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift),
        key(0x1E, "Key A", "A", "", "A"), key(0x1F, "Key S", "S", "", "S"), key(0x20, "Key D", "D", "", "D"),
        key(0x21, "Key F", "F", "", "F"), key(0x22, "Key G", "G", "", "G"), key(0x23, "Key H", "H", "", "H"),
        key(0x24, "Key J", "J", "", "J"), key(0x25, "Key K", "K", "", "K"), key(0x26, "Key L", "L", "", "L"),
        key(0x27, "Key ;", ";", "+", ";"), key(0x28, "Key :", ":", "*", "'"), key(0x29, "Key ]", "]", "}", "`"),
        key(0x1C, "Key Enter", "", "", "", 1.25f, kModifier), gap(1.0f), key(0x4B, "Keypad 4", "4", "←", "Keypad 4"),
        key(0x4C, "Keypad 5", "5", "", "Keypad 5"), key(0x4D, "Keypad 6", "6", "→", "Keypad 6")}},
      {{wired(kHeldLine, kLeftShift, "Key Shift", "SHIFT", "", "Left Shift", 1.25f, kShift),
        key(0x2B, "Key \\", "\\", "|", "\\"), key(0x2C, "Key Z", "Z", "", "Z"), key(0x2D, "Key X", "X", "", "X"),
        key(0x2E, "Key C", "C", "", "C"), key(0x2F, "Key V", "V", "", "V"), key(0x30, "Key B", "B", "", "B"),
        key(0x31, "Key N", "N", "", "N"), key(0x32, "Key M", "M", "", "M"), key(0x33, "Key ,", ",", "<", ","),
        key(0x34, "Key .", ".", ">", "."), key(0x35, "Key /", "/", "?", "/"),
        wired(kHeldLine, kRightShift, "Key Right Shift", "SHIFT", "", "Right Shift", 1.5f, kShift),
        key(0x58, "Key Undo", "UNDO", "", "Left Alt + U", 1.25f, kAccent), gap(1.0f),
        key(0x4F, "Keypad 1", "1", "END", "Keypad 1"), key(0x50, "Keypad 2", "2", "↓", "Keypad 2"),
        key(0x51, "Keypad 3", "3", "PG↓", "Keypad 3")}},
      {{gap(1.25f), wired(kLockLine, kCapsLock, "Key Caps Lock", "CAPS", "", "CapsLock", 1.25f, kModifier),
        wired(kHeldLine, kAlternate, "Key Alt", "ALT", "", "Right Alt", 1.25f, kShift),
        key(0x39, "Key Space", "", "", "Space", 7.0f),
        wired(kLockLine, kNumLock, "Key Num Lock", "NUM", "", "NumLock", 1.25f, kModifier),
        wired(kLockLine, kScrollLock, "Key Scroll Lock", "SCROLL", "", "Left Alt + S", 1.25f, kModifier), gap(2.75f),
        key(0x52, "Keypad 0", "0", "INS", "Keypad 0", 2.0f), key(0x53, "Keypad .", ".", "DEL", "Keypad .")}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, int clock_hz)
    : matrix_(controller, rows()), byte_clocks_(clock_hz / 100), delay_clocks_(clock_hz / 2),
      repeat_clocks_(clock_hz / 12) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::power_on() {
  constexpr std::uint8_t kNumLockOn = 1 << kNumLock; // the cursor has keys of its own
  down_.fill(0);
  held_ = 0;
  locks_ = kNumLockOn;
  lock_keys_ = 0;
  told_ = 0;
  repeating_ = 0;
  queued_ = 0;
  full_ = false;
  latch_ = 0;
  in_reset_ = false;
}

void Keyboard::set_reset(bool active) {
  if (active) {
    queued_ = 0;
    full_ = false;
    repeating_ = 0;
  } else if (in_reset_) {
    send(kKind);
    told_ = 0; // so that the locks are told next
  }
  in_reset_ = active;
}

std::uint8_t Keyboard::modifiers() const { return static_cast<std::uint8_t>(kAboutModifiers | locks_ | held_); }

void Keyboard::send(std::uint8_t value) {
  if (queued_ < kQueue) {
    queue_[queued_] = value;
    ++queued_;
  }
}

void Keyboard::sample(const emu::InputFrame& input, std::int64_t now) {
  matrix_.sample(input);
  held_ = static_cast<std::uint8_t>(matrix_.line(kHeldLine));
  const auto lock_keys = static_cast<std::uint8_t>(matrix_.line(kLockLine));
  locks_ = static_cast<std::uint8_t>(locks_ ^ (lock_keys & ~lock_keys_));
  lock_keys_ = lock_keys;
  if (in_reset_) {
    return;
  }
  if (modifiers() != told_) {
    told_ = modifiers();
    send(told_);
  }
  for (std::size_t line = 0; line < kLines; ++line) {
    const auto down = static_cast<std::uint16_t>(matrix_.line(line));
    for (unsigned pressed = down & ~static_cast<unsigned>(down_[line]); pressed != 0; pressed &= pressed - 1) {
      repeating_ = static_cast<std::uint8_t>(line << 4 | static_cast<unsigned>(std::countr_zero(pressed)));
      repeat_at_ = now + delay_clocks_;
      send(repeating_);
    }
    down_[line] = down;
  }
  if (repeating_ != 0) {
    if ((down_[repeating_ >> 4] >> (repeating_ & 15) & 1) == 0) {
      repeating_ = 0;
    } else if (now >= repeat_at_) {
      repeat_at_ = now + repeat_clocks_;
      if (queued_ == 0) {
        send(repeating_);
      }
    }
  }
}

std::int64_t Keyboard::next_event() const {
  return queued_ == 0 || full_ || in_reset_ ? std::numeric_limits<std::int64_t>::max() : free_at_;
}

void Keyboard::run_to(std::int64_t now) {
  if (now < next_event()) {
    return;
  }
  latch_ = queue_[0];
  full_ = true;
  std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
  --queued_;
  free_at_ = now + byte_clocks_;
}

std::uint8_t Keyboard::read() {
  full_ = false;
  return latch_;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync("held", held_);
    archive.sync("locks", locks_);
    archive.sync("lock_keys", lock_keys_);
    archive.sync("told", told_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("free_at", free_at_);
    archive.sync("in_reset", in_reset_);
    archive.sync("full", full_);
    archive.sync("latch", latch_);
  });
}

} // namespace vitrine::cores::yes
