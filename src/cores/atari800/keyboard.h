// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::atari800 {

// The keyboard as POKEY scans it (docs/atari800.md, Controls): each key's control name and its scan code (KBCODE
// bits 0-5). Shift, Control and Break are POKEY's separate lines; START, SELECT and OPTION are GTIA's console
// keys, RESET the machine's own line. The legends are the keys' own (the 400/800's "Atari" key is the XL/XE's
// inverse video key; Help and F1-F4 are the XL's and the 1200XL's).
struct KeyDef {
  const char* control;
  std::uint8_t code;  // the scan code, or one of the special lines below
};

inline constexpr std::uint8_t kShiftLine = 0x40;
inline constexpr std::uint8_t kControlLine = 0x41;
inline constexpr std::uint8_t kBreakLine = 0x42;

inline constexpr KeyDef kKeys[] = {
    {"Key L", 0x00},       {"Key J", 0x01},         {"Key ;", 0x02},      {"Key F1", 0x03},
    {"Key F2", 0x04},      {"Key K", 0x05},         {"Key +", 0x06},      {"Key *", 0x07},
    {"Key O", 0x08},       {"Key P", 0x0A},         {"Key U", 0x0B},      {"Key Return", 0x0C},
    {"Key I", 0x0D},       {"Key -", 0x0E},         {"Key =", 0x0F},      {"Key V", 0x10},
    {"Key Help", 0x11},    {"Key C", 0x12},         {"Key F3", 0x13},     {"Key F4", 0x14},
    {"Key B", 0x15},       {"Key X", 0x16},         {"Key Z", 0x17},      {"Key 4", 0x18},
    {"Key 3", 0x1A},       {"Key 6", 0x1B},         {"Key Esc", 0x1C},    {"Key 5", 0x1D},
    {"Key 2", 0x1E},       {"Key 1", 0x1F},         {"Key ,", 0x20},      {"Key Space", 0x21},
    {"Key .", 0x22},       {"Key N", 0x23},         {"Key M", 0x25},      {"Key /", 0x26},
    {"Key Atari", 0x27},   {"Key R", 0x28},         {"Key E", 0x2A},      {"Key Y", 0x2B},
    {"Key Tab", 0x2C},     {"Key T", 0x2D},         {"Key W", 0x2E},      {"Key Q", 0x2F},
    {"Key 9", 0x30},       {"Key 0", 0x32},         {"Key 7", 0x33},      {"Key Delete", 0x34},
    {"Key 8", 0x35},       {"Key <", 0x36},         {"Key >", 0x37},      {"Key F", 0x38},
    {"Key H", 0x39},       {"Key D", 0x3A},         {"Key Caps", 0x3C},   {"Key G", 0x3D},
    {"Key S", 0x3E},       {"Key A", 0x3F},         {"Key Shift", kShiftLine},
    {"Key Control", kControlLine},                  {"Key Break", kBreakLine},
};

}  // namespace vitrine::cores::atari800
