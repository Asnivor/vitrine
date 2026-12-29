// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2e.cpp, mpf3kbd.cpp and src/devices/bus/a2kbd/videnh2.cpp
// (BSD-3-Clause, copyright-holders R. Belmont and AJR): the keys' places in each keyboard's matrix

#pragma once

#include "cores/apple2/firmware_types.h"
#include "cores/apple2/keyboard.h"
#include "emu/core.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::apple2 {

// The keys of the machines whose keyboard isn't Apple's. Where the keyboard has a processor with its program, `line`
// and `bit` are the key's place in its matrix, and the program makes the codes. Elsewhere the keyboard sends `plain` or
// `shifted`.
struct CloneKey {
  const char* name;
  const char* binding;
  std::uint8_t plain, shifted; // also what the keycap shows, where it can be shown
  std::uint8_t line = 0, bit = 0;
};

inline constexpr const char* kNoBinding = "";

// The Franklin Ace 100 and 1000, by the photographs of an Ace 100 (Wikimedia Commons). Their keyboard's ROM is
// undumped: the codes of BREAK and PAUSE are what their names do in BASIC and the Monitor.
inline constexpr CloneKey kAceKeys[] = {
    {"Esc", "Escape", 27, 27},
    {"Break", "End", 3, 3},
    {"Pause", "Home", 19, 19},
    {"Tab", "Tab", 9, 9},
    {"1", "1", '1', '!'},
    {"2", "2", '2', '@'},
    {"3", "3", '3', '#'},
    {"4", "4", '4', '$'},
    {"5", "5", '5', '%'},
    {"6", "6", '6', '^'},
    {"7", "7", '7', '&'},
    {"8", "8", '8', '*'},
    {"9", "9", '9', '('},
    {"0", "0", '0', ')'},
    {"Minus", "-", '-', '_'},
    {"Equals", "=", '=', '+'},
    {"Left", "Left, Backspace", 8, 8},
    {"Right", "Right", 21, 21},
    {"Q", "Q", 'Q', 'Q'},
    {"W", "W", 'W', 'W'},
    {"E", "E", 'E', 'E'},
    {"R", "R", 'R', 'R'},
    {"T", "T", 'T', 'T'},
    {"Y", "Y", 'Y', 'Y'},
    {"U", "U", 'U', 'U'},
    {"I", "I", 'I', 'I'},
    {"O", "O", 'O', 'O'},
    {"P", "P", 'P', 'P'},
    {"Left Brace", "]", '{', '}'},
    {"Left Bracket", "[", '[', ']'},
    {"Return", "Return", 13, 13},
    {"A", "A", 'A', 'A'},
    {"S", "S", 'S', 'S'},
    {"D", "D", 'D', 'D'},
    {"F", "F", 'F', 'F'},
    {"G", "G", 'G', 'G'},
    {"H", "H", 'H', 'H'},
    {"J", "J", 'J', 'J'},
    {"K", "K", 'K', 'K'},
    {"L", "L", 'L', 'L'},
    {"Semicolon", ";", ';', ':'},
    {"Quote", "'", '\'', '"'},
    {"Z", "Z", 'Z', 'Z'},
    {"X", "X", 'X', 'X'},
    {"C", "C", 'C', 'C'},
    {"V", "V", 'V', 'V'},
    {"B", "B", 'B', 'B'},
    {"N", "N", 'N', 'N'},
    {"M", "M", 'M', 'M'},
    {"Comma", ",", ',', '<'},
    {"Period", ".", '.', '>'},
    {"Slash", "/", '/', '?'},
    {"Space", "Space", ' ', ' '},
    {"Pad -", "Keypad -", '-', '-'},
    {"Pad +", "Keypad +", '+', '+'},
    {"Pad *", "Keypad *", '*', '*'},
    {"Pad >", "Keypad /", '>', '>'},
    {"Pad .", "Keypad .", '.', '.'},
    {"Pad 0", "Keypad 0", '0', '0'},
    {"Pad 1", "Keypad 1", '1', '1'},
    {"Pad 2", "Keypad 2", '2', '2'},
    {"Pad 3", "Keypad 3", '3', '3'},
    {"Pad 4", "Keypad 4", '4', '4'},
    {"Pad 5", "Keypad 5", '5', '5'},
    {"Pad 6", "Keypad 6", '6', '6'},
    {"Pad 7", "Keypad 7", '7', '7'},
    {"Pad 8", "Keypad 8", '8', '8'},
    {"Pad 9", "Keypad 9", '9', '9'},
};

// The China Education Computers. The codes are those of the keyboard's ROM, u26.9433c-0201, which is a plain table.
inline constexpr CloneKey kCecKeys[] = {
    {"Esc", "Escape", 27, 27},
    {"1", "1", '1', '!'},
    {"2", "2", '2', '@'},
    {"3", "3", '3', '#'},
    {"4", "4", '4', '$'},
    {"5", "5", '5', '%'},
    {"6", "6", '6', '^'},
    {"7", "7", '7', '&'},
    {"8", "8", '8', '*'},
    {"9", "9", '9', '('},
    {"0", "0", '0', ')'},
    {"Minus", "-", '-', '_'},
    {"Equals", "=", '=', '+'},
    {"Backslash", "\\", '\\', '|'},
    {"Tab", "Tab", 9, 9},
    {"Q", "Q", 'Q', 'Q'},
    {"W", "W", 'W', 'W'},
    {"E", "E", 'E', 'E'},
    {"R", "R", 'R', 'R'},
    {"T", "T", 'T', 'T'},
    {"Y", "Y", 'Y', 'Y'},
    {"U", "U", 'U', 'U'},
    {"I", "I", 'I', 'I'},
    {"O", "O", 'O', 'O'},
    {"P", "P", 'P', 'P'},
    {"Left Bracket", "[", '[', '{'},
    {"Right Bracket", "]", ']', '}'},
    {"Return", "Return", 13, 13},
    {"A", "A", 'A', 'A'},
    {"S", "S", 'S', 'S'},
    {"D", "D", 'D', 'D'},
    {"F", "F", 'F', 'F'},
    {"G", "G", 'G', 'G'},
    {"H", "H", 'H', 'H'},
    {"J", "J", 'J', 'J'},
    {"K", "K", 'K', 'K'},
    {"L", "L", 'L', 'L'},
    {"Semicolon", ";", ';', ':'},
    {"Quote", "'", '\'', '"'},
    {"Backquote", "`", '`', '~'},
    {"Z", "Z", 'Z', 'Z'},
    {"X", "X", 'X', 'X'},
    {"C", "C", 'C', 'C'},
    {"V", "V", 'V', 'V'},
    {"B", "B", 'B', 'B'},
    {"N", "N", 'N', 'N'},
    {"M", "M", 'M', 'M'},
    {"Comma", ",", ',', '<'},
    {"Period", ".", '.', '>'},
    {"Slash", "/", '/', '?'},
    {"Space", "Space", ' ', ' '},
    {"Left", "Left, Backspace", 8, 8},
    {"Right", "Right", 21, 21},
    {"Up", "Up", 11, 11},
    {"Down", "Down", 10, 10},
    {"F1", "F1", 0x01, 0x01},
    {"F2", "F2", 0x0C, 0x0C},
    {"F3", "F3", 0x17, 0x17},
    {"F4", "F4", 0x14, 0x14},
    {"F5", "F5", 0x06, 0x06},
    {"CN", "F7", 0x1F, 0x1F}, // to Chinese
    {"EN", "F8", 0x11, 0x11}, // and back
    {"Stop", "End", 0x03, 0x03},
    {"Test", "Home", 0x16, 0x16},
};

// Unitron's "intelligent keyboard": nine lines of the 6504's address bus, ten keys on each.
inline constexpr CloneKey kUnitronKeys[] = {
    {"Return", "Return", 13, 13, 0, 0},
    {"Space", "Space", ' ', ' ', 0, 4},
    {"A", "A", 'A', 'A', 0, 5},
    {"Esc", "Escape", 27, 27, 0, 6},
    {"1", "1", '1', '!', 0, 7},
    {"2", "2", '2', '"', 0, 8},
    {"S", "S", 'S', 'S', 0, 9},
    {"Slash", "/", '/', '?', 1, 0},
    {"Period", ".", '.', '>', 1, 1},
    {"Comma", ",", ',', '<', 1, 2},
    {"M", "M", 'M', ']', 1, 3},
    {"N", "N", 'N', '^', 1, 4},
    {"B", "B", 'B', 'B', 1, 5},
    {"V", "V", 'V', 'V', 1, 6},
    {"C", "C", 'C', 'C', 1, 7},
    {"X", "X", 'X', 'X', 1, 8},
    {"Z", "Z", 'Z', 'Z', 1, 9},
    {"Right", "Right", 21, 21, 2, 0},
    {"Left", "Left, Backspace", 8, 8, 2, 1},
    {"Semicolon", ";", ';', '+', 2, 2},
    {"L", "L", 'L', '\\', 2, 3},
    {"K", "K", 'K', '[', 2, 4},
    {"J", "J", 'J', '{', 2, 5},
    {"H", "H", 'H', '`', 2, 6},
    {"G", "G", 'G', 'G', 2, 7},
    {"F", "F", 'F', 'F', 2, 8},
    {"D", "D", 'D', 'D', 2, 9},
    {"P", "P", 'P', '@', 3, 0},
    {"O", "O", 'O', '_', 3, 1},
    {"I", "I", 'I', '}', 3, 2},
    {"U", "U", 'U', '~', 3, 3},
    {"Y", "Y", 'Y', 'Y', 3, 4},
    {"T", "T", 'T', 'T', 3, 5},
    {"R", "R", 'R', 'R', 3, 6},
    {"E", "E", 'E', 'E', 3, 7},
    {"W", "W", 'W', 'W', 3, 8},
    {"Q", "Q", 'Q', 'Q', 3, 9},
    {"Minus", "=", '-', '=', 4, 0},
    {"Colon", "-", ':', '*', 4, 1},
    {"0", "0", '0', '0', 4, 2},
    {"9", "9", '9', ')', 4, 3},
    {"8", "8", '8', '(', 4, 4},
    {"7", "7", '7', '\'', 4, 5},
    {"6", "6", '6', '&', 4, 6},
    {"5", "5", '5', '%', 4, 7},
    {"4", "4", '4', '$', 4, 8},
    {"3", "3", '3', '#', 4, 9},
    {"Pad Esc", kNoBinding, 27, 27, 5, 0},
    {"Pad Right", kNoBinding, 21, 21, 5, 1},
    {"Pad Space", kNoBinding, ' ', ' ', 5, 2},
    {"Pad 7", "Keypad 7", '7', '7', 5, 3},
    {"Pad 3", "Keypad 3", '3', '3', 5, 4},
    {"Pad Enter", "Keypad Enter", 13, 13, 6, 0},
    {"Pad Left", kNoBinding, 8, 8, 6, 1},
    {"Pad .", "Keypad .", '.', '.', 6, 2},
    {"Pad 6", "Keypad 6", '6', '6', 6, 3},
    {"Pad 2", "Keypad 2", '2', '2', 6, 4},
    {"Pad /", "Keypad /", '/', '/', 7, 0},
    {"Pad -", "Keypad -", '-', '-', 7, 1},
    {"Pad 9", "Keypad 9", '9', '9', 7, 2},
    {"Pad 5", "Keypad 5", '5', '5', 7, 3},
    {"Pad 1", "Keypad 1", '1', '1', 7, 4},
    {"Pad *", "Keypad *", '*', '*', 8, 0},
    {"Pad +", "Keypad +", '+', '+', 8, 1},
    {"Pad 8", "Keypad 8", '8', '8', 8, 2},
    {"Pad 4", "Keypad 4", '4', '4', 8, 3},
    {"Pad 0", "Keypad 0", '0', '0', 8, 4},
};

// The Ivel Ultra: eight lines of the 6802's address bus, eight keys on each. The keys with five Croatian letters send
// the brackets, @, ^ and \\ that stand for them. HOME sends two codes, which its program makes.
inline constexpr CloneKey kIvelKeys[] = {
    {"Q", "Q", 'Q', 'Q', 0, 0},
    {"Esc", "Escape", 27, 27, 0, 1},
    {"2", "2", '2', '"', 0, 2},
    {"1", "1", '1', '!', 0, 3},
    {"A", "A", 'A', 'A', 0, 4},
    {"Space", "Space", 32, 32, 0, 6},
    {"Z", "Z", 'Z', 'Z', 0, 7},
    {"Return", "Return", 13, 13, 1, 0},
    {"Backslash", "\\", '\\', '|', 1, 1},
    {"Home", "Home", 0, 0, 1, 2},
    {"Plus", "=", '+', '*', 1, 3},
    {"Tab", "Tab", 9, 9, 1, 4},
    {"At", "`", '@', '`', 1, 5},
    {"Right", "Right", 21, 21, 1, 6},
    {"Left", "Left, Backspace", 8, 8, 1, 7},
    {"Left Bracket", "[", '[', '{', 2, 0},
    {"P", "P", 'P', 'P', 2, 1},
    {"Slash", "-", '/', '?', 2, 2},
    {"0", "0", '0', '=', 2, 3},
    {"Right Bracket", "]", ']', '}', 2, 4},
    {"Caret", "'", '^', '~', 2, 5},
    {"Less", "F10", '<', '>', 2, 6},
    {"Minus", "/", '-', '_', 2, 7},
    {"O", "O", 'O', 'O', 3, 0},
    {"I", "I", 'I', 'I', 3, 1},
    {"9", "9", '9', ')', 3, 2},
    {"8", "8", '8', '(', 3, 3},
    {"L", "L", 'L', 'L', 3, 4},
    {"K", "K", 'K', 'K', 3, 5},
    {"Period", ".", '.', ':', 3, 6},
    {"Comma", ",", ',', ';', 3, 7},
    {"U", "U", 'U', 'U', 4, 0},
    {"Y", "Y", 'Y', 'Y', 4, 1},
    {"7", "7", '7', '\'', 4, 2},
    {"6", "6", '6', '&', 4, 3},
    {"J", "J", 'J', 'J', 4, 4},
    {"H", "H", 'H', 'H', 4, 5},
    {"M", "M", 'M', 'M', 4, 6},
    {"N", "N", 'N', 'N', 4, 7},
    {"T", "T", 'T', 'T', 5, 0},
    {"R", "R", 'R', 'R', 5, 1},
    {"5", "5", '5', '%', 5, 3},
    {"G", "G", 'G', 'G', 5, 4},
    {"F", "F", 'F', 'F', 5, 5},
    {"B", "B", 'B', 'B', 5, 6},
    {"V", "V", 'V', 'V', 5, 7},
    {"E", "E", 'E', 'E', 6, 0},
    {"W", "W", 'W', 'W', 6, 1},
    {"3", "3", '3', '#', 6, 2},
    {"4", "4", '4', '$', 6, 3},
    {"D", "D", 'D', 'D', 6, 4},
    {"S", "S", 'S', 'S', 6, 5},
    {"C", "C", 'C', 'C', 6, 6},
    {"X", "X", 'X', 'X', 6, 7},
    {"Break", "End", 3, 3, 7, 1},
    {"Stop List", "Pause", 19, 19, 7, 5},
    {"Up", "Up", 11, 11, 7, 6},
    {"Down", "Down", 10, 10, 7, 7},
};

// The TK3000: twelve lines of the Z80's address bus (`bit`), eight of its data bus (`line`).
inline constexpr CloneKey kTk3000Keys[] = {
    {"Esc", "Escape", 27, 27, 0, 0},
    {"1", "1", '1', '!', 0, 1},
    {"2", "2", '2', '@', 0, 2},
    {"3", "3", '3', '#', 0, 3},
    {"4", "4", '4', '$', 0, 4},
    {"6", "6", '6', '^', 0, 5},
    {"5", "5", '5', '%', 0, 6},
    {"7", "7", '7', '&', 0, 7},
    {"8", "8", '8', '*', 0, 8},
    {"9", "9", '9', '(', 0, 9},
    {"Mode", "F11", 0, 0, 0, 10},
    {"Tab", "Tab", 9, 9, 1, 0},
    {"Q", "Q", 'Q', 'Q', 1, 1},
    {"W", "W", 'W', 'W', 1, 2},
    {"E", "E", 'E', 'E', 1, 3},
    {"R", "R", 'R', 'R', 1, 4},
    {"Y", "Y", 'Y', 'Y', 1, 5},
    {"T", "T", 'T', 'T', 1, 6},
    {"U", "U", 'U', 'U', 1, 7},
    {"I", "I", 'I', 'I', 1, 8},
    {"O", "O", 'O', 'O', 1, 9},
    {"Prog", "F10", 0, 0, 1, 10},
    {"A", "A", 'A', 'A', 2, 0},
    {"D", "D", 'D', 'D', 2, 1},
    {"S", "S", 'S', 'S', 2, 2},
    {"H", "H", 'H', 'H', 2, 3},
    {"F", "F", 'F', 'F', 2, 4},
    {"G", "G", 'G', 'G', 2, 5},
    {"J", "J", 'J', 'J', 2, 6},
    {"K", "K", 'K', 'K', 2, 7},
    {"Semicolon", ";", ';', ':', 2, 8},
    {"L", "L", 'L', 'L', 2, 9},
    {"Pad 00", kNoBinding, 0, 0, 2, 10},
    {"Z", "Z", 'Z', 'Z', 3, 0},
    {"X", "X", 'X', 'X', 3, 1},
    {"C", "C", 'C', 'C', 3, 2},
    {"V", "V", 'V', 'V', 3, 3},
    {"B", "B", 'B', 'B', 3, 4},
    {"N", "N", 'N', 'N', 3, 5},
    {"M", "M", 'M', 'M', 3, 6},
    {"Comma", ",", ',', '<', 3, 7},
    {"Period", ".", '.', '>', 3, 8},
    {"Slash", "/", '/', '?', 3, 9},
    {"Pad 0", "Keypad 0", '0', '0', 4, 2},
    {"Pad 1", "Keypad 1", '1', '1', 4, 3},
    {"Pad 2", "Keypad 2", '2', '2', 4, 4},
    {"Pad 3", "Keypad 3", '3', '3', 4, 5},
    {"Backslash", "\\", '\\', '|', 4, 6},
    {"Equals", "=", '=', '+', 4, 7},
    {"0", "0", '0', ')', 4, 8},
    {"Minus", "-", '-', '_', 4, 9},
    {"Pad 4", "Keypad 4", '4', '4', 5, 2},
    {"Pad 5", "Keypad 5", '5', '5', 5, 3},
    {"Pad 6", "Keypad 6", '6', '6', 5, 4},
    {"Pad 7", "Keypad 7", '7', '7', 5, 5},
    {"Backquote", "`", '`', '~', 5, 6},
    {"P", "P", 'P', 'P', 5, 7},
    {"Left Bracket", "[", '[', '{', 5, 8},
    {"Right Bracket", "]", ']', '}', 5, 9},
    {"Pad 8", "Keypad 8", '8', '8', 6, 2},
    {"Pad 9", "Keypad 9", '9', '9', 6, 3},
    {"Pad .", "Keypad .", '.', '.', 6, 4},
    {"Return", "Return", 13, 13, 6, 6},
    {"Up", "Up", 11, 11, 6, 7},
    {"Space", "Space", ' ', ' ', 6, 8},
    {"Quote", "'", '\'', '"', 6, 9},
    {"Delete", "Delete", 127, 127, 7, 6},
    {"Down", "Down", 10, 10, 7, 7},
    {"Left", "Left, Backspace", 8, 8, 7, 8},
    {"Right", "Right", 21, 21, 7, 9},
};

// The MPF-III: eleven lines from its 8035, eight keys on each.
inline constexpr CloneKey kMpf3Keys[] = {
    {"F9", "F9", 0, 0, 0, 0},
    {"F10", "F10", 0, 0, 0, 1},
    {"F11", kNoBinding, 0, 0, 0, 2},
    {"F12", kNoBinding, 0, 0, 0, 3},
    {"Num Lock", "Num Lock", 0, 0, 0, 5},
    {"Caps Lock", "CapsLock", 0, 0, 0, 7},
    {"F1", "F1", 0, 0, 1, 0},
    {"F2", "F2", 0, 0, 1, 1},
    {"F3", "F3", 0, 0, 1, 2},
    {"F4", "F4", 0, 0, 1, 3},
    {"F5", "F5", 0, 0, 1, 4},
    {"F6", "F6", 0, 0, 1, 5},
    {"F7", "F7", 0, 0, 1, 6},
    {"F8", "F8", 0, 0, 1, 7},
    {"Return", "Return", 13, 13, 3, 0},
    {"Halt", "Home", 0x13, 0x13, 3, 1},
    {"Break", "End", 3, 3, 3, 2},
    {"Quote", "'", '\'', '"', 4, 0},
    {"Left Bracket", "[", '[', '{', 4, 1},
    {"Minus", "-", '-', '_', 4, 2},
    {"Backquote", "`", '`', '~', 4, 3},
    {"Right Bracket", "]", ']', '}', 4, 4},
    {"Equals", "=", '=', '+', 4, 5},
    {"Delete", "Delete", 127, 127, 4, 6},
    {"Left", "Left, Backspace", 8, 8, 4, 7},
    {"Esc", "Escape", 27, 27, 5, 0},
    {"Tab", "Tab", 9, 9, 5, 1},
    {"Backslash", "\\", '\\', '|', 5, 2},
    {"Space", "Space", ' ', ' ', 5, 3},
    {"Comma", ",", ',', '<', 5, 4},
    {"Period", ".", '.', '>', 5, 5},
    {"Semicolon", ";", ';', ':', 5, 6},
    {"Slash", "/", '/', '?', 5, 7},
    {"E", "E", 'E', 'E', 6, 0},
    {"X", "X", 'X', 'X', 6, 1},
    {"S", "S", 'S', 'S', 6, 2},
    {"W", "W", 'W', 'W', 6, 3},
    {"Z", "Z", 'Z', 'Z', 6, 4},
    {"A", "A", 'A', 'A', 6, 5},
    {"Q", "Q", 'Q', 'Q', 6, 6},
    {"G", "G", 'G', 'G', 7, 0},
    {"T", "T", 'T', 'T', 7, 1},
    {"V", "V", 'V', 'V', 7, 2},
    {"F", "F", 'F', 'F', 7, 3},
    {"R", "R", 'R', 'R', 7, 4},
    {"C", "C", 'C', 'C', 7, 5},
    {"D", "D", 'D', 'D', 7, 6},
    {"M", "M", 'M', 'M', 8, 0},
    {"J", "J", 'J', 'J', 8, 1},
    {"U", "U", 'U', 'U', 8, 2},
    {"N", "N", 'N', 'N', 8, 3},
    {"H", "H", 'H', 'H', 8, 4},
    {"Y", "Y", 'Y', 'Y', 8, 5},
    {"B", "B", 'B', 'B', 8, 6},
    {"9", "9", '9', '(', 9, 0},
    {"0", "0", '0', ')', 9, 1},
    {"P", "P", 'P', 'P', 9, 2},
    {"L", "L", 'L', 'L', 9, 3},
    {"O", "O", 'O', 'O', 9, 4},
    {"K", "K", 'K', 'K', 9, 5},
    {"I", "I", 'I', 'I', 9, 6},
    {"1", "1", '1', '!', 10, 0},
    {"2", "2", '2', '@', 10, 1},
    {"3", "3", '3', '#', 10, 2},
    {"4", "4", '4', '$', 10, 3},
    {"5", "5", '5', '%', 10, 4},
    {"6", "6", '6', '^', 10, 5},
    {"7", "7", '7', '&', 10, 6},
    {"8", "8", '8', '*', 10, 7},
    {"Pad .", "Keypad .", '.', '.', 2, 0},
    {"Pad 0", "Keypad 0", '0', '0', 2, 1},
    {"Pad 3", "Keypad 3", '3', '3', 2, 2},
    {"Pad 1", "Keypad 1", '1', '1', 2, 3},
    {"Pad +", "Keypad +", '+', '+', 2, 4},
    {"Pad -", "Keypad -", '-', '-', 2, 5},
    {"Pad 9", "Keypad 9", '9', '9', 2, 6},
    {"Pad 7", "Keypad 7", '7', '7', 2, 7},
    {"Pad 2", "Keypad 2, Down", '2', '2', 3, 3},
    {"Pad 6", "Keypad 6, Right", '6', '6', 3, 4},
    {"Pad 5", "Keypad 5", '5', '5', 3, 5},
    {"Pad 4", "Keypad 4", '4', '4', 3, 6},
    {"Pad 8", "Keypad 8, Up", '8', '8', 3, 7},
};

inline std::span<const CloneKey> clone_keys(Model model) {
  switch (model) {
  case Model::Ace100:
  case Model::Ace1000:
    return kAceKeys;
  case Model::Unitron:
    return kUnitronKeys;
  case Model::IvelUltra:
    return kIvelKeys;
  case Model::Mpf3:
    return kMpf3Keys;
  case Model::Tk3000:
    return kTk3000Keys;
  default:
    return is_cec(model) ? std::span<const CloneKey>(kCecKeys) : std::span<const CloneKey>{};
  }
}

// The most keys that one of them has.
inline constexpr std::size_t kCloneKeyRoom = std::max(
    {std::size(kAceKeys), std::size(kCecKeys), std::size(kUnitronKeys), std::size(kTk3000Keys), std::size(kMpf3Keys)});

inline std::vector<emu::KeyboardRow> clone_keyboard_rows(Model model) {
  using Names = std::vector<std::string_view>;
  static const Names kAce[] = {{"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Left",
                                "Right", "Pad 7", "Pad 8", "Pad 9", "Reset"},
                               {"Break", "Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Brace",
                                "Left Bracket", "Pad -", "Pad 4", "Pad 5", "Pad 6"},
                               {"Pause", "Caps Lock", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote",
                                "Return", "Pad +", "Pad 1", "Pad 2", "Pad 3"},
                               {"Ctrl", "Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift",
                                "Pad *", "Pad >", "Pad 0", "Pad ."},
                               {"Space"}};
  static const Names kCec[] = {
      {"Reset", "F1", "F2", "F3", "F4", "F5", "CN", "EN", "Test", "Stop"},
      {"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Backslash"},
      {"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket", "Right Bracket", "Return"},
      {"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote", "Backquote"},
      {"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift"},
      {"Caps Lock", "Space", "Left", "Right", "Up", "Down"}};
  static const Names kUnitron[] = {
      {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Colon", "Minus", "Reset", "Pad Esc", "Pad Right", "Pad Left",
       "Pad /"},
      {"Esc", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Repeat", "Return", "Pad 7", "Pad 8", "Pad 9", "Pad *"},
      {"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Left", "Right", "Pad 4", "Pad 5", "Pad 6",
       "Pad -"},
      {"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift", "Pad 1", "Pad 2", "Pad 3",
       "Pad +"},
      {"Space", "Pad 0", "Pad .", "Pad Space", "Pad Enter"}};
  static const Names kIvel[] = {
      {"Break", "Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Slash", "Plus", "Home", "Reset"},
      {"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket", "Backslash", "Return"},
      {"Stop List", "Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Caret", "Right Bracket", "At"},
      {"TTY Lock", "Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Minus", "Less", "Shift"},
      {"Space", "Left", "Right", "Up", "Down"}};
  static const Names kTk3000[] = {
      {"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Delete", "Reset", "Prog", "Mode"},
      {"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket", "Right Bracket", "Backslash", "Pad 7",
       "Pad 8", "Pad 9"},
      {"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote", "Return", "Pad 4", "Pad 5", "Pad 6"},
      {"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift", "Pad 1", "Pad 2", "Pad 3"},
      {"Caps Lock", "Backquote", "Open Apple", "Space", "Closed Apple", "Left", "Right", "Down", "Up", "Pad 0",
       "Pad 00", "Pad ."}};
  static const Names kMpf3[] = {{"F1", "F2", "Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals",
                                 "Backslash", "Halt", "Break", "Reset"},
                                {"F3", "F4", "Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket",
                                 "Right Bracket", "Delete", "Left", "Num Lock"},
                                {"F5",        "F6",     "Ctrl",  "A",     "S",     "D",         "F",
                                 "G",         "H",      "J",     "K",     "L",     "Semicolon", "Quote",
                                 "Backquote", "Return", "Pad 7", "Pad 8", "Pad 9", "Pad -"},
                                {"F7", "F8", "Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash",
                                 "Shift", "Pad 4", "Pad 5", "Pad 6", "Pad +"},
                                {"F9", "F10", "F11", "F12", "Alt", "Open Apple", "Space", "Closed Apple", "Caps Lock",
                                 "Pad 1", "Pad 2", "Pad 3", "Pad 0", "Pad ."}};
  const auto rows = model == Model::Unitron     ? std::span<const Names>(kUnitron)
                    : model == Model::IvelUltra ? std::span<const Names>(kIvel)
                    : model == Model::Tk3000    ? std::span<const Names>(kTk3000)
                    : model == Model::Mpf3      ? std::span<const Names>(kMpf3)
                    : is_cec(model)             ? std::span<const Names>(kCec)
                                                : std::span<const Names>(kAce);
  constexpr std::string_view kPad = "Pad ";
  std::vector<emu::KeyboardRow> out;
  for (const auto& names : rows) {
    emu::KeyboardRow row;
    for (const auto name : names) {
      emu::KeyCap key;
      key.control = name == "Reset" ? "Reset" : "Key " + std::string(name);
      key.label = name.starts_with(kPad) ? name.substr(kPad.size()) : name;
      key.sticky = name == "Shift" || name == "Ctrl" || name == "Alt" || name.ends_with("Apple");
      key.modifier = key.sticky || name == "Caps Lock" || name == "TTY Lock" || name == "Num Lock" ||
                     name == "Repeat" || name == "Mode" || name == "Prog" || name == "Reset";
      if (name == "Open Apple" && model == Model::Mpf3) {
        key.label = "PB0";
      } else if (name == "Closed Apple" && model == Model::Mpf3) {
        key.label = "PB1";
      }
      if (name == "Space") {
        key.width = 6;
      } else if (name == "Return" || name == "Caps Lock") {
        key.width = 1.6f;
      }
      for (const auto& clone : clone_keys(model)) {
        if (clone.name == name && clone.plain > ' ' && clone.plain < 127 && !name.starts_with(kPad)) {
          key.label = static_cast<char>(clone.plain);
          if (clone.shifted != clone.plain) {
            key.alt = static_cast<char>(clone.shifted);
          }
        }
      }
      row.keys.push_back(std::move(key));
    }
    out.push_back(std::move(row));
  }
  return out;
}

// The later Franklins' keyboards: the IIe's keys (keyboard.h), a pad and twelve F keys. The places are a PC's.
inline std::vector<emu::KeyboardRow> franklin_keyboard_rows() {
  auto rows = keyboard_rows(true, true);
  auto& first = rows.front().keys; // Reset, F1 to F10 and the Laser's 80/40
  first.pop_back();
  for (const auto* name : {"F11", "F12"}) {
    emu::KeyCap key;
    key.control = key_name(name);
    key.label = name;
    first.push_back(std::move(key));
  }
  std::erase_if(rows[1].keys, [](const auto& key) { return key.control == "Key Pause" || key.control == "Key Break"; });
  return rows;
}

} // namespace vitrine::cores::apple2
