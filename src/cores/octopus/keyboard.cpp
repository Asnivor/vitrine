// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/octopus/keyboard.h"

#include <bit>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::cores::octopus {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr std::uint8_t kReleased = 0x80;

MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", code >> 3, code & 7, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// Appendix 9 of the technical manual. The host's own F keys are Vitrine's, so these are Alt with the number row.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(0x2B, "Key F1", "F1", "", "Left Alt + 1", 1.0f, kAccent),
        key(0x1B, "Key F2", "F2", "", "Left Alt + 2", 1.0f, kAccent),
        key(0x0B, "Key F3", "F3", "", "Left Alt + 3", 1.0f, kAccent),
        key(0x6B, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kAccent),
        key(0x5B, "Key F5", "F5", "", "Left Alt + 5", 1.0f, kAccent),
        key(0x4B, "Key F6", "F6", "", "Left Alt + 6", 1.0f, kAccent),
        key(0x7B, "Key F7", "F7", "", "Left Alt + 7", 1.0f, kAccent),
        key(0x03, "Key F8", "F8", "", "Left Alt + 8", 1.0f, kAccent),
        key(0x3B, "Key F9", "F9", "", "Left Alt + 9", 1.0f, kAccent),
        key(0x73, "Key F10", "F10", "", "Left Alt + 0", 1.0f, kAccent),
        key(0x23, "Key F11", "F11", "", "Left Alt + -", 1.0f, kAccent),
        key(0x33, "Key F12", "F12", "", "Left Alt + =", 1.0f, kAccent),
        key(0x13, "Key F13", "F13", "", "Right Alt + 1", 1.0f, kAccent),
        key(0x63, "Key F14", "F14", "", "Right Alt + 2", 1.0f, kAccent),
        key(0x43, "Key F15", "F15", "", "Right Alt + 3", 1.0f, kAccent),
        key(0x53, "Key F16", "F16", "", "Right Alt + 4", 1.0f, kAccent),
        key(0x54, "Key F17", "F17", "", "Right Alt + 5", 1.0f, kAccent),
        key(0x7C, "Key F18", "F18", "", "Right Alt + 6", 1.0f, kAccent),
        key(0x4C, "Key F19", "F19", "", "Right Alt + 7", 1.0f, kAccent),
        key(0x5C, "Key F20", "F20", "", "Right Alt + 8", 1.0f, kAccent),
        key(0x6C, "Key F21", "F21", "", "Right Alt + 9", 1.0f, kAccent),
        key(0x0C, "Key F22", "F22", "", "Right Alt + 0", 1.0f, kAccent),
        key(0x1C, "Key F23", "F23", "", "Right Alt + -", 1.0f, kAccent),
        key(0x2C, "Key F24", "F24", "", "Right Alt + =", 1.0f, kAccent)}},
      {{key(0x2A, "Key Esc", "ESC", "", "Escape", 1.0f, kModifier),
        key(0x1A, "Key 1", "1", "!", "1"),
        key(0x0A, "Key 2", "2", "\"", "2"),
        key(0x6A, "Key 3", "3", "£", "3"),
        key(0x5A, "Key 4", "4", "$", "4"),
        key(0x4A, "Key 5", "5", "%", "5"),
        key(0x7A, "Key 6", "6", "&", "6"),
        key(0x02, "Key 7", "7", "'", "7"),
        key(0x3A, "Key 8", "8", "(", "8"),
        key(0x72, "Key 9", "9", ")", "9"),
        key(0x22, "Key 0", "0", "", "0"),
        key(0x32, "Key -", "-", "=", "-"),
        key(0x12, "Key ^", "^", "~", "="),
        key(0x62, "Key \\", "\\", "|", "\\"),
        key(0x42, "Key Backspace", "BACK SPACE", "", "Backspace", 1.0f, kModifier),
        key(0x52, "Key Tab", "TAB", "", "Tab", 1.0f, kModifier),
        gap(0.5f),
        key(0x7D, "Keypad 7", "7", "", "Keypad 7"),
        key(0x4D, "Keypad 8", "8", "", "Keypad 8"),
        key(0x5D, "Keypad 9", "9", "", "Keypad 9"),
        gap(0.5f),
        key(0x0D, "Key F25", "F25", "", "PageUp", 1.0f, kAccent),
        key(0x1D, "Key F26", "F26", "", "PageDown", 1.0f, kAccent),
        key(0x2D, "Key F27", "F27", "", "Insert", 1.0f, kAccent)}},
      {{key(0x29, "Key Control", "CNTRL", "", "Left Ctrl, Right Ctrl", 1.50f, kShift),
        key(0x19, "Key Q", "Q", "", "Q"),
        key(0x09, "Key W", "W", "", "W"),
        key(0x69, "Key E", "E", "", "E"),
        key(0x59, "Key R", "R", "", "R"),
        key(0x49, "Key T", "T", "", "T"),
        key(0x79, "Key Y", "Y", "", "Y"),
        key(0x01, "Key U", "U", "", "U"),
        key(0x39, "Key I", "I", "", "I"),
        key(0x71, "Key O", "O", "", "O"),
        key(0x21, "Key P", "P", "", "P"),
        key(0x31, "Key @", "@", "`", "`"),
        key(0x11, "Key [", "[", "{", "["),
        key(0x61, "Key _", "_", "", "Right Alt + Backspace"),
        key(0x41, "Key Enter", "⏎", "", "Return", 1.50f, kModifier),
        gap(0.5f),
        key(0x46, "Keypad 4", "4", "", "Keypad 4"),
        key(0x56, "Keypad 5", "5", "", "Keypad 5"),
        key(0x66, "Keypad 6", "6", "", "Keypad 6"),
        gap(0.5f),
        key(0x16, "Key F28", "F28", "", "Left Alt + [", 1.0f, kAccent),
        key(0x36, "Key Up", "↑", "", "Up", 1.0f, kModifier),
        key(0x26, "Key F29", "F29", "", "Left Alt + ]", 1.0f, kAccent)}},
      {{key(0x28, "Key Shift Lock", "SHIFT LOCK", "", "Right Alt + CapsLock", 1.75f, kModifier),
        key(0x18, "Key A", "A", "", "A"),
        key(0x08, "Key S", "S", "", "S"),
        key(0x68, "Key D", "D", "", "D"),
        key(0x58, "Key F", "F", "", "F"),
        key(0x48, "Key G", "G", "", "G"),
        key(0x78, "Key H", "H", "", "H"),
        key(0x00, "Key J", "J", "", "J"),
        key(0x38, "Key K", "K", "", "K"),
        key(0x70, "Key L", "L", "", "L"),
        key(0x20, "Key ;", ";", "+", ";"),
        key(0x30, "Key :", ":", "*", "'"),
        key(0x10, "Key ]", "]", "}", "]"),
        key(0x60, "Key Delete", "DEL", "", "Delete", 1.0f, kModifier),
        key(0x40, "Key Line Feed", "LINE FEED", "", "Keypad Enter", 1.25f, kModifier),
        gap(0.5f),
        key(0x45, "Keypad 1", "1", "", "Keypad 1"),
        key(0x55, "Keypad 2", "2", "", "Keypad 2"),
        key(0x65, "Keypad 3", "3", "", "Keypad 3"),
        gap(0.5f),
        key(0x15, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(0x35, "Key Home", "HOME", "", "Home", 1.0f, kModifier),
        key(0x25, "Key Right", "→", "", "Right", 1.0f, kModifier)}},
      {{key(0x2F, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 1.0f, kModifier),
        key(0x1F, "Key Shift", "SHIFT", "", "Left Shift", 1.25f, kShift),
        key(0x0F, "Key Z", "Z", "", "Z"),
        key(0x6F, "Key X", "X", "", "X"),
        key(0x5F, "Key C", "C", "", "C"),
        key(0x4F, "Key V", "V", "", "V"),
        key(0x7F, "Key B", "B", "", "B"),
        key(0x07, "Key N", "N", "", "N"),
        key(0x3F, "Key M", "M", "", "M"),
        key(0x77, "Key ,", ",", "<", ","),
        key(0x27, "Key .", ".", ">", "."),
        key(0x37, "Key /", "/", "?", "/"),
        key(0x17, "Key Right Shift", "SHIFT", "", "Right Shift", 1.25f, kShift),
        key(0x67, "Key Repeat", "REP", "", "End", 1.25f, kModifier),
        key(0x47, "Key F32", "F32", "", "Left Alt + Backspace", 1.25f, kAccent),
        gap(0.5f),
        key(0x44, "Keypad 0", "0", "", "Keypad 0", 2.0f),
        key(0x64, "Keypad .", ".", "", "Keypad ."),
        gap(0.5f),
        key(0x14, "Key F30", "F30", "", "Left Alt + ;", 1.0f, kAccent),
        key(0x34, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(0x24, "Key F31", "F31", "", "Left Alt + '", 1.0f, kAccent)}},
      {{gap(3.25f), key(0x04, "Key Space", "", "", "Space", 8.0f)}},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, keyboard_rows()), control_(matrix_.key_index("Key Control")),
      left_shift_(matrix_.key_index("Key Shift")), right_shift_(matrix_.key_index("Key Right Shift")),
      delete_(matrix_.key_index("Key Delete")) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(keyboard_rows()); }

// It has its own processor, which starts with the machine; what is held is told again.
void Keyboard::reset() {
  down_.fill(0);
  sent_ = 0;
  queued_ = 0;
}

bool Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  // The shifts go first and come up last, as a hand has them: the keys of one frame would otherwise go by number.
  constexpr std::array<std::uint8_t, 3> kShifts = {0x1F, 0x17, 0x29};
  const auto change = [this](std::size_t line, int bit, bool pressed) {
    const auto mask = static_cast<std::uint8_t>(1 << bit);
    if (((matrix_.line(line) & mask) != 0) == pressed && ((down_[line] & mask) != 0) != pressed) {
      down_[line] ^= mask;
      queue(static_cast<std::uint8_t>(line << 3 | static_cast<std::size_t>(bit) | (pressed ? 0 : kReleased)));
    }
  };
  const auto shifts = [&](bool pressed) {
    for (const std::uint8_t code : kShifts) {
      change(code >> 3, code & 7, pressed);
    }
  };
  const auto others = [&](bool pressed) {
    for (std::size_t line = 0; line < kLines; ++line) {
      for (int bit = 0; bit < 8; ++bit) {
        bool shift = false;
        for (const std::uint8_t code : kShifts) {
          shift = shift || code == (line << 3 | static_cast<std::size_t>(bit));
        }
        if (!shift) {
          change(line, bit, pressed);
        }
      }
    }
  };
  others(false);
  shifts(false);
  shifts(true);
  others(true);

  const bool down = matrix_.pressed(control_) && matrix_.pressed(delete_) &&
                    (matrix_.pressed(left_shift_) || matrix_.pressed(right_shift_));
  const bool pressed = down && !reset_down_;
  reset_down_ = down;
  return pressed;
}

void Keyboard::queue(std::uint8_t code) { codes_[queued_++] = code; }

std::uint8_t Keyboard::take() { return codes_[sent_++]; }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("octopus_keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("codes", std::span(codes_));
    archive.sync("sent", sent_);
    archive.sync("queued", queued_);
    archive.sync("reset_down", reset_down_);
  });
}

} // namespace vitrine::cores::octopus
