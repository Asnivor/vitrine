// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// copyright-holders: Dirk Best
// Derived from: MAME @ 9c3f2240e35a0ffd8dd2754f5b39397b8657418f src/mame/regnecentralen/rc759_kbd.cpp (the keys' numbers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/rc759/keyboard.h"

#include <algorithm>
#include <bit>
#include <span>

namespace vitrine::cores::rc759 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::int64_t kMillisecond = 6000; // in the CPU's clocks
constexpr std::int64_t kScan = 5 * kMillisecond;
constexpr std::int64_t kByte = 9 * kMillisecond; // at 1,200 baud
constexpr std::int64_t kSelfTest = 2000 * kMillisecond;
constexpr std::int64_t kFirstRepeat = 700 * kMillisecond;
constexpr std::int64_t kSlowRepeat = 100 * kMillisecond;
constexpr std::int64_t kFastRepeat = 30 * kMillisecond;
constexpr int kRepeatsToFast = 20;
constexpr std::uint8_t kNoError = 0xFF;
constexpr std::uint8_t kDanish = 0xE4; // the first of the nationalities, E4 to F4; the ROM only notes it
constexpr std::uint8_t kReleased = 0x80;

constexpr int kAlt = 15;
constexpr int kControl = 29;
constexpr int kLock = 40;
constexpr int kLeftShift = 42;
constexpr int kRightShift = 54;
constexpr int kSounder = 76;

MatrixKey key(int number, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", number / 16, number % 16, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// Its rows as in the user's guide's drawing. F1 to F12 are the host's own keys, so the ones here have left Alt.
std::vector<MatrixRow> rows() {
  return {{{key(58, "Key Print", "PRINT", "", "PrintScreen", 1.5f, kModifier),
            key(59, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kModifier),
            key(60, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kModifier),
            key(61, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kModifier),
            key(62, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kModifier),
            key(63, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kModifier),
            key(64, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kModifier),
            key(65, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kModifier),
            key(66, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kModifier),
            key(67, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kModifier),
            key(68, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kModifier),
            key(69, "Key F11", "F11", "", "Left Alt + -", 1.0f, kModifier),
            key(70, "Key F12", "F12", "", "Left Alt + =", 1.0f, kModifier),
            key(71, "Key Insert", "TEGN IND", "", "Insert", 1.0f, kModifier),
            gap(1.75f),
            key(72, "Key A1", "A1", "", "PageUp", 1.0f, kAccent),
            key(73, "Key A2", "A2", "", "PageDown", 1.0f, kAccent),
            key(74, "Key A3", "A3", "", "Pause", 1.0f, kAccent),
            key(75, "Key A4", "A4", "", "NumLock", 1.0f, kAccent),
            key(76, "Key Click", "(((O)))", "", "ScrollLock", 1.0f, kModifier)}},
          {{key(1, "Key Tab", "⇥", "", "Tab", 1.5f, kModifier),
            key(2, "Key 1", "1", "!", "1"),
            key(3, "Key 2", "2", "\"", "2"),
            key(4, "Key 3", "3", "§", "3"),
            key(5, "Key 4", "4", "$", "4"),
            key(6, "Key 5", "5", "%", "5"),
            key(7, "Key 6", "6", "&", "6"),
            key(8, "Key 7", "7", "'", "7"),
            key(9, "Key 8", "8", "(", "8"),
            key(10, "Key 9", "9", ")", "9"),
            key(11, "Key 0", "0", "=", "0"),
            key(12, "Key -", "-", "_", "-"),
            key(13, "Key @", "`", "@", "="),
            key(14, "Key Backspace", "◀", "", "Backspace", 1.0f, kModifier),
            gap(1.75f),
            key(77, "Key Left", "←", "", "Left", 1.0f, kModifier),
            key(78, "Key Right", "→", "", "Right", 1.0f, kModifier),
            key(79, "Key Up", "↑", "", "Up", 1.0f, kModifier),
            key(80, "Key Down", "↓", "", "Down", 1.0f, kModifier),
            key(81, "Key Home", "↖", "", "Home", 1.0f, kModifier)}},
          {{key(55, "Key Esc", "ESC", "", "End", 1.0f, kModifier),
            key(15, "Key Alt", "ALT", "", "Right Alt", 1.0f, kShift),
            key(16, "Key Q", "Q", "", "Q"),
            key(17, "Key W", "W", "", "W"),
            key(18, "Key E", "E", "", "E"),
            key(19, "Key R", "R", "", "R"),
            key(20, "Key T", "T", "", "T"),
            key(21, "Key Y", "Y", "", "Y"),
            key(22, "Key U", "U", "", "U"),
            key(23, "Key I", "I", "", "I"),
            key(24, "Key O", "O", "", "O"),
            key(25, "Key P", "P", "", "P"),
            key(26, "Key Å", "Å", "", "["),
            key(27, "Key ;", ";", "+", "]"),
            key(28, "Key Enter", "↵", "", "Return", 1.5f, kModifier),
            gap(1.75f),
            key(82, "Key Delete", "SLET TEGN", "", "Delete", 1.0f, kModifier),
            key(83, "Keypad 7", "7", "", "Keypad 7"),
            key(84, "Keypad 8", "8", "", "Keypad 8"),
            key(85, "Keypad 9", "9", "", "Keypad 9"),
            key(86, "Keypad -", "-", "", "Keypad -")}},
          {{key(29, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.25f, kShift),
            key(40, "Key Lock", "⇩", "", "CapsLock", 1.0f, kModifier),
            key(30, "Key A", "A", "", "A"),
            key(31, "Key S", "S", "", "S"),
            key(32, "Key D", "D", "", "D"),
            key(33, "Key F", "F", "", "F"),
            key(34, "Key G", "G", "", "G"),
            key(35, "Key H", "H", "", "H"),
            key(36, "Key J", "J", "", "J"),
            key(37, "Key K", "K", "", "K"),
            key(38, "Key L", "L", "", "L"),
            key(39, "Key Æ", "Æ", "", ";"),
            key(43, "Key Ø", "Ø", "", "'"),
            key(41, "Key :", ":", "*", "`"),
            gap(3.0f),
            key(87, "Keypad +", "+", "", "Keypad +"),
            key(88, "Keypad 4", "4", "", "Keypad 4"),
            key(89, "Keypad 5", "5", "", "Keypad 5"),
            key(90, "Keypad 6", "6", "", "Keypad 6"),
            key(91, "Keypad ,", ",", "", "Keypad /")}},
          {{key(42, "Key Shift", "⇧", "", "Left Shift", 1.75f, kShift),
            key(56, "Key Ü", "Ü", "", "\\"),
            key(44, "Key Z", "Z", "", "Z"),
            key(45, "Key X", "X", "", "X"),
            key(46, "Key C", "C", "", "C"),
            key(47, "Key V", "V", "", "V"),
            key(48, "Key B", "B", "", "B"),
            key(49, "Key N", "N", "", "N"),
            key(50, "Key M", "M", "", "M"),
            key(51, "Key ,", ",", "<", ","),
            key(52, "Key .", ".", ">", "."),
            key(53, "Key /", "/", "?", "/"),
            key(54, "Key Right Shift", "⇧", "", "Right Shift", 1.75f, kShift),
            gap(2.25f),
            key(92, "Keypad Tab", "⇥", "", "Keypad *", 1.0f, kModifier),
            key(93, "Keypad 1", "1", "", "Keypad 1"),
            key(94, "Keypad 2", "2", "", "Keypad 2"),
            key(95, "Keypad 3", "3", "", "Keypad 3"),
            key(96, "Keypad Enter", "↵", "", "Keypad Enter", 1.0f, kModifier)}},
          {{gap(3.25f), key(57, "Key Space", "", "", "Space", 8.5f), gap(6.5f),
            key(97, "Keypad 0", "0", "", "Keypad 0", 2.0f), key(98, "Keypad .", ".", "", "Keypad .")}}};
}

[[nodiscard]] bool repeats(int number) {
  return number != kAlt && number != kControl && number != kLock && number != kLeftShift && number != kRightShift;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::set_power(bool on, std::int64_t now) {
  if (on == on_) {
    return;
  }
  on_ = on;
  ready_ = false;
  queued_ = 0;
  tested_ = false;
  clicks_on_ = true;
  repeating_ = -1;
  down_.fill(0);
  power_at_ = now;
  next_scan_ = now;
  next_send_ = now;
}

int Keyboard::take_clicks() {
  const int clicks = clicks_;
  clicks_ = 0;
  return clicks;
}

void Keyboard::send(std::uint8_t code) {
  if (queued_ < queue_.size()) {
    queue_[queued_++] = code;
  }
}

void Keyboard::run_to(std::int64_t now) {
  if (!on_) {
    return;
  }
  if (!tested_) {
    if (now < power_at_ + kSelfTest) {
      return;
    }
    tested_ = true;
    clicks_ = 3;
    send(kNoError);
    send(kDanish);
  }
  if (now >= next_scan_) {
    next_scan_ = now + kScan;
    scan(now);
  }
  if (queued_ != 0 && !ready_ && now >= next_send_) {
    data_ = queue_[0];
    std::copy(queue_.begin() + 1, queue_.begin() + queued_, queue_.begin());
    --queued_;
    ready_ = true;
    next_send_ = now + kByte;
  }
}

void Keyboard::scan(std::int64_t now) {
  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t pressed = matrix_.line(line);
    std::uint32_t changed = pressed ^ down_[line];
    down_[line] = pressed;
    while (changed != 0) {
      const int bit = std::countr_zero(changed);
      changed &= changed - 1;
      const int number = static_cast<int>(line) * 16 + bit;
      if ((pressed >> bit & 1) == 0) {
        send(static_cast<std::uint8_t>(number | kReleased));
        repeating_ = repeating_ == number ? -1 : repeating_;
        continue;
      }
      if (number == kSounder) {
        clicks_on_ = !clicks_on_;
      }
      clicks_ = static_cast<std::uint8_t>(clicks_ + (clicks_on_ ? 1 : 0));
      send(static_cast<std::uint8_t>(number));
      if (repeats(number)) {
        repeating_ = number;
        repeats_ = 0;
        repeat_at_ = now + kFirstRepeat;
      }
    }
  }
  if (repeating_ >= 0 && now >= repeat_at_ && queued_ == 0) {
    send(static_cast<std::uint8_t>(repeating_));
    repeats_ = std::min(repeats_ + 1, kRepeatsToFast);
    repeat_at_ = now + kSlowRepeat - (kSlowRepeat - kFastRepeat) * repeats_ / kRepeatsToFast;
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("data", data_);
    archive.sync("ready", ready_);
    archive.sync("on", on_);
    archive.sync("tested", tested_);
    archive.sync("clicks_on", clicks_on_);
    archive.sync("clicks", clicks_);
    archive.sync("repeating", repeating_);
    archive.sync("repeats", repeats_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync("power_at", power_at_);
    archive.sync("next_scan", next_scan_);
    archive.sync("next_send", next_send_);
  });
}

} // namespace vitrine::cores::rc759
