// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:AJR
// Derived from: MAME @ db241df3f0 src/mame/sanyo/mbc55x_kbd.cpp (where each key is in the matrix, and its characters)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mbc55x/keyboard.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <iterator>

namespace vitrine::cores::mbc55x {
namespace {

constexpr int kModifiers = 12; // a line of the table's own: these keys have wires to themselves
constexpr int kShiftBits = 0x03;
constexpr int kControlBit = 0x04;

constexpr int kBitClocks = 65; // 1200 baud, in clocks of 78.67 kHz
constexpr int kEnd = 0;        // a key that sends nothing

// What a key sends. The graphic characters are those that the manual's pictures of the keyboard show (pages 1-18 and
// 1-19), each of which is on one key.
struct Codes {
  int line;
  int bit;
  int plain;
  int shifted;
  int graphic = kEnd;
  int graphic_shift = kEnd;
  int graphic_control = kEnd;
};

constexpr Codes kCodes[] = {
    // the function keys
    {0, 0, 0x10, 0x15},
    {1, 0, 0x11, 0x16},
    {2, 0, 0x12, 0x17},
    {3, 0, 0x13, 0x18},
    {4, 0, 0x14, 0x19},
    // 1 to the backslash
    {0, 6, 0x1B, 0x1B, 0x1B, 0x1B, 0x1B},
    {0, 4, '1', '!', 0xC7, kEnd, 0xF9},
    {1, 4, '2', '@', 0xC6, kEnd, 0xFA},
    {2, 4, '3', '#', 0xB1, 0xA7, 0xFB},
    {3, 4, '4', '$', 0xB3, 0xA9, 0xFC},
    {4, 4, '5', '%', 0xB4, 0xAA, 0xF2},
    {5, 4, '6', '^', 0xB5, 0xAB, 0xF3},
    {6, 4, '7', '&', 0xD4, 0xAC, 0xF4},
    {7, 4, '8', '*', 0xD5, 0xAD, 0xF5},
    {8, 4, '9', '(', 0xD6, 0xAE, 0xF6},
    {9, 4, '0', ')', 0xDC, 0xA6, 0xF7},
    {10, 4, '-', '_', 0xCE, kEnd, 0x8C},
    {11, 4, '=', '+', 0xCD, kEnd, 0x8B},
    {0, 7, '\\', '|', 0xB0, kEnd, 0xF1},
    {1, 7, 0x08, 0x08, 0x08, 0x08, 0x08},
    {2, 7, 0x7F, 0x07, 0x7F, 0x07, 0x7F},
    // Q to ]
    {1, 6, 0x09, 0x05, 0x09, 0x05, 0x09},
    {0, 3, 'q', 'Q', 0xC0, kEnd, 0x9C},
    {1, 3, 'w', 'W', 0xC3, kEnd, 0x9D},
    {2, 3, 'e', 'E', 0xB2, 0xA8, 0xE4},
    {3, 3, 'r', 'R', 0xBD, kEnd, 0xE5},
    {4, 3, 't', 'T', 0xB6, kEnd, 0x96},
    {5, 3, 'y', 'Y', 0xDD, kEnd, 0x95},
    {6, 3, 'u', 'U', 0xC5, kEnd, 0xF0},
    {7, 3, 'i', 'I', 0xCC, kEnd, 0xE8},
    {8, 3, 'o', 'O', 0xD7, kEnd, 0xE9},
    {9, 3, 'p', 'P', 0xBE, kEnd, 0x8D},
    {10, 3, '[', '{', 0xDE, kEnd, 0x8A},
    {11, 3, ']', '}', 0xDF, 0xA2, 0xED},
    {2, 6, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D},
    // A to `
    {0, 2, 'a', 'A', 0xC1, kEnd, 0x9E},
    {1, 2, 's', 'S', 0xC4, kEnd, 0x9F},
    {2, 2, 'd', 'D', 0xBC, kEnd, 0xE6},
    {3, 2, 'f', 'F', 0xCA, kEnd, 0xE7},
    {4, 2, 'g', 'G', 0xB7, kEnd, 0xEF},
    {5, 2, 'h', 'H', 0xB8, kEnd, 0xEE},
    {6, 2, 'j', 'J', 0xCF, kEnd, 0xEA},
    {7, 2, 'k', 'K', 0xC9, kEnd, 0xEB},
    {8, 2, 'l', 'L', 0xD8, kEnd, 0x8E},
    {9, 2, ';', ':', 0xDA, kEnd, 0x89},
    {10, 2, '\'', '"', 0xB9, kEnd, 0x94},
    {11, 2, '`', '~', 0xD1, 0xA3, 0xEC},
    // Z to *
    {0, 1, '<', '>'},
    {1, 1, 'z', 'Z', 0xC2, 0xAF, 0x80},
    {2, 1, 'x', 'X', 0xBB, kEnd, 0x81},
    {3, 1, 'c', 'C', 0xBF, kEnd, 0x82},
    {4, 1, 'v', 'V', 0xCB, kEnd, 0x83},
    {5, 1, 'b', 'B', 0xBA, kEnd, 0x84},
    {6, 1, 'n', 'N', 0xD0, kEnd, 0x85},
    {7, 1, 'm', 'M', 0xD3, kEnd, 0x86},
    {8, 1, ',', ',', 0xC8, 0xA4, 0x87},
    {9, 1, '.', '.', 0xD9, 0xA1, 0x88},
    {10, 1, '/', '?', 0xD2, 0xA5, 0x97},
    {11, 1, '*', '*', 0xDB, kEnd, 0xE0},
    {1, 5, ' ', ' ', ' ', ' ', ' '},
    // the keypad
    {5, 0, '=', '=', '=', '=', 0x98},
    {6, 0, '/', '/', '/', '/', 0x92},
    {7, 0, '*', '*', '*', '*', 0x99},
    {8, 0, 0x03, 0x03, 0x03, 0x03, 0x03},
    {7, 6, '7', '7', kEnd, '7', 0xE1},
    {8, 6, '8', '8', kEnd, '8', 0xE2},
    {9, 6, '9', '9', kEnd, '9', 0xE3},
    {9, 0, '-', '-', '-', '-', 0xF8},
    {4, 6, '4', '4', kEnd, '4', 0x93},
    {5, 6, '5', '5', kEnd, '5', 0x8F},
    {6, 6, '6', '6', kEnd, '6', 0x91},
    {10, 0, '+', '+', '+', '+', 0xFD},
    {7, 5, '1', '1', kEnd, '1', 0x9A},
    {8, 5, '2', '2', kEnd, '2', 0x90},
    {9, 5, '3', '3', kEnd, '3', 0x9B},
    {11, 0, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D},
    {4, 5, '0', '0', '0', '0', 0xFE},
    {5, 5, '0', '0', '0', '0', kEnd},
    {6, 5, '.', '.', '.', '.', 0xFF},
};

// The keypad's other characters, which the ROM turns into the PC's keys of those names.
struct Cursor {
  int line;
  int bit;
  int code;
};
constexpr Cursor kCursor[] = {
    {4, 6, 0x1C}, {6, 6, 0x1D}, {8, 6, 0x1E}, {5, 6, 0x1F}, // left, right, up, down
    {7, 6, 0x0B}, {9, 6, 0x04}, {9, 5, 0x02}, {7, 5, 0x0A}, // home, page up, page down, line feed
};

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kGrey = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  constexpr MatrixKey kGap{.width = 0.5F};
  return {
      {{{"Key PF1", "PF1", "PF6", "", 0, 0, "F1", 1.0F, kGrey},
        kGap,
        {"Key Esc", "ESC", "", "", 0, 6, "Escape", 1.0F, kGrey},
        {"Key 1", "1", "!", "", 0, 4, "1"},
        {"Key 2", "2", "@", "", 1, 4, "2"},
        {"Key 3", "3", "#", "", 2, 4, "3"},
        {"Key 4", "4", "$", "", 3, 4, "4"},
        {"Key 5", "5", "%", "", 4, 4, "5"},
        {"Key 6", "6", "^", "", 5, 4, "6"},
        {"Key 7", "7", "&", "", 6, 4, "7"},
        {"Key 8", "8", "*", "", 7, 4, "8"},
        {"Key 9", "9", "(", "", 8, 4, "9"},
        {"Key 0", "0", ")", "", 9, 4, "0"},
        {"Key Minus", "-", "_", "", 10, 4, "-"},
        {"Key Equals", "=", "+", "", 11, 4, "="},
        {"Key Backslash", "\\", "|", "", 0, 7, "\\"},
        {"Key Backspace", "\u2190", "", "", 1, 7, "Backspace", 1.0F, kGrey},
        {"Key Delete", "DEL", "INS", "", 2, 7, "Delete", 1.0F, kGrey},
        kGap,
        {"Keypad Equals", "=", "", "", 5, 0, "Application"},
        {"Keypad Slash", "/", "", "", 6, 0, "Keypad /"},
        {"Keypad Asterisk", "*", "", "", 7, 0, "Keypad *"},
        {"Key Break", "BREAK", "", "", 8, 0, "Pause", 1.0F, kGrey}}},
      {{{"Key PF2", "PF2", "PF7", "", 1, 0, "F2", 1.0F, kGrey},
        kGap,
        {"Key Tab", "TAB", "", "", 1, 6, "Tab", 1.5F, kGrey},
        {"Key Q", "Q", "", "", 0, 3, "Q"},
        {"Key W", "W", "", "", 1, 3, "W"},
        {"Key E", "E", "", "", 2, 3, "E"},
        {"Key R", "R", "", "", 3, 3, "R"},
        {"Key T", "T", "", "", 4, 3, "T"},
        {"Key Y", "Y", "", "", 5, 3, "Y"},
        {"Key U", "U", "", "", 6, 3, "U"},
        {"Key I", "I", "", "", 7, 3, "I"},
        {"Key O", "O", "", "", 8, 3, "O"},
        {"Key P", "P", "", "", 9, 3, "P"},
        {"Key Left Bracket", "[", "{", "", 10, 3, "["},
        {"Key Right Bracket", "]", "}", "", 11, 3, "]"},
        {.width = 2.5F},
        kGap,
        {"Keypad 7", "7", "\u2196", "", 7, 6, "Keypad 7,Home"},
        {"Keypad 8", "8", "\u2191", "", 8, 6, "Keypad 8,Up"},
        {"Keypad 9", "9", "PGUP", "", 9, 6, "Keypad 9,PageUp"},
        {"Keypad Minus", "-", "", "", 9, 0, "Keypad -"}}},
      {{{"Key PF3", "PF3", "PF8", "", 2, 0, "F3", 1.0F, kGrey},
        kGap,
        {"Key Ctrl", "CTRL", "", "", kModifiers, 2, "Left Ctrl", 1.75F, kShift},
        {"Key A", "A", "", "", 0, 2, "A"},
        {"Key S", "S", "", "", 1, 2, "S"},
        {"Key D", "D", "", "", 2, 2, "D"},
        {"Key F", "F", "", "", 3, 2, "F"},
        {"Key G", "G", "", "", 4, 2, "G"},
        {"Key H", "H", "", "", 5, 2, "H"},
        {"Key J", "J", "", "", 6, 2, "J"},
        {"Key K", "K", "", "", 7, 2, "K"},
        {"Key L", "L", "", "", 8, 2, "L"},
        {"Key Semicolon", ";", ":", "", 9, 2, ";"},
        {"Key Apostrophe", "'", "\"", "", 10, 2, "'"},
        {"Key Backquote", "`", "~", "", 11, 2, "`"},
        {"Key Return", "\u21B5", "", "", 2, 6, "Return", 2.25F, kGrey},
        kGap,
        {"Keypad 4", "4", "\u2190", "", 4, 6, "Keypad 4,Left"},
        {"Keypad 5", "5", "\u2193", "", 5, 6, "Keypad 5,Down"},
        {"Keypad 6", "6", "\u2192", "", 6, 6, "Keypad 6,Right"},
        {"Keypad Plus", "+", "", "", 10, 0, "Keypad +"}}},
      {{{"Key PF4", "PF4", "PF9", "", 3, 0, "F4", 1.0F, kGrey},
        kGap,
        {"Key Left Shift", "SHIFT", "", "", kModifiers, 0, "Left Shift", 1.5F, kShift},
        {"Key Less Than", "<", ">", "", 0, 1, "NonUSBackslash"},
        {"Key Z", "Z", "", "", 1, 1, "Z"},
        {"Key X", "X", "", "", 2, 1, "X"},
        {"Key C", "C", "", "", 3, 1, "C"},
        {"Key V", "V", "", "", 4, 1, "V"},
        {"Key B", "B", "", "", 5, 1, "B"},
        {"Key N", "N", "", "", 6, 1, "N"},
        {"Key M", "M", "", "", 7, 1, "M"},
        {"Key Comma", ",", "", "", 8, 1, ","},
        {"Key Period", ".", "", "", 9, 1, "."},
        {"Key Slash", "/", "?", "", 10, 1, "/"},
        {"Key Asterisk", "*", "", "", 11, 1, "#"},
        {"Key Right Shift", "SHIFT", "", "", kModifiers, 1, "Right Shift", 1.5F, kShift},
        {"Key Num Lock", "NUM", "LOCK", "", 0, 5, "Numlock", 1.0F, kGrey},
        kGap,
        {"Keypad 1", "1", "", "", 7, 5, "Keypad 1"},
        {"Keypad 2", "2", "", "", 8, 5, "Keypad 2"},
        {"Keypad 3", "3", "PGDN", "", 9, 5, "Keypad 3,PageDown"},
        {"Keypad Enter", "\u21B5", "", "", 11, 0, "Keypad Enter", 1.0F, kGrey}}},
      {{{"Key PF5", "PF5", "PF10", "", 4, 0, "F5", 1.0F, kGrey},
        kGap,
        {.width = 0.75F},
        {"Key Lock", "CAPS", "LOCK", "", 2, 5, "CapsLock", 1.75F, kGrey},
        {"Key Space", "", "", "", 1, 5, "Space", 9.0F},
        {"Key Graph", "GRAPH", "", "", 3, 5, "Left Alt", 1.75F, kGrey},
        {.width = 2.75F},
        kGap,
        {"Keypad 0", "0", "", "", 4, 5, "Keypad 0"},
        {"Keypad 00", "00", "", "", 5, 5, "ScrollLock"},
        {"Keypad Period", ".", "", "", 6, 5, "Keypad ."}}},
  };
}

Keyboard::Keyboard(emu::ControllerDefinition& controller) : keys_(controller, keyboard_rows()) {}

void Keyboard::reset() {
  down_.fill(0xFF); // a key held at the start sends nothing until it is pressed again
  capitals_ = false;
  cursor_keys_ = false;
  graphics_ = false;
  held_line_ = -1;
  bits_left_ = 0;
  scan_clocks_ = 0;
  again_ = 0;
}

bool Keyboard::line() const { return bits_left_ == 0 || (frame_ & 1) != 0; }

void Keyboard::clock() {
  constexpr int kScanClocks = 393; // 5 ms, a guess
  if (bits_left_ > 0) {
    if (--bit_clocks_ == 0) {
      frame_ >>= 1;
      --bits_left_;
      bit_clocks_ = kBitClocks;
    }
  } else if (again_ != 0) {
    const int code = again_;
    again_ = 0;
    send(code, false);
  }
  if (++scan_clocks_ >= kScanClocks) {
    scan_clocks_ = 0;
    scan();
  }
}

void Keyboard::scan() {
  constexpr int kScanMs = 5;
  constexpr int kFirstMs = 720;
  if (bits_left_ > 0 || again_ != 0) {
    return;
  }
  for (int line = 0; line < kLines; ++line) {
    const auto now = static_cast<std::uint8_t>(keys_.line(static_cast<std::size_t>(line)));
    auto& before = down_[static_cast<std::size_t>(line)];
    const int fresh = now & ~before;
    before = static_cast<std::uint8_t>(before & now);
    if (fresh != 0) {
      const int bit = std::countr_zero(static_cast<unsigned>(fresh));
      before = static_cast<std::uint8_t>(before | 1 << bit);
      until_repeat_ = kFirstMs;
      press(line, bit);
      return;
    }
  }
  if (held_line_ < 0) {
    return;
  }
  if ((keys_.line(static_cast<std::size_t>(held_line_)) >> held_bit_ & 1) == 0) {
    held_line_ = -1;
    return;
  }
  until_repeat_ -= kScanMs;
  if (until_repeat_ <= 0) {
    constexpr int kRepeatMs = 57;
    constexpr int kCursorRepeatMs = 80;
    const bool cursor = cursor_keys_ && std::ranges::any_of(kCursor, [&](const Cursor& key) {
                          return key.line == held_line_ && key.bit == held_bit_;
                        });
    until_repeat_ += cursor ? kCursorRepeatMs : kRepeatMs;
    send_key();
  }
}

void Keyboard::press(int line, int bit) {
  held_line_ = -1;
  if (bit == 5 && line == 0) {
    cursor_keys_ = !cursor_keys_;
  } else if (bit == 5 && line == 2) {
    capitals_ = !capitals_;
  } else if (bit == 5 && line == 3) {
    graphics_ = !graphics_;
  } else {
    held_line_ = line;
    held_bit_ = bit;
    send_key();
  }
}

void Keyboard::send_key() {
  const auto here = [this](const auto& key) { return key.line == held_line_ && key.bit == held_bit_; };
  const std::uint32_t modifiers = keys_.line(kModifiers);
  const bool shift = (modifiers & kShiftBits) != 0;
  const bool control = (modifiers & kControlBit) != 0;
  const auto* const key = std::ranges::find_if(kCodes, here);
  if (key == std::end(kCodes)) {
    return;
  }
  int code = shift ? key->shifted : key->plain;
  bool odd = control;
  if (graphics_ && key->graphic_control != kEnd && code >= ' ') {
    code = control ? key->graphic_control : shift ? key->graphic_shift : key->graphic;
    odd = false; // these are characters of their own
  } else if (capitals_ && code >= 'a' && code <= 'z') {
    code -= 'a' - 'A';
  }
  if (const auto* const cursor = std::ranges::find_if(kCursor, here); cursor_keys_ && cursor != std::end(kCursor)) {
    code = cursor->code;
  }
  if (code == kEnd) {
    return;
  }
  send(code, odd);
  constexpr int kDoubleLine = 5;
  if (held_line_ == kDoubleLine && held_bit_ == 5) {
    again_ = code;
  }
}

void Keyboard::send(int code, bool control) {
  constexpr int kStops = 0xC00;
  constexpr int kFrameBits = 12;
  const bool odd_ones = std::popcount(static_cast<unsigned>(code)) % 2 != 0;
  frame_ = static_cast<std::uint16_t>(kStops | (odd_ones != control ? 0x200 : 0) | code << 1);
  bits_left_ = kFrameBits;
  bit_clocks_ = kBitClocks;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("mbc55x_keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync("capitals", capitals_);
    archive.sync("cursor_keys", cursor_keys_);
    archive.sync("graphics", graphics_);
    archive.sync("held_line", held_line_);
    archive.sync("held_bit", held_bit_);
    archive.sync("until_repeat", until_repeat_);
    archive.sync("frame", frame_);
    archive.sync("bits_left", bits_left_);
    archive.sync("bit_clocks", bit_clocks_);
    archive.sync("scan_clocks", scan_clocks_);
    archive.sync("again", again_);
  });
}

} // namespace vitrine::cores::mbc55x
