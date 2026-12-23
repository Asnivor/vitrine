// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keys are those of a machine in a photograph (Marcin Wichary, Wikimedia Commons); two of its keys have no legend and
// aren't here.

#include "cores/rm380z/keyboard.h"

#include <bit>
#include <cstddef>
#include <span>
#include <string_view>

namespace vitrine::cores::rm380z {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr std::size_t kModifierLine = 8;
constexpr int kControlBit = 0;
constexpr int kShiftBit = 1;
constexpr int kCapsBit = 2;
constexpr int kRepeatBit = 3;

constexpr int kRepeatFrames = 5; // ten a second (an estimate)

constexpr std::string_view kPlain = "1234567890-^\\@[_;:],./";
constexpr std::string_view kShifted = "!\"#$%&'()0=~|`{_+*}<>?";
static_assert(kPlain.size() == kShifted.size());

constexpr MatrixKey key(const char* control, const char* label, const char* shifted, char code, const char* host,
                        float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", code >> 4, code & 0x0F, host, width, look};
}
constexpr MatrixKey modifier(const char* control, const char* label, int bit, const char* host, float width,
                             std::uint8_t look) {
  return {control, label, "", "", static_cast<int>(kModifierLine), bit, host, width, look};
}

bool is_letter(std::uint8_t code) { return code >= 'a' && code <= 'z'; }

std::uint8_t encode(std::uint8_t code, bool control, bool shift, bool caps) {
  if (is_letter(code)) {
    if (control) {
      return code & 0x1F;
    }
    return shift || caps ? static_cast<std::uint8_t>(code - 0x20) : code;
  }
  if (shift) {
    if (const auto place = kPlain.find(static_cast<char>(code)); place != std::string_view::npos) {
      code = static_cast<std::uint8_t>(kShifted[place]);
    }
  }
  return control && code >= 0x40 && code < 0x7F ? code & 0x1F : code;
}

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key("Key Esc", "ESC", "", 0x1B, "NonUSBackslash", 1.0f, kModifier), key("Key 1", "1", "!", '1', "1"),
        key("Key 2", "2", "\"", '2', "2"), key("Key 3", "3", "#", '3', "3"), key("Key 4", "4", "$", '4', "4"),
        key("Key 5", "5", "%", '5', "5"), key("Key 6", "6", "&", '6', "6"), key("Key 7", "7", "'", '7', "7"),
        key("Key 8", "8", "(", '8', "8"), key("Key 9", "9", ")", '9', "9"), key("Key 0", "0", "", '0', "0"),
        key("Key -", "-", "=", '-', "-"), key("Key ^", "^", "~", '^', "="), key("Key \\", "\\", "|", '\\', "\\")}},
      {{modifier("Key Ctrl", "CTRL", kControlBit, "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key("Key Q", "Q", "", 'q', "Q"), key("Key W", "W", "", 'w', "W"), key("Key E", "E", "", 'e', "E"),
        key("Key R", "R", "", 'r', "R"), key("Key T", "T", "", 't', "T"), key("Key Y", "Y", "", 'y', "Y"),
        key("Key U", "U", "", 'u', "U"), key("Key I", "I", "", 'i', "I"), key("Key O", "O", "", 'o', "O"),
        key("Key P", "P", "", 'p', "P"), key("Key @", "@", "`", '@', "["), key("Key [", "[", "{", '[', "]"),
        key("Key _", "_", "", '_', "`"), key("Key Return", "RETURN", "", 0x0D, "Return, Keypad Enter", 1.3f, kModifier)},
       0.6f},
      {{modifier("Key Caps Lock", "CAPS LOCK", kCapsBit, "Caps Lock", 1.0f, kModifier), key("Key A", "A", "", 'a', "A"),
        key("Key S", "S", "", 's', "S"), key("Key D", "D", "", 'd', "D"), key("Key F", "F", "", 'f', "F"),
        key("Key G", "G", "", 'g', "G"), key("Key H", "H", "", 'h', "H"), key("Key J", "J", "", 'j', "J"),
        key("Key K", "K", "", 'k', "K"), key("Key L", "L", "", 'l', "L"), key("Key ;", ";", "+", ';', ";"),
        key("Key :", ":", "*", ':', "'"), key("Key ]", "]", "}", ']', "Right Alt+]"),
        key("Key Delt", "DELT", "", 0x7F, "Backspace, Delete", 1.0f, kModifier),
        key("Key Line Feed", "LINE FEED", "", 0x0A, "Right Alt+Return", 1.0f, kModifier)},
       0.9f},
      {{modifier("Key Shift", "SHIFT", kShiftBit, "Left Shift, Right Shift", 1.6f, kShift),
        key("Key Z", "Z", "", 'z', "Z"), key("Key X", "X", "", 'x', "X"), key("Key C", "C", "", 'c', "C"),
        key("Key V", "V", "", 'v', "V"), key("Key B", "B", "", 'b', "B"), key("Key N", "N", "", 'n', "N"),
        key("Key M", "M", "", 'm', "M"), key("Key ,", ",", "<", ',', ","), key("Key .", ".", ">", '.', "."),
        key("Key /", "/", "?", '/', "/"), modifier("Key Shift", "SHIFT", kShiftBit, "", 1.3f, kShift),
        modifier("Key Rept", "REPT", kRepeatBit, "Right Alt+R", 1.0f, kModifier)},
       1.0f},
      {{key("Key Space", "", "", ' ', "Space", 8.0f)}, 3.6f},
  };
}

std::optional<std::uint8_t> AsciiKeyboard::sample(const MatrixKeyboard& keys) {
  const std::uint32_t modifiers = keys.line(kModifierLine);
  const auto down = [&](int bit) { return (modifiers >> bit & 1) != 0; };
  if (down(kCapsBit) && !caps_held_) {
    caps_lock_ = !caps_lock_;
  }
  caps_held_ = down(kCapsBit);

  std::optional<std::uint8_t> struck;
  bool last_is_down = false;
  for (int line = 0; line < kCodeLines; ++line) {
    const auto now = static_cast<std::uint16_t>(keys.line(static_cast<std::size_t>(line)));
    const auto fresh = static_cast<std::uint16_t>(now & ~held_[line]);
    if (fresh != 0 && !struck.has_value()) {
      struck = static_cast<std::uint8_t>(line << 4 | std::countr_zero(fresh));
    }
    if (line == last_code_ >> 4) {
      last_is_down = (now >> (last_code_ & 0x0F) & 1) != 0;
    }
    held_[line] = now;
  }
  if (struck.has_value()) {
    last_code_ = *struck;
    repeat_ = kRepeatFrames;
  } else if (down(kRepeatBit) && last_is_down && --repeat_ <= 0) {
    struck = last_code_;
    repeat_ = kRepeatFrames;
  }
  if (!struck.has_value()) {
    return std::nullopt;
  }
  return encode(*struck, down(kControlBit), down(kShiftBit), caps_lock_);
}

void AsciiKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("rm380z_keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("last_code", last_code_);
    archive.sync("repeat", repeat_);
    archive.sync("caps_held", caps_held_);
    archive.sync("caps_lock", caps_lock_);
  });
}

} // namespace vitrine::cores::rm380z
