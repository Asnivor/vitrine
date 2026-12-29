// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/fujitsu/fm7.cpp (fm7_key_list and modifier priority)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fm7/keyboard.h"

#include <algorithm>
#include <sstream>

namespace vitrine::cores::fm7 {
namespace {
constexpr const char* kRows = "PF1 PF2 PF3 PF4 PF5 #1 PF6 PF7 PF8 PF9 PF10 #1 BREAK\n"
                              "ESC 1 2 3 4 5 6 7 8 9 0 - ^ Yen BS #1 INS EL CLS #1 KP* KP/ KP+ KP-\n"
                              "TAB Q W E R T Y U I O P @ [ RETURN #1 DEL Up DUP #1 KP7 KP8 KP9 KP=\n"
                              "CTRL A S D F G H J K L ; : ] #2 Left HOME Right #1 KP4 KP5 KP6 KP,\n"
                              "SHIFT Z X C V B N M , . / _ RSHIFT #2 Down #2 KP1 KP2 KP3 KPENTER\n"
                              "#2 CAPS GRAPH SPACE KANA #6 KP0 KP.";

constexpr int kBreak = 82;
constexpr int kShift = 93, kRightShift = 94, kControl = 95, kGraph = 96, kCaps = 97, kKana = 98;
constexpr const char* kLabels[] = {
    "",     "ESC",   "1",     "2",      "3",       "4",     "5",    "6",    "7",   "8",   "9",   "0",   "-",
    "^",    "Yen",   "BS",    "TAB",    "Q",       "W",     "E",    "R",    "T",   "Y",   "U",   "I",   "O",
    "P",    "@",     "[",     "RETURN", "A",       "S",     "D",    "F",    "G",   "H",   "J",   "K",   "L",
    ";",    ":",     "]",     "Z",      "X",       "C",     "V",    "B",    "N",   "M",   ",",   ".",   "/",
    "_",    "SPACE", "KP*",   "KP/",    "KP+",     "KP-",   "KP7",  "KP8",  "KP9", "KP=", "KP4", "KP5", "KP6",
    "KP,",  "KP1",   "KP2",   "KP3",    "KPENTER", "KP0",   "KP.",  "INS",  "EL",  "CLS", "DEL", "DUP", "Up",
    "HOME", "Left",  "Down",  "Right",  "BREAK",   "PF1",   "PF2",  "PF3",  "PF4", "PF5", "PF6", "PF7", "PF8",
    "PF9",  "PF10",  "SHIFT", "RSHIFT", "CTRL",    "GRAPH", "CAPS", "KANA",
};

// Normal, Shift, Control, GRAPH, KANA, Shift KANA.
constexpr int kCodes[][6] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},     // no key
    {0x1b, 0x1b, 0x1b, 0x1b, 0x1b, 0x1b},     // ESC
    {0x31, 0x21, 0xf9, 0xf9, 0xc7, 0x00},     // 1
    {0x32, 0x22, 0xfa, 0xfa, 0xcc, 0x00},     // 2
    {0x33, 0x23, 0xfb, 0xfb, 0xb1, 0xa7},     // 3
    {0x34, 0x24, 0xfc, 0xfc, 0xb3, 0xa9},     // 4
    {0x35, 0x25, 0xf2, 0xf2, 0xb4, 0xaa},     // 5
    {0x36, 0x26, 0xf3, 0xf3, 0xb5, 0xab},     // 6
    {0x37, 0x27, 0xf4, 0xf4, 0xd4, 0xac},     // 7
    {0x38, 0x28, 0xf5, 0xf5, 0xd5, 0xad},     // 8
    {0x39, 0x29, 0xf6, 0xf6, 0xd6, 0xae},     // 9
    {0x30, 0x00, 0xf7, 0xf7, 0xdc, 0xa6},     // 0
    {0x2d, 0x3d, 0x1e, 0x8c, 0xce, 0x00},     // -
    {0x5e, 0x7e, 0x1c, 0x8b, 0xcd, 0x00},     // ^
    {0x5c, 0x7c, 0xf1, 0xf1, 0xb0, 0x00},     // Yen
    {0x08, 0x08, 0x08, 0x08, 0x08, 0x08},     // BS
    {0x09, 0x09, 0x09, 0x09, 0x09, 0x09},     // TAB
    {0x71, 0x51, 0x11, 0xfd, 0xc0, 0x00},     // Q
    {0x77, 0x57, 0x17, 0xf8, 0xc3, 0x00},     // W
    {0x65, 0x45, 0x05, 0xe4, 0xb2, 0xa8},     // E
    {0x72, 0x52, 0x12, 0xe5, 0xbd, 0x00},     // R
    {0x74, 0x54, 0x14, 0x9c, 0xb6, 0x00},     // T
    {0x79, 0x59, 0x19, 0x9d, 0xdd, 0x00},     // Y
    {0x75, 0x55, 0x15, 0xf0, 0xc5, 0x00},     // U
    {0x69, 0x49, 0x09, 0xe8, 0xc6, 0x00},     // I
    {0x6f, 0x4f, 0x0f, 0xe9, 0xd7, 0x00},     // O
    {0x70, 0x50, 0x10, 0x8d, 0xbe, 0x00},     // P
    {0x40, 0x60, 0x00, 0x8a, 0xde, 0x00},     // @
    {0x5b, 0x7b, 0x1b, 0xed, 0xdf, 0xa2},     // [
    {0x0d, 0x0d, 0x00, 0x0d, 0x0d, 0x0d},     // RETURN
    {0x61, 0x41, 0x01, 0x95, 0xc1, 0x00},     // A
    {0x73, 0x53, 0x13, 0x96, 0xc4, 0x00},     // S
    {0x64, 0x44, 0x04, 0xe6, 0xbc, 0x00},     // D
    {0x66, 0x46, 0x06, 0xe7, 0xca, 0x00},     // F
    {0x67, 0x47, 0x07, 0x9e, 0xb7, 0x00},     // G
    {0x68, 0x48, 0x08, 0x9f, 0xb8, 0x00},     // H
    {0x6a, 0x4a, 0x0a, 0xea, 0xcf, 0x00},     // J
    {0x6b, 0x4b, 0x0b, 0xeb, 0xc9, 0x00},     // K
    {0x6c, 0x4c, 0x0c, 0x8e, 0xd8, 0x00},     // L
    {0x3b, 0x2b, 0x00, 0x99, 0xda, 0x00},     // ;
    {0x3a, 0x2a, 0x00, 0x94, 0xb9, 0x00},     // :
    {0x5d, 0x7d, 0x1d, 0xec, 0xd1, 0xa3},     // ]
    {0x7a, 0x5a, 0x1a, 0x80, 0xc2, 0xaf},     // Z
    {0x78, 0x58, 0x18, 0x81, 0xbb, 0x00},     // X
    {0x63, 0x43, 0x03, 0x82, 0xbf, 0x00},     // C
    {0x76, 0x56, 0x16, 0x83, 0xcb, 0x00},     // V
    {0x62, 0x42, 0x02, 0x84, 0xba, 0x00},     // B
    {0x6e, 0x4e, 0x0e, 0x85, 0xd0, 0x00},     // N
    {0x6d, 0x4d, 0x0d, 0x86, 0xd3, 0x00},     // M
    {0x2c, 0x3c, 0x00, 0x87, 0xc8, 0xa4},     // ,
    {0x2e, 0x3e, 0x00, 0x88, 0xd9, 0xa1},     // .
    {0x2f, 0x3f, 0x00, 0x97, 0xd2, 0xa5},     // /
    {0x22, 0x5f, 0x1f, 0xe0, 0xdb, 0x00},     // _
    {0x20, 0x20, 0x20, 0x20, 0x20, 0x20},     // SPACE
    {0x2a, 0x2a, 0x00, 0x98, 0x2a, 0x2a},     // KP*
    {0x2f, 0x2f, 0x00, 0x91, 0x2f, 0x2f},     // KP/
    {0x2b, 0x2b, 0x00, 0x99, 0x2b, 0x2b},     // KP+
    {0x2d, 0x2d, 0x00, 0xee, 0x2d, 0x2d},     // KP-
    {0x37, 0x37, 0x00, 0xe1, 0x37, 0x37},     // KP7
    {0x38, 0x38, 0x00, 0xe2, 0x38, 0x38},     // KP8
    {0x39, 0x39, 0x00, 0xe3, 0x39, 0x39},     // KP9
    {0x3d, 0x3d, 0x00, 0xef, 0x3d, 0x3d},     // KP=
    {0x34, 0x34, 0x00, 0x93, 0x34, 0x34},     // KP4
    {0x35, 0x35, 0x00, 0x8f, 0x35, 0x35},     // KP5
    {0x36, 0x36, 0x00, 0x92, 0x36, 0x36},     // KP6
    {0x2c, 0x2c, 0x00, 0x00, 0x2c, 0x2c},     // KP,
    {0x31, 0x31, 0x00, 0x9a, 0x31, 0x31},     // KP1
    {0x32, 0x32, 0x00, 0x90, 0x32, 0x32},     // KP2
    {0x33, 0x33, 0x00, 0x9b, 0x33, 0x33},     // KP3
    {0x0d, 0x0d, 0x00, 0x0d, 0x0d, 0x0d},     // KPENTER
    {0x30, 0x30, 0x00, 0x00, 0x30, 0x30},     // KP0
    {0x2e, 0x2e, 0x00, 0x2e, 0x2e, 0x2e},     // KP.
    {0x12, 0x12, 0x00, 0x12, 0x12, 0x12},     // INS
    {0x05, 0x05, 0x00, 0x05, 0x05, 0x05},     // EL
    {0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x0c},     // CLS
    {0x7f, 0x7f, 0x00, 0x7f, 0x7f, 0x7f},     // DEL
    {0x11, 0x11, 0x00, 0x11, 0x11, 0x11},     // DUP
    {0x1e, 0x19, 0x00, 0x1e, 0x1e, 0x19},     // Up
    {0x0b, 0x0b, 0x00, 0x0b, 0x0b, 0x0b},     // HOME
    {0x1d, 0x02, 0x00, 0x1d, 0x1d, 0x02},     // Left
    {0x1f, 0x1a, 0x00, 0x1f, 0x1f, 0x1a},     // Down
    {0x1c, 0x06, 0x00, 0x1c, 0x1c, 0x16},     // Right
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},     // BREAK
    {0x101, 0x00, 0x101, 0x101, 0x101, 0x00}, // PF1
    {0x102, 0x00, 0x102, 0x102, 0x102, 0x00}, // PF2
    {0x103, 0x00, 0x103, 0x103, 0x103, 0x00}, // PF3
    {0x104, 0x00, 0x104, 0x104, 0x104, 0x00}, // PF4
    {0x105, 0x00, 0x105, 0x105, 0x105, 0x00}, // PF5
    {0x106, 0x00, 0x106, 0x106, 0x106, 0x00}, // PF6
    {0x107, 0x00, 0x107, 0x107, 0x107, 0x00}, // PF7
    {0x108, 0x00, 0x108, 0x108, 0x108, 0x00}, // PF8
    {0x109, 0x00, 0x109, 0x109, 0x109, 0x00}, // PF9
    {0x10a, 0x00, 0x10a, 0x10a, 0x10a, 0x00}, // PF10
};
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool av) : av_(av) {
  for (std::size_t i = 1; i < std::size(kLabels); ++i) {
    buttons_[i] = controller.add_button(std::string("Key ") + kLabels[i], "Keyboard");
  }
  if (av_) {
    int index = 0;
    for (const std::string player : {"P1", "P2"}) {
      for (const auto* button : {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"}) {
        pads_[index++] = controller.add_button(player + " " + button, player);
      }
    }
  }
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  std::vector<emu::KeyboardRow> rows;
  std::istringstream keyboard(kRows);
  std::string line;
  while (std::getline(keyboard, line)) {
    auto& row = rows.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      auto& key = row.keys.emplace_back();
      if (label.starts_with('#')) {
        key.width = static_cast<float>(label[1] - '0');
        continue;
      }
      key.control = "Key " + label;
      key.label = label.starts_with("KP") ? label.substr(2) : label == "RSHIFT" ? "SHIFT" : label;
      key.modifier =
          label == "CTRL" || label.ends_with("SHIFT") || label == "KANA" || label == "CAPS" || label == "GRAPH";
      key.sticky = key.modifier && label != "CAPS" && label != "KANA";
      key.accent = label == "BREAK" || label.starts_with("PF");
      key.width = label == "SPACE"                                ? 7.0f
                  : label == "RETURN" || label.ends_with("SHIFT") ? 2.0f
                  : key.modifier || key.accent                    ? 1.5f
                                                                  : 1.0f;
      if (label.size() == 1 && label.front() >= '1' && label.front() <= '9') {
        key.alt = std::string(1, static_cast<char>(label.front() ^ 0x10));
      } else if (label == ":") {
        key.alt = "*";
      } else if (label == ";") {
        key.alt = "+";
      }
    }
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> bindings{{"Key RETURN", "Return"},
                                              {"Key SPACE", "Space"},
                                              {"Key SHIFT", "Left Shift"},
                                              {"Key RSHIFT", "Right Shift"},
                                              {"Key CTRL", "Left Ctrl, Right Ctrl"},
                                              {"Key CAPS", "CapsLock"},
                                              {"Key GRAPH", "Left Alt"},
                                              {"Key ESC", "Escape"},
                                              {"Key TAB", "Tab"},
                                              {"Key BREAK", "End"},
                                              {"Key KANA", "Right Alt"},
                                              {"Key BS", "Backspace"},
                                              {"Key DEL", "Delete"},
                                              {"Key KPENTER", "Keypad Enter"},
                                              {"Key :", "'"},
                                              {"Key ^", "="},
                                              {"Key @", "["},
                                              {"Key [", "]"},
                                              {"Key ]", "\\"},
                                              {"Key Yen", "`"},
                                              {"Key HOME", "Home"},
                                              {"Key CLS", "PrintScreen"},
                                              {"Key INS", "Insert"},
                                              {"Key EL", "PageUp"},
                                              {"Key DUP", "PageDown"},
                                              {"Key _", "NonUSBackslash"}};
  for (char label : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-;.,/")) {
    bindings[std::string("Key ") + label] = std::string(1, label);
  }
  for (const std::string label :
       {"Up", "Down", "Left", "Right", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"}) {
    bindings[(label.starts_with('F') ? "Key P" : "Key ") + label] = label;
  }
  for (char label : std::string("0123456789+-*/.=,")) {
    bindings[std::string("Key KP") + label] = std::string("Keypad ") + label;
  }
  return bindings;
}

bool Keyboard::breaking() const { return held_[kBreak] != 0; }

int Keyboard::sample(const emu::InputFrame& input) {
  sticks_.fill(0xFF);
  if (av_) {
    for (int bit = 0; bit < 12; ++bit) {
      if (input.pressed(pads_[bit])) {
        sticks_[bit / 6] &= static_cast<std::uint8_t>(~(1 << (bit % 6)));
      }
    }
  }
  int pressed = 0, scan = 0;
  for (int index = 1; index <= kKana; ++index) {
    const bool down = input.pressed(buttons_[index]);
    if (down && held_[index] == 0) {
      if (index == kCaps) {
        caps_ = !caps_;
      } else if (index == kKana) {
        kana_ = !kana_;
      } else if (index < kShift) {
        pressed = index;
      }
    }
    if (down != (held_[index] != 0)) {
      constexpr int kModifiers[] = {0x53, 0x54, 0x52, 0x56, 0x55, 0x5A};
      const int code = index >= kShift ? kModifiers[index - kShift] : index >= kBreak ? index + 10 : index;
      scan = code | (down ? 0 : 128);
    }
    held_[index] = down;
  }
  // MAME machine_reset gives 700 ms initial delay and 70 ms repeat.
  if (pressed != 0) {
    repeat_ = pressed;
    delay_ = initial_;
  } else if (repeating_ && held_[repeat_] != 0 && --delay_ == 0) {
    pressed = repeat_;
    delay_ = interval_;
  }
  bool shift = held_[kShift] != 0 || held_[kRightShift] != 0;
  constexpr int kScanMode = 2;
  if (format_ == kScanMode) {
    return scan;
  }
  if (kana_) {
    return kCodes[pressed][shift ? 5 : 4];
  }
  const int normal = kCodes[pressed][0];
  if (caps_ && normal >= 'a' && normal <= 'z') {
    shift = !shift;
  }
  return kCodes[pressed][held_[kControl] != 0 ? 2 : held_[kGraph] != 0 ? 3 : shift ? 1 : 0];
}

void Keyboard::reset_encoder() {
  command_ = -1;
  remaining_ = responses_ = repeat_ = delay_ = 0;
  acknowledge_ = 0;
  format_ = screen_ = 0;
  initial_ = 42;
  interval_ = 4;
  repeating_ = true;
}

// MAME av_key_encoder_w gives ACK five microseconds after each byte.
// The AV type A monitor calls the transfer loop in CG bank 3 at DF79.
void Keyboard::transmit(std::uint8_t data, std::int64_t now) {
  enum Command {
    kFormat,
    kReadFormat,
    kLamps,
    kReadLamps,
    kRepeat,
    kRate,
    kClock = 0x80,
    kDigitise,
    kScreen,
    kReadScreen,
    kBrightness
  };
  acknowledge_ = now + 10;
  if (remaining_ == 0) {
    command_ = data;
    responses_ = 0;
    switch (command_) {
    case kReadFormat:
    case kReadLamps:
    case kReadScreen:
      reply_[0] = command_ == kReadFormat   ? format_
                  : command_ == kReadScreen ? screen_
                                            : static_cast<std::uint8_t>((caps_ ? 1 : 0) | (kana_ ? 2 : 0));
      responses_ = 1;
      break;
    case kRate:
      remaining_ = 2;
      break;
    case kFormat:
    case kLamps:
    case kRepeat:
    case kClock:
    case kScreen:
    case kDigitise:
    case kBrightness:
      remaining_ = 1;
      break;
    }
    return;
  }
  --remaining_;
  switch (command_) {
  case kFormat:
    format_ = data;
    break;
  case kLamps:
    caps_ = (data & 1) != 0;
    kana_ = (data & 2) != 0;
    break;
  case kRepeat:
    repeating_ = data != 0;
    break;
  case kRate:
    (remaining_ == 1 ? initial_ : interval_) = std::max(1, (data * 6 + 5) / 10);
    break;
  case kScreen:
    screen_ = data;
    break;
  case kClock:
    if (data == 1) {
      command_ = -1;
      remaining_ = 7;
    } else {
      reply_ = clock_;
      responses_ = 7;
    }
    break;
  case -1:
    clock_[6 - remaining_] = data;
    break;
  }
}

std::uint8_t Keyboard::status(std::int64_t now) const {
  return 0x7E | (responses_ == 0 ? 128 : 0) | (now >= acknowledge_ ? 1 : 0);
}

std::uint8_t Keyboard::receive(bool effects) {
  if (responses_ == 0) {
    return 255;
  }
  const auto data = reply_[command_ == 0x80 ? 7 - responses_ : 0];
  if (effects) {
    --responses_;
  }
  return data;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
    archive.sync("repeat", repeat_);
    archive.sync("delay", delay_);
    archive.sync("initial", initial_);
    archive.sync("interval", interval_);
    archive.sync("command", command_);
    archive.sync("remaining", remaining_);
    archive.sync("responses", responses_);
    archive.sync("repeating", repeating_);
    archive.sync("acknowledge", acknowledge_);
    archive.sync("format", format_);
    archive.sync("screen", screen_);
    archive.sync_array("clock", std::span(clock_));
    archive.sync_array("reply", std::span(reply_));
  });
}
} // namespace vitrine::cores::fm7
