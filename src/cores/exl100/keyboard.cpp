// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Raphael Nabet,Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ti/exelv.cpp (the X0..X7 input ports: each key's channel, bit and
//               legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/keyboard.h"

#include <array>
#include <string>

namespace vitrine::cores::exl100 {
namespace {

using emu::KeyCap;
using emu::KeyLegend;

constexpr const char* kUp = "\xE2\x86\x91";
constexpr const char* kDown = "\xE2\x86\x93";
constexpr const char* kLeft = "\xE2\x86\x90";
constexpr const char* kRight = "\xE2\x86\x92";
constexpr const char* kHomeArrow = "\xE2\x86\x96";
constexpr const char* kBackspaceSymbol = "\xE2\x8C\xAB";
constexpr const char* kEAcute = "\xC3\xA9";
constexpr const char* kEGrave = "\xC3\xA8";
constexpr const char* kCCedilla = "\xC3\xA7";
constexpr const char* kAGrave = "\xC3\xA0";

// MAME's exelv.cpp INPUT_PORTS_START(exelv), X0..X7: bit = channel - row * 8. The order here is
// the channel (scan) order; keyboard_rows() puts them where they sit on the machine.
const std::vector<KeySpec>& build_keys() {
  static const std::vector<KeySpec> kKeys = {
      // X0
      {0, "Key Z", "Z", "", false},
      {1, "Key Up", kUp, "", false},
      {2, "Key Right", kRight, "", false},
      {3, "Key Down", kDown, "", false},
      {4, "Key Left", kLeft, "", false},
      {5, "Key E", "E", "", false},
      {6, "Key Space", "SPACE", "", false},
      {7, "Key _", "_", "-", false},
      // X1
      {8, "Key CTL", "CTL", "", true},
      {9, "Key LOCK", "LOCK", "", true},
      {10, "Key X", "X", "", false},
      {11, "Key /", "/", ":", false},
      {12, "Key ESC", "ESC", "", true},
      {13, "Key R", "R", "", false},
      {14, "Key ?", "?", ",", false},
      {15, "Key FCT", "FCT", "", true},
      // X2
      {16, "Key TAB", "TAB", "", true},
      {17, "Key Home", kHomeArrow, "", false},
      {18, "Key V", "V", "", false},
      {19, "Key +", "+", "=", false},
      {20, "Key 1", "1", "&", false},
      {21, "Key 6", "6", "$", false},
      {22, "Key 8", "8", "!", false},
      {23, "Key 0", "0", kAGrave, false},
      // X3
      {24, "Key A", "A", "", false},
      {25, "Key Backspace", kBackspaceSymbol, "", true},
      {26, "Key C", "C", "", false},
      {27, "Key .", ".", ";", false},
      {28, "Key 2", "2", kEAcute, false},
      {29, "Key 3", "3", "\"", false},
      {30, "Key 9", "9", kCCedilla, false},
      {31, "Key #", "#", ")", false},
      // X4
      {32, "Key SHIFT", "SHIFT", "", true},
      {33, "Key O", "O", "", false},
      {34, "Key H", "H", "", false},
      {35, "Key <", "<", "[", false},
      {36, "Key T", "T", "", false},
      {37, "Key M", "M", "", false},
      {38, "Key N", "N", "", false},
      {39, "Key G", "G", "", false},
      // X5 (bit 5 unused)
      {40, "Key S", "S", "", false},
      {41, "Key U", "U", "", false},
      {42, "Key K", "K", "", false},
      {43, "Key >", ">", "]", false},
      {44, "Key Y", "Y", "", false},
      {46, "Key B", "B", "", false},
      {47, "Key D", "D", "", false},
      // X6
      {48, "Key W", "W", "", false},
      {49, "Key P", "P", "", false},
      {50, "Key J", "J", "", false},
      {51, "Key ~", "~", "^", false},
      {52, "Key 4", "4", "'", false},
      {53, "Key 7", "7", kEGrave, false},
      {54, "Key *", "*", "\\", false},
      {55, "Key F", "F", "", false},
      // X7
      {56, "Key Q", "Q", "", false},
      {57, "Key I", "I", "", false},
      {58, "Key L", "L", "", false},
      {59, "Key Enter", "ENTER", "", false},
      {60, "Key 5", "5", "(", false},
      {61, "Key %", "%", "@", false},
  };
  return kKeys;
}

const KeySpec& find_key(const std::string& control) {
  for (const auto& spec : matrix_keys()) {
    if (spec.control == control) {
      return spec;
    }
  }
  static const KeySpec kEmpty{};
  return kEmpty;
}

KeyCap cap(const char* control, float width = 1.0f) {
  const KeySpec& spec = find_key(control);
  KeyCap key;
  key.control = spec.control;
  key.label = spec.label;
  key.alt = spec.alt;
  key.width = width;
  key.modifier = spec.modifier;
  if (spec.alt.empty()) {
    key.legends = {{KeyLegend::Place::Main, spec.label}};
  } else {
    key.legends = {{KeyLegend::Place::Top, spec.alt}, {KeyLegend::Place::Main, spec.label}};
  }
  return key;
}

KeyCap gap(float width) {
  KeyCap key;
  key.width = width;
  return key;
}

} // namespace

const std::vector<KeySpec>& matrix_keys() { return build_keys(); }

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(5);
  // Row 1: ESC, the number row (with its second legends), #/), _/- and backspace.
  rows[0].keys = {cap("Key ESC", 1.25f), cap("Key 1"), cap("Key 2"), cap("Key 3"), cap("Key 4"), cap("Key 5"),
                  cap("Key 6"), cap("Key 7"), cap("Key 8"), cap("Key 9"), cap("Key 0"), cap("Key #"), cap("Key _"),
                  cap("Key Backspace", 1.5f)};
  // Row 2: TAB, the AZERTY top letter row, +/=, */\ and ENTER.
  rows[1].keys = {cap("Key TAB", 1.5f), cap("Key A"), cap("Key Z"), cap("Key E"), cap("Key R"), cap("Key T"),
                  cap("Key Y"), cap("Key U"), cap("Key I"), cap("Key O"), cap("Key P"), cap("Key +"), cap("Key *"),
                  cap("Key Enter", 1.5f)};
  // Row 3: CTL, the QSDF row, %/@, </[, then Home (upper-left arrow) and Up.
  rows[2].keys = {cap("Key CTL", 1.5f), cap("Key Q"), cap("Key S"), cap("Key D"), cap("Key F"), cap("Key G"),
                  cap("Key H"), cap("Key J"), cap("Key K"), cap("Key L"), cap("Key M"), cap("Key %"), cap("Key <"),
                  gap(0.5f), cap("Key Home"), cap("Key Up")};
  // Row 4: SHIFT, the WXCV row, the punctuation keys and Left/Down/Right.
  rows[3].keys = {cap("Key SHIFT", 1.75f), cap("Key W"), cap("Key X"), cap("Key C"), cap("Key V"), cap("Key B"),
                  cap("Key N"), cap("Key ?"), cap("Key ."), cap("Key /"), cap("Key >"), cap("Key ~"),
                  gap(0.5f), cap("Key Left"), cap("Key Down"), cap("Key Right")};
  // Row 5: LOCK, the wide SPACE bar and FCT.
  rows[4].keys = {cap("Key LOCK", 1.5f), cap("Key Space", 8.0f), cap("Key FCT", 1.5f)};
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> bindings = {
      {"Key ESC", "Escape"},
      {"Key TAB", "Tab"},
      {"Key Backspace", "Backspace"},
      {"Key Enter", "Return"},
      {"Key Space", "Space"},
      {"Key SHIFT", "Left Shift, Right Shift"},
      {"Key CTL", "Left Ctrl, Right Ctrl"},
      {"Key LOCK", "CapsLock"},
      {"Key FCT", "Right Alt"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
      {"Key Home", "Home"},
      {"Key _", "-"},
      {"Key +", "="},
      {"Key /", "/"},
      {"Key ?", ","},
      {"Key .", "."},
      {"Key #", "#"},
      {"Key <", "["},
      {"Key >", "]"},
      {"Key ~", "\\"},
      {"Key *", "', Keypad *"},
      {"Key %", ";"},
  };
  for (char c = 'A'; c <= 'Z'; ++c) {
    bindings[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = '0'; c <= '9'; ++c) {
    bindings[std::string("Key ") + c] = std::string(1, c);
  }
  return bindings;
}

// Exelvision's technical documentation (July 1986), "Correspondance joystick 0 et clavier": what is sent is the key's
// channel that has the same code. The button with up or down is not told from down or up, nor with left from right.
int stick_channel(unsigned contacts) {
  // (by up, down, left and right; a stick can't be pushed two ways at once, so up and left go first)
  constexpr int kUp = 1, kRight = 2, kDown = 3, kLeft = 4, kUpRight = 33, kDownRight = 34, kDownLeft = 35, kUpLeft = 36;
  constexpr int kFire = 6, kFireVertical = 7, kFireFalling = 38, kFireRising = 39;
  constexpr std::array<int, 12> kPad = {23, 20, 28, 29, 52, 60, 21, 53, 22, 30, 54, 31};
  const bool up = (contacts & 1) != 0, down = (contacts & 2) != 0 && !up;
  const bool left = (contacts & 4) != 0, right = (contacts & 8) != 0 && !left;
  if ((contacts & 16) != 0) {
    if (up || down) {
      return !left && !right ? kFireVertical : up == left ? kFireFalling : kFireRising;
    }
    return kFire;
  }
  if (up) {
    return left ? kUpLeft : right ? kUpRight : kUp;
  }
  if (down) {
    return left ? kDownLeft : right ? kDownRight : kDown;
  }
  if (left || right) {
    return left ? kLeft : kRight;
  }
  for (std::size_t i = 0; i < kPad.size(); ++i) {
    if ((contacts >> (5 + i) & 1) != 0) {
      return kPad[i];
    }
  }
  return -1;
}

} // namespace vitrine::cores::exl100
