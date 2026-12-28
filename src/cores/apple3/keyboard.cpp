// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The rows and the legends are those of the machines in Wikimedia Commons' "Apple III, personal computer, 1980.jpg" and
// "Apple III+.jpg".

#include "cores/apple3/keyboard.h"

#include <algorithm>
#include <bit>
#include <span>
#include <string_view>

namespace vitrine::cores::apple3 {
namespace {

constexpr int kCodesPerLine = 16;
constexpr std::uint8_t kSpecial = 0x80; // the keys that aren't characters, and the keypad's
constexpr std::uint8_t kEscape = 0x9B;
constexpr std::uint8_t kTab = 0x89;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kSpace = 0xA0;
constexpr std::uint8_t kLeft = 0x88;
constexpr std::uint8_t kRight = 0x95;
constexpr std::uint8_t kDown = 0x8A;
constexpr std::uint8_t kUp = 0x8B;
constexpr std::uint8_t kEnter = 0x8D;
constexpr std::uint8_t kDelete = 0x7F;

// Half a second until a key repeats, then ten times a second, or thirty with the solid Apple key.
constexpr int kFirstRepeat = 30;
constexpr int kRepeat = 6;
constexpr int kFastRepeat = 2;

// A key's place in the matrix is its code without SHIFT.
MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", code / kCodesPerLine, code % kCodesPerLine, host, width, look};
}
MatrixKey other(const char* control, const char* label, const char* host, float width, std::uint8_t look) {
  return {control, label, "", "", -1, 0, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr float kPadGap = 0.75f;

MatrixKey open_apple() { return other("Key Open Apple", "Open Apple", "Left Alt", 1.0f, kModifier); }
MatrixKey solid_apple() { return other("Key Solid Apple", "Solid Apple", "Right Alt", 1.0f, kModifier); }
MatrixKey lock(const char* label) { return other("Key Alpha Lock", label, "CapsLock", 1.0f, kModifier); }
MatrixKey backslash(float width) { return key('\\', "Key \\", "\\", "|", "\\", width); }
MatrixKey grave() { return key('`', "Key `", "`", "~", "`"); }
MatrixKey left() { return key(kLeft, "Key Left", "\xE2\x86\x90", "", "Left, Backspace", 1.0f, kModifier); }
MatrixKey right() { return key(kRight, "Key Right", "\xE2\x86\x92", "", "Right", 1.0f, kModifier); }
MatrixKey down() { return key(kDown, "Key Down", "\xE2\x86\x93", "", "Down", 1.0f, kModifier); }
MatrixKey up() { return key(kUp, "Key Up", "\xE2\x86\x91", "", "Up", 1.0f, kModifier); }
MatrixKey reset() { return other("Key Reset", "RESET", "End", 1.5f, kAccent); }

std::vector<MatrixRow> rows(bool plus) {
  std::vector<MatrixRow> rows = {
      {{gap(17.25f), reset()}},
      {{key(kEscape, "Key Esc", plus ? "ESC" : "ESCAPE", "", "Escape", 1.0f, kModifier), key('1', "Key 1", "1", "!", "1"),
        key('2', "Key 2", "2", "@", "2"), key('3', "Key 3", "3", "#", "3"), key('4', "Key 4", "4", "$", "4"),
        key('5', "Key 5", "5", "%", "5"), key('6', "Key 6", "6", "^", "6"), key('7', "Key 7", "7", "&", "7"),
        key('8', "Key 8", "8", "*", "8"), key('9', "Key 9", "9", "(", "9"), key('0', "Key 0", "0", ")", "0"),
        key('-', "Key -", "-", "_", "-"), key('=', "Key =", "=", "+", "=")}},
      {{key(kTab, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key('Q', "Key Q", "Q", "", "Q"),
        key('W', "Key W", "W", "", "W"), key('E', "Key E", "E", "", "E"), key('R', "Key R", "R", "", "R"),
        key('T', "Key T", "T", "", "T"), key('Y', "Key Y", "Y", "", "Y"), key('U', "Key U", "U", "", "U"),
        key('I', "Key I", "I", "", "I"), key('O', "Key O", "O", "", "O"), key('P', "Key P", "P", "", "P"),
        key('[', "Key [", "[", "{", "["), key(']', "Key ]", "]", "}", "]")}},
      {{other("Key Ctrl", "CONTROL", "Left Ctrl, Right Ctrl", 1.75f, kShift), key('A', "Key A", "A", "", "A"),
        key('S', "Key S", "S", "", "S"), key('D', "Key D", "D", "", "D"), key('F', "Key F", "F", "", "F"),
        key('G', "Key G", "G", "", "G"), key('H', "Key H", "H", "", "H"), key('J', "Key J", "J", "", "J"),
        key('K', "Key K", "K", "", "K"), key('L', "Key L", "L", "", "L"), key(';', "Key ;", ";", ":", ";"),
        key('\'', "Key '", "'", "\"", "'"), key(kReturn, "Key Return", "RETURN", "", "Return", 1.75f, kModifier)}},
      {{other("Key Shift", "SHIFT", "Left Shift, Right Shift", 2.25f, kShift), key('Z', "Key Z", "Z", "", "Z"),
        key('X', "Key X", "X", "", "X"), key('C', "Key C", "C", "", "C"), key('V', "Key V", "V", "", "V"),
        key('B', "Key B", "B", "", "B"), key('N', "Key N", "N", "", "N"), key('M', "Key M", "M", "", "M"),
        key(',', "Key ,", ",", "<", ","), key('.', "Key .", ".", ">", "."), key('/', "Key /", "/", "?", "/"),
        other("Key Shift", "SHIFT", "", plus ? 2.25f : 1.25f, kShift)}}};
  const MatrixKey space = key(kSpace, "Key Space", "", "", "Space", plus ? 5.5f : 6.25f);
  if (plus) {
    rows[1].keys.push_back(key(kDelete, "Key Delete", "DELETE", "", "Delete", 1.5f, kModifier));
    rows[2].keys.push_back(backslash(1.0f));
    rows.push_back({{lock("CAPS LOCK"), grave(), gap(1.0f), open_apple(), space, solid_apple(), left(), right(), down(),
                     up()}});
  } else {
    rows[1].keys.push_back(backslash(1.5f));
    rows[2].keys.push_back(grave());
    rows[4].keys.push_back(up());
    rows.push_back({{lock("ALPHA LOCK"), open_apple(), solid_apple(), gap(1.0f), space, gap(1.25f), left(), right(),
                     down()}});
  }
  // The keypad, on every row but the reset key's. The keys before it are 14.5 wide.
  const auto digit = [](char number, const char* control, const char* label, const char* host, float width = 1.0f) {
    return key(kSpecial | number, control, label, "", host, width);
  };
  const std::vector<std::vector<MatrixKey>> pad = {
      {digit('7', "Keypad 7", "7", "Keypad 7"), digit('8', "Keypad 8", "8", "Keypad 8"),
       digit('9', "Keypad 9", "9", "Keypad 9")},
      {digit('4', "Keypad 4", "4", "Keypad 4"), digit('5', "Keypad 5", "5", "Keypad 5"),
       digit('6', "Keypad 6", "6", "Keypad 6")},
      {digit('1', "Keypad 1", "1", "Keypad 1"), digit('2', "Keypad 2", "2", "Keypad 2"),
       digit('3', "Keypad 3", "3", "Keypad 3")},
      {digit('0', "Keypad 0", "0", "Keypad 0", 2.0f), digit('.', "Keypad .", ".", "Keypad .")},
      {digit('-', "Keypad -", "-", "Keypad -"),
       key(kEnter, "Keypad Enter", "ENTER", "", "Keypad Enter", 2.0f, kModifier)}};
  constexpr float kMainWidth = 14.5f;
  for (std::size_t row = 0; row < pad.size(); ++row) {
    auto& keys = rows[row + 1].keys;
    float width = 0.0f;
    for (const MatrixKey& each : keys) {
      width += each.width;
    }
    keys.push_back(gap(kMainWidth - width + kPadGap));
    keys.insert(keys.end(), pad[row].begin(), pad[row].end());
  }
  return rows;
}

// What the encoder makes of a key: the table of its ROM, Apple's 341-0035.
std::uint8_t encode(std::uint8_t code, bool shift, bool control) {
  if (code >= kSpecial || code == kReturn || code == kDelete) {
    return code;
  }
  if (code >= 'A' && code <= 'Z') {
    return control ? static_cast<std::uint8_t>(code & 0x1F) : code;
  }
  constexpr std::string_view kPlain = "1234567890-=[]\\`;',./";
  constexpr std::string_view kShifted = "!@#$%^&*()_+{}|~:\"<>?";
  if (control) {
    switch (code) {
    case '[':
    case ']':
      return static_cast<std::uint8_t>(code & 0x1F);
    case '\\':
      return shift ? 0x1C : kDelete;
    case '-':
      return shift ? 0x1F : code;
    case '1':
      return code;
    case '2':
      return shift ? 0 : code; // no code at all
    default:
      break;
    }
  }
  const std::size_t index = kPlain.find(static_cast<char>(code));
  return shift && index != std::string_view::npos ? static_cast<std::uint8_t>(kShifted[index]) : code;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool plus)
    : matrix_(controller, rows(plus)), shift_(matrix_.key_index("Key Shift")), control_(matrix_.key_index("Key Ctrl")),
      lock_(matrix_.key_index("Key Alpha Lock")), open_apple_(matrix_.key_index("Key Open Apple")),
      solid_apple_(matrix_.key_index("Key Solid Apple")), reset_(matrix_.key_index("Key Reset")) {}

void Keyboard::power_on() {
  code_ = 0;
  strobe_ = false;
  repeat_ = 0;
}

bool Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  const bool lock = matrix_.pressed(lock_);
  if (lock && !lock_held_) {
    locked_ = !locked_;
  }
  lock_held_ = lock;

  std::uint8_t fresh_code = 0;
  bool any = false;
  for (std::size_t line = 0; line < kLines; ++line) {
    const std::uint32_t down = matrix_.line(line);
    const std::uint32_t fresh = down & ~held_[line];
    held_[line] = down;
    any = any || down != 0;
    if (fresh != 0) {
      const std::size_t place = line * kCodesPerLine + static_cast<std::size_t>(std::countr_zero(fresh));
      fresh_code = encode(static_cast<std::uint8_t>(place), matrix_.pressed(shift_), matrix_.pressed(control_));
    }
  }
  if (fresh_code != 0) {
    code_ = fresh_code;
    strobe_ = true;
    repeat_ = kFirstRepeat;
    return true;
  }
  if (!any) {
    repeat_ = 0;
    return false;
  }
  if (repeat_ == 0 || --repeat_ > 0) {
    return false;
  }
  repeat_ = matrix_.pressed(solid_apple_) ? kFastRepeat : kRepeat;
  strobe_ = true;
  return true;
}

std::uint8_t Keyboard::data() const {
  return static_cast<std::uint8_t>((code_ & ~kSpecial) | (strobe_ ? 0x80 : 0));
}

std::uint8_t Keyboard::modifiers() const {
  constexpr int kStrobe = 0x01;
  constexpr int kShiftDown = 0x02;
  constexpr int kControlUp = 0x04;
  constexpr int kLockUp = 0x08;
  constexpr int kOpenAppleUp = 0x10;
  constexpr int kSolidAppleUp = 0x20;
  constexpr int kAlwaysSet = 0x40;
  int value = kAlwaysSet | (code_ & kSpecial);
  value |= strobe_ ? kStrobe : 0;
  value |= matrix_.pressed(shift_) ? kShiftDown : 0;
  value |= matrix_.pressed(control_) ? 0 : kControlUp;
  value |= locked_ ? 0 : kLockUp;
  value |= matrix_.pressed(open_apple_) ? 0 : kOpenAppleUp;
  value |= matrix_.pressed(solid_apple_) ? 0 : kSolidAppleUp;
  return static_cast<std::uint8_t>(value);
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("Apple3Keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("code", code_);
    archive.sync("strobe", strobe_);
    archive.sync("locked", locked_);
    archive.sync("lock_held", lock_held_);
    archive.sync("repeat", repeat_);
  });
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto bindings = MatrixKeyboard::bindings(rows(false));
  bindings.merge(MatrixKeyboard::bindings(rows(true)));
  return bindings;
}

} // namespace vitrine::cores::apple3
