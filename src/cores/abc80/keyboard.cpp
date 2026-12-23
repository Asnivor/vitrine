// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The rows and legends are those of photographs of the machine. The keyboard's own processor has not been dumped: the
// codes are the signs' in the Swedish version of ASCII, which is what the character generator draws.

#include "cores/abc80/keyboard.h"

#include <array>
#include <cstddef>

namespace vitrine::cores::abc80 {
namespace {

constexpr int kKeysPerLine = 16;

struct Codes {
  std::uint8_t plain;
  std::uint8_t shifted;
};

enum Address : int {
  kDigits = 0,                // 1 to 9, then 0
  kPlus = 10,
  kEAcute,
  kLess,
  kLetters = kKeysPerLine,    // A to Z
  kARing = kLetters + 26,
  kUUmlaut,
  kOUmlaut,
  kAUmlaut,
  kApostrophe,
  kComma,
  kPeriod,
  kMinus,
  kSpace,
  kReturn,
  kLeft,
  kRight,
  kAddresses
};

constexpr std::array<Codes, 13> kTopRow = {{{'1', '!'},
                                            {'2', '"'},
                                            {'3', '#'},
                                            {'4', 0x24},
                                            {'5', '%'},
                                            {'6', '&'},
                                            {'7', '/'},
                                            {'8', '('},
                                            {'9', ')'},
                                            {'0', '='},
                                            {'+', '?'},
                                            {0x60, 0x40},
                                            {'<', '>'}}};
constexpr std::array<Codes, kAddresses - kARing> kOthers = {{{0x7D, 0x5D},
                                                             {0x7E, 0x5E},
                                                             {0x7C, 0x5C},
                                                             {0x7B, 0x5B},
                                                             {'\'', '*'},
                                                             {',', ';'},
                                                             {'.', ':'},
                                                             {'-', '_'},
                                                             {' ', ' '},
                                                             {0x0D, 0x0D},
                                                             {0x08, 0x08},
                                                             {0x09, 0x09}}};

constexpr std::uint8_t kFirstLower = 0x60;
constexpr std::uint8_t kLastLower = 0x7E;
constexpr std::uint8_t kCaseBit = 0x20;
constexpr std::uint8_t kControlMask = 0x1F;
constexpr std::uint8_t kFirstControlled = 0x40;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey key(int address, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", address / kKeysPerLine, address % kKeysPerLine, host, width, look};
}
MatrixKey own_line(const char* control, const char* label, const char* host, float width, std::uint8_t look) {
  return {control, label, "", "", -1, 0, host, width, look};
}
MatrixKey letter(char name, const char* control, const char* label) {
  return key(kLetters + (name - 'A'), control, label, "", label);
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  return {
      {{key(kDigits, "Key 1", "1", "!", "1"), key(kDigits + 1, "Key 2", "2", "\"", "2"),
        key(kDigits + 2, "Key 3", "3", "#", "3"), key(kDigits + 3, "Key 4", "4", "¤", "4"),
        key(kDigits + 4, "Key 5", "5", "%", "5"), key(kDigits + 5, "Key 6", "6", "&", "6"),
        key(kDigits + 6, "Key 7", "7", "/", "7"), key(kDigits + 7, "Key 8", "8", "(", "8"),
        key(kDigits + 8, "Key 9", "9", ")", "9"), key(kDigits + 9, "Key 0", "0", "=", "0"),
        key(kPlus, "Key +", "+", "?", "="), key(kEAcute, "Key É", "É", "", "`"),
        key(kLess, "Key <", "<", ">", "\\")},
       1.0f},
      {{own_line("Key Upper Case", "UPPER CASE", "CapsLock", 1.5f, kModifier), letter('Q', "Key Q", "Q"),
        letter('W', "Key W", "W"), letter('E', "Key E", "E"), letter('R', "Key R", "R"), letter('T', "Key T", "T"),
        letter('Y', "Key Y", "Y"), letter('U', "Key U", "U"), letter('I', "Key I", "I"), letter('O', "Key O", "O"),
        letter('P', "Key P", "P"), key(kARing, "Key Å", "Å", "", "["), key(kUUmlaut, "Key Ü", "Ü", "", "]"),
        key(kReturn, "Key Return", "RETURN", "", "Return", 1.5f, kModifier)}},
      {{own_line("Key Ctrl", "CTRL", "Left Ctrl, Right Ctrl", 1.75f, kShift), letter('A', "Key A", "A"),
        letter('S', "Key S", "S"), letter('D', "Key D", "D"), letter('F', "Key F", "F"), letter('G', "Key G", "G"),
        letter('H', "Key H", "H"), letter('J', "Key J", "J"), letter('K', "Key K", "K"), letter('L', "Key L", "L"),
        key(kOUmlaut, "Key Ö", "Ö", "", ";"), key(kAUmlaut, "Key Ä", "Ä", "", "'"),
        key(kApostrophe, "Key '", "'", "*", "Delete"),
        key(kLeft, "Key Left", "←", "", "Left, Backspace", 1.25f, kModifier)}},
      {{own_line("Key Shift", "SHIFT", "Left Shift, Right Shift", 2.25f, kShift), letter('Z', "Key Z", "Z"),
        letter('X', "Key X", "X"), letter('C', "Key C", "C"), letter('V', "Key V", "V"), letter('B', "Key B", "B"),
        letter('N', "Key N", "N"), letter('M', "Key M", "M"), key(kComma, "Key ,", ",", ";", ","),
        key(kPeriod, "Key .", ".", ":", "."), key(kMinus, "Key -", "-", "_", "-, /"),
        own_line("Key Shift", "SHIFT", "", 1.5f, kShift),
        key(kRight, "Key Right", "→", "", "Right, Tab", 1.25f, kModifier)}},
      {{gap(3.5f), key(kSpace, "Key Space", "", "", "Space", 8.0f), gap(3.5f)}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), upper_case_key_(matrix_.key_index("Key Upper Case")),
      control_key_(matrix_.key_index("Key Ctrl")), shift_key_(matrix_.key_index("Key Shift")),
      before_(kAddresses / kKeysPerLine + 1, 0) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::reset() {
  key_ = kNone;
  strobe_ = false;
  waiting_ = false;
  upper_case_ = true;
}

// A key that went down this frame, else the one already sent while it is held, else any other still down.
int Keyboard::newest_key() const {
  int held = kNone;
  for (std::size_t line = 0; line < before_.size(); ++line) {
    const std::uint32_t down = matrix_.line(line);
    for (int bit = 0; bit < kKeysPerLine; ++bit) {
      if (((down >> bit) & 1U) == 0) {
        continue;
      }
      const int address = static_cast<int>(line) * kKeysPerLine + bit;
      if (((before_[line] >> bit) & 1U) == 0) {
        return address;
      }
      if (held == kNone || address == key_) {
        held = address;
      }
    }
  }
  return held;
}

std::uint8_t Keyboard::code_of(int address) const {
  const bool shifted = matrix_.pressed(shift_key_);
  std::uint8_t code = 0;
  if (address >= kLetters && address < kARing) {
    code = static_cast<std::uint8_t>((shifted ? 'A' : 'a') + (address - kLetters));
  } else {
    const Codes& codes = address < kLetters ? kTopRow[static_cast<std::size_t>(address)]
                                            : kOthers[static_cast<std::size_t>(address - kARing)];
    code = shifted ? codes.shifted : codes.plain;
  }
  if (upper_case_ && code >= kFirstLower && code <= kLastLower) {
    code = static_cast<std::uint8_t>(code & ~kCaseBit);
  }
  if (matrix_.pressed(control_key_) && code >= kFirstControlled) {
    code = static_cast<std::uint8_t>(code & kControlMask);
  }
  return code;
}

void Keyboard::sample(const emu::InputFrame& input, std::int64_t now, std::int64_t gap) {
  matrix_.sample(input);
  const bool lock = matrix_.pressed(upper_case_key_);
  if (lock && !upper_case_held_) {
    upper_case_ = !upper_case_;
  }
  upper_case_held_ = lock;

  const int newest = newest_key();
  for (std::size_t line = 0; line < before_.size(); ++line) {
    before_[line] = matrix_.line(line);
  }
  if (newest == key_) {
    return;
  }
  key_ = newest;
  const bool was_up = strobe_;
  strobe_ = false;
  waiting_ = key_ != kNone;
  if (waiting_) {
    code_ = code_of(key_);
    strobe_at_ = was_up ? now + gap : now;
  }
}

bool Keyboard::raise_strobe(std::int64_t now) {
  if (!waiting_ || now < strobe_at_) {
    return false;
  }
  waiting_ = false;
  strobe_ = true;
  return true;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    for (std::uint32_t& line : before_) {
      archive.sync("line", line);
    }
    archive.sync("key", key_);
    archive.sync("code", code_);
    archive.sync("strobe", strobe_);
    archive.sync("waiting", waiting_);
    archive.sync("strobe_at", strobe_at_);
    archive.sync("upper_case", upper_case_);
    archive.sync("upper_case_held", upper_case_held_);
  });
}

} // namespace vitrine::cores::abc80
