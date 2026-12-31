// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/typist.h"

#include "emu/core.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <iterator>
#include <utility>

namespace vitrine::host {

namespace {

constexpr std::size_t kNone = std::string::npos;
constexpr int kHold = 4; // frames: a keyboard read once a frame, and debounced over two or three
constexpr int kGap = 4;
// A Tandy 200 misses keys held for less, an Ondra those typed with one of its shifts, and a UT-88 beeps for eight frames
// at each key.
constexpr int kHoldSlow = 6;
constexpr int kHoldSlowest = 10; // the PC-1500 waits this long for a key to be let go
constexpr int kKeepModifiers = 50;
constexpr int kTapeStill = 60;
constexpr int kTapeLongest = 60 * 60 * 25; // a tape that never stops isn't waited for beyond this
constexpr int kTapeStart = 60 * 20;        // nor one that never starts

// A character's key by its name: the cores spell most punctuation out, some show it.
struct Named {
  char c;
  std::string_view name;
};
constexpr Named kNamed[] = {
    {' ', "Space"}, {',', "Comma"},    {'.', "Period"},    {':', "Colon"}, {';', "Semicolon"}, {'/', "Slash"},
    {'-', "Minus"}, {'*', "Asterisk"}, {'+', "Plus"},      {'@', "At"},    {'=', "Equals"},    {'=', "Equal"},
    {'^', "Caret"}, {'[', "Left Bracket"}, {']', "Right Bracket"}, {'-', "Dash"}, {'/', "ForwardSlash"},
};

// Characters typed with others, for a core; "" for the layout most of them share.
struct Shifted {
  std::string_view core;
  char c;
  std::string_view keys;
};
constexpr Shifted kShifted[] = {
    {"zxspectrum", '"', "Symbol Shift+P"},
    {"jupace", '"', "Symbol Shift+P"},
    // (Cantab's Ace has the Spectrum's symbols on the same keys)
    {"zxspectrum", '!', "Symbol Shift+1"},
    {"zxspectrum", '@', "Symbol Shift+2"},
    {"zxspectrum", '#', "Symbol Shift+3"},
    {"zxspectrum", '$', "Symbol Shift+4"},
    {"zxspectrum", '%', "Symbol Shift+5"},
    {"zxspectrum", '&', "Symbol Shift+6"},
    {"zxspectrum", '\'', "Symbol Shift+7"},
    {"zxspectrum", '(', "Symbol Shift+8"},
    {"zxspectrum", ')', "Symbol Shift+9"},
    {"zxspectrum", '_', "Symbol Shift+0"},
    {"zxspectrum", '<', "Symbol Shift+R"},
    {"zxspectrum", '>', "Symbol Shift+T"},
    {"zxspectrum", ';', "Symbol Shift+O"},
    {"zxspectrum", '-', "Symbol Shift+J"},
    {"zxspectrum", '+', "Symbol Shift+K"},
    {"zxspectrum", '=', "Symbol Shift+L"},
    {"zxspectrum", ':', "Symbol Shift+Z"},
    {"zxspectrum", '?', "Symbol Shift+C"},
    {"zxspectrum", '/', "Symbol Shift+V"},
    {"zxspectrum", '*', "Symbol Shift+B"},
    {"zxspectrum", ',', "Symbol Shift+N"},
    {"zxspectrum", '.', "Symbol Shift+M"},
    {"zxspectrum", '^', "Symbol Shift+H"},
    {"jupace", '!', "Symbol Shift+1"},
    {"jupace", '@', "Symbol Shift+2"},
    {"jupace", '#', "Symbol Shift+3"},
    {"jupace", '$', "Symbol Shift+4"},
    {"jupace", '%', "Symbol Shift+5"},
    {"jupace", '&', "Symbol Shift+6"},
    {"jupace", '\'', "Symbol Shift+7"},
    {"jupace", '(', "Symbol Shift+8"},
    {"jupace", ')', "Symbol Shift+9"},
    {"jupace", '_', "Symbol Shift+0"},
    {"jupace", '<', "Symbol Shift+R"},
    {"jupace", '>', "Symbol Shift+T"},
    {"jupace", ';', "Symbol Shift+O"},
    {"jupace", '-', "Symbol Shift+J"},
    {"jupace", '+', "Symbol Shift+K"},
    {"jupace", '=', "Symbol Shift+L"},
    {"jupace", ':', "Symbol Shift+Z"},
    {"jupace", '?', "Symbol Shift+C"},
    {"jupace", '/', "Symbol Shift+V"},
    {"jupace", '*', "Symbol Shift+B"},
    {"jupace", ',', "Symbol Shift+N"},
    {"jupace", '.', "Symbol Shift+M"},
    {"jupace", '^', "Symbol Shift+H"},
    {"zx81", '"', "Shift+P"},
    {"zx80", '"', "Shift+Y"},
    {"p2000t", '=', "Shift+0"},
    {"p2000t", '#', "Hash"},
    {"p2000t", '$', "Shift+4"},
    {"p2000t", '%', "Shift+5"},
    {"p2000t", '+', "Keypad Plus"},
    {"p2000t", '<', "Less"},
    {"p2000t", '>', "Shift+Less"},
    {"p2000t", '?', "Shift+Slash"},
    {"samcoupe", '"', "Quote"},
    {"msx", '"', "Shift+Quote"},
    {"msx", ':', "Shift+Semicolon"},
    {"svi", '"', "Shift+Quote"},
    {"apple2", '"', "Shift+Quote"},
    {"apple2gs", '"', "Shift+Quote"},
    {"apple1", '=', "Shift+-"},
    {"apple1", '+', "Shift+;"},
    {"apple3", '"', "Shift+'"},
    {"apple3", ':', "Shift+;"},
    {"apple3", '*', "Shift+8"},
    {"apple3", '(', "Shift+9"},
    {"apple3", ')', "Shift+0"},
    {"apple3", '+', "Shift+="},
    {"apple3", '?', "Shift+/"},
    {"apple3", '_', "Shift+-"},
    {"ti99", '"', "FCTN+P"},
    {"ti99", ':', "Shift+;"},
    {"ti99", '!', "Shift+1"},
    {"ti99", '@', "Shift+2"},
    {"ti99", '#', "Shift+3"},
    {"ti99", '$', "Shift+4"},
    {"ti99", '%', "Shift+5"},
    {"ti99", '^', "Shift+6"},
    {"ti99", '&', "Shift+7"},
    {"ti99", '*', "Shift+8"},
    {"ti99", '(', "Shift+9"},
    {"ti99", ')', "Shift+0"},
    {"ti99", '+', "Shift+="},
    {"ti99", '-', "Shift+/"},
    {"ti99", '<', "Shift+,"},
    {"ti99", '>', "Shift+."},
    {"ti99", '?', "FCTN+I"},
    {"ti99", '\'', "FCTN+O"},
    {"ti99", '_', "FCTN+U"},
    {"ti992", '!', "Shift+1"},
    {"ti992", '@', "Shift+2"},
    {"ti992", '#', "Shift+3"},
    {"ti992", '$', "Shift+4"},
    {"ti992", '%', "Shift+5"},
    {"ti992", '^', "Shift+6"},
    {"ti992", '&', "Shift+7"},
    {"ti992", '*', "Shift+8"},
    {"ti992", '(', "Shift+9"},
    {"ti992", ')', "Shift+0"},
    {"ti992", '+', "Shift+="},
    {"ti992", '-', "Shift+/"},
    {"ti992", ':', "Shift+;"},
    {"ti992", '<', "Shift+,"},
    {"ti992", '>', "Shift+."},
    {"ti992", '~', "FCTN+W"},
    {"ti992", '[', "FCTN+R"},
    {"ti992", ']', "FCTN+T"},
    {"ti992", '_', "FCTN+U"},
    {"ti992", '?', "FCTN+I"},
    {"ti992", '\'', "FCTN+O"},
    {"ti992", '"', "FCTN+P"},
    {"ti992", '|', "FCTN+A"},
    {"ti992", '{', "FCTN+F"},
    {"ti992", '}', "FCTN+G"},
    {"ti992", '\\', "FCTN+Z"},
    {"ti992", '`', "FCTN+C"},
    {"ti998", '!', "Shift+1"},
    {"ti998", '@', "Shift+2"},
    {"ti998", '#', "Shift+3"},
    {"ti998", '$', "Shift+4"},
    {"ti998", '%', "Shift+5"},
    {"ti998", '^', "Shift+6"},
    {"ti998", '&', "Shift+7"},
    {"ti998", '*', "Shift+8"},
    {"ti998", '(', "Shift+9"},
    {"ti998", ')', "Shift+0"},
    {"ti998", '+', "Shift+="},
    {"ti998", '_', "Shift+-"},
    {"ti998", '~', "Shift+`"},
    {"ti998", '{', "Shift+["},
    {"ti998", '}', "Shift+]"},
    {"ti998", '|', "Shift+\\"},
    {"ti998", ':', "Shift+;"},
    {"ti998", '"', "Shift+'"},
    {"ti998", '<', "Shift+,"},
    {"ti998", '>', "Shift+."},
    {"ti998", '?', "Shift+/"},
    {"atari800", ':', "Shift+;"},
    {"amstradcpc", '|', "Shift+@"},
    {"cbm2", '"', "Shift+Apostrophe"},
    {"pcw16", '"', "Shift+2"},
    {"pcw16", '$', "Shift+4"},
    {"pcw16", '%', "Shift+5"},
    {"pcw16", '^', "Shift+6"},
    {"pcw16", '&', "Shift+7"},
    {"pcw16", '@', "Shift+'"},
    {"pcw16", ':', "Shift+;"},
    {"pcw16", '!', "Shift+1"},
    {"pcw16", '*', "Shift+8"},
    {"pcw16", '(', "Shift+9"},
    {"pcw16", ')', "Shift+0"},
    {"pcw16", '+', "Shift+="},
    {"pcw16", '?', "Shift+/"},
    {"pcw16", '_', "Shift+-"},
    {"pcw16", '>', "Shift+."},
    {"pcw16", '<', "Shift+,"},
    {"pcw16", '{', "Shift+["},
    {"pcw16", '}', "Shift+]"},
    {"pcw16", '~', "Shift+\\"},
    {"pcw16", '|', "Shift+Beside Z"},
    {"ibmpc", '"', "Shift+'"},
    {"ibmpc", '#', "Shift+3"},
    {"ibmpc", '$', "Shift+4"},
    {"ibmpc", '%', "Shift+5"},
    {"ibmpc", '&', "Shift+7"},
    {"ibmpc", '@', "Shift+2"},
    {"ibmpc", '^', "Shift+6"},
    {"ibmpc", ':', "Shift+;"},
    {"ibmpc", '!', "Shift+1"},
    {"ibmpc", '*', "Shift+8"},
    {"ibmpc", '(', "Shift+9"},
    {"ibmpc", ')', "Shift+0"},
    {"ibmpc", '+', "Shift+="},
    {"ibmpc", '?', "Shift+/"},
    {"ibmpc", '_', "Shift+-"},
    {"ibmpc", '>', "Shift+."},
    {"ibmpc", '<', "Shift+,"},
    {"ibmpc", '|', "Shift+\\"},
    {"apricot", '"', "Shift+'"},
    {"apricot", ':', "Shift+;"},
    {"apricot", '*', "Shift+8"},
    {"apricot", '(', "Shift+9"},
    {"apricot", ')', "Shift+0"},
    {"apricot", '+', "Shift+="},
    {"apricot", '?', "Shift+/"},
    {"apricot", '_', "Shift+-"},
    {"apricot", '>', "Shift+."},
    {"apricot", '<', "Shift+,"},
    {"apricot", '$', "Shift+6"},
    {"apricot", '^', "Shift+\\"},
    {"victor9000", '"', "Shift+'"},
    {"victor9000", ':', "Shift+;"},
    {"victor9000", '*', "Shift+8"},
    {"victor9000", '(', "Shift+9"},
    {"victor9000", ')', "Shift+0"},
    {"victor9000", '+', "Shift+="},
    {"victor9000", '?', "Shift+/"},
    {"victor9000", '_', "Shift+-"},
    {"victor9000", '$', "Shift+4"},
    {"victor9000", '[', "Shift+]"},
    {"z100", '"', "Shift+'"},
    {"z100", ':', "Shift+;"},
    {"z100", '*', "Shift+8"},
    {"z100", '(', "Shift+9"},
    {"z100", ')', "Shift+0"},
    {"z100", '+', "Shift+="},
    {"z100", '?', "Shift+/"},
    {"z100", '_', "Shift+-"},
    {"z100", '>', "Shift+."},
    {"z100", '<', "Shift+,"},
    {"z100", '|', "Shift+\\"},
    {"z100", '$', "Shift+4"},
    {"z100", '^', "Shift+6"},
    {"z100", '&', "Shift+7"},
    {"z100", '!', "Shift+1"},
    {"z100", '#', "Shift+3"},
    {"z100", '%', "Shift+5"},
    {"z100", '@', "Shift+2"},
    {"tsconf", '!', "Right Shift+1"},
    {"tsconf", '@', "Right Shift+2"},
    {"tsconf", '#', "Right Shift+3"},
    {"tsconf", '$', "Right Shift+4"},
    {"tsconf", '%', "Right Shift+5"},
    {"tsconf", '&', "Right Shift+6"},
    {"tsconf", '\'', "Right Shift+7"},
    {"tsconf", '(', "Right Shift+8"},
    {"tsconf", ')', "Right Shift+9"},
    {"tsconf", '_', "Right Shift+0"},
    {"tsconf", '<', "Right Shift+R"},
    {"tsconf", '>', "Right Shift+T"},
    {"tsconf", ';', "Right Shift+O"},
    {"tsconf", '"', "Right Shift+P"},
    {"tsconf", '-', "Right Shift+J"},
    {"tsconf", '+', "Right Shift+K"},
    {"tsconf", '=', "Right Shift+L"},
    {"tsconf", ':', "Right Shift+Z"},
    {"tsconf", '?', "Right Shift+C"},
    {"tsconf", '/', "Right Shift+V"},
    {"tsconf", '*', "Right Shift+B"},
    {"tsconf", ',', "Right Shift+N"},
    {"tsconf", '.', "Right Shift+M"},
    {"tsconf", '^', "Right Shift+H"},
    {"octopus", '!', "Shift+1"},
    {"octopus", '"', "Shift+2"},
    {"octopus", '$', "Shift+4"},
    {"octopus", '%', "Shift+5"},
    {"octopus", '&', "Shift+6"},
    {"octopus", '\'', "Shift+7"},
    {"octopus", '(', "Shift+8"},
    {"octopus", ')', "Shift+9"},
    {"octopus", '=', "Shift+-"},
    {"octopus", '~', "Shift+^"},
    {"octopus", '|', "Shift+\\"},
    {"octopus", '`', "Shift+@"},
    {"octopus", '{', "Shift+["},
    {"octopus", '}', "Shift+]"},
    {"octopus", '+', "Shift+;"},
    {"octopus", '*', "Shift+:"},
    {"octopus", '<', "Shift+,"},
    {"octopus", '>', "Shift+."},
    {"octopus", '?', "Shift+/"},
    {"nimbus", ':', "Shift+;"},
    {"nimbus", '*', "Shift+8"},
    {"nimbus", '(', "Shift+9"},
    {"nimbus", ')', "Shift+0"},
    {"nimbus", '+', "Shift+="},
    {"nimbus", '?', "Shift+/"},
    {"nimbus", '_', "Shift+-"},
    {"nimbus", '>', "Shift+."},
    {"nimbus", '<', "Shift+,"},
    {"nimbus", '|', "Shift+\\"},
    {"mindset", ':', "Shift+;"},
    {"mindset", '*', "Shift+8"},
    {"mindset", '(', "Shift+9"},
    {"mindset", ')', "Shift+0"},
    {"mindset", '+', "Shift+="},
    {"mindset", '?', "Shift+/"},
    {"mindset", '_', "Shift+-"},
    {"mindset", '>', "Shift+."},
    {"mindset", '<', "Shift+,"},
    {"mindset", '|', "Shift+\\"},
    {"mindset", '"', "Shift+'"},
    {"wren", '"', "Shift+2"},
    {"wren", '&', "Shift+6"},
    {"wren", '\'', "Shift+7"},
    {"wren", '(', "Shift+8"},
    {"wren", ')', "Shift+9"},
    {"wren", '_', "Shift+0"},
    {"wren", '=', "Shift+-"},
    {"wren", '^', "Shift+@"},
    {"wren", '+', "Shift+;"},
    {"excalibur64", '"', "Shift+'"},
    {"excalibur64", '*', "Shift+8"},
    {"excalibur64", '(', "Shift+9"},
    {"excalibur64", ')', "Shift+0"},
    {"excalibur64", '&', "Shift+7"},
    {"excalibur64", ':', "Shift+;"},
    {"excalibur64", '+', "Shift+="},
    {"compis", ':', "Shift+."},
    {"compis", ';', "Shift+,"},
    {"compis", '/', "Shift+7"},
    {"compis", '*', "Shift+'"},
    {"compis", '=', "Shift+0"},
    {"compis", '?', "Shift++"},
    {"compis", '_', "Shift+-"},
    {"compis", '>', "Shift+<"},
    {"yes", '!', "Shift+1"},
    {"yes", '"', "Shift+2"},
    {"yes", '$', "Shift+4"},
    {"yes", '%', "Shift+5"},
    {"yes", '&', "Shift+6"},
    {"yes", '\'', "Shift+7"},
    {"yes", '(', "Shift+8"},
    {"yes", ')', "Shift+9"},
    {"yes", '=', "Shift+0"},
    {"yes", '_', "Shift+-"},
    {"yes", '~', "Shift+^"},
    {"yes", '+', "Shift+;"},
    {"yes", '*', "Shift+:"},
    {"yes", '|', "Shift+\\"},
    {"yes", '<', "Shift+,"},
    {"yes", '>', "Shift+."},
    {"yes", '?', "Shift+/"},
    {"abc80", '*', "Shift+'"},
    {"abc80", '=', "Shift+0"},
    {"abc80", '/', "Shift+7"},
    {"abc80", ':', "Shift+."},
    {"abc80", ';', "Shift+,"},
    {"abc80", '?', "Shift++"},
    {"abc80", '>', "Shift+<"},
    {"abc80", '_', "Shift+-"},
    {"abc80", '#', "Shift+3"},
    {"abc80", '$', "Shift+4"},
    {"abc80", '%', "Shift+5"},
    {"abc80", '&', "Shift+6"},
    {"abc80", '@', "É"},
    {"abc80", '^', "Ü"},
    {"abc800", '*', "Shift+'"},
    {"abc800", '=', "Shift+0"},
    {"abc800", '/', "Shift+7"},
    {"abc800", ':', "Shift+."},
    {"abc800", ';', "Shift+,"},
    {"abc800", '?', "Shift++"},
    {"abc800", '>', "Shift+<"},
    {"abc800", '_', "Shift+-"},
    {"abc800", '#', "Shift+3"},
    {"abc800", '$', "Shift+4"},
    {"abc800", '%', "Shift+5"},
    {"abc800", '&', "Shift+6"},
    {"abc800", '@', "É"},
    {"abc800", '^', "Ü"},
    {"osborne", '"', "Shift+Apostrophe"},
    {"osborne", '#', "Shift+3"},
    {"osborne", '$', "Shift+4"},
    {"osborne", '%', "Shift+5"},
    {"osborne", '&', "Shift+7"},
    {"osborne", '@', "Shift+2"},
    {"osborne", '^', "Shift+6"},
    {"osborne", '\'', "Apostrophe"},
    {"osborne", '\\', "Backslash"},
    {"osborne", ']', "Shift+Left Bracket"},
    {"osborne", ':', "Shift+Semicolon"},
    {"osborne", '*', "Shift+8"},
    {"osborne", '(', "Shift+9"},
    {"osborne", ')', "Shift+0"},
    {"osborne", '+', "Shift+Equals"},
    {"osborne", '?', "Shift+Slash"},
    {"osborne", '_', "Shift+Minus"},
    {"osborne", '>', "Shift+Period"},
    {"osborne", '<', "Shift+Comma"},
    {"osborne", '|', "Shift+Backslash"},
    // the top row of a PK8000 gives its signs without Shift
    {"pk8000", '"', "2"},
    {"pk8000", '1', "Shift+1"},
    {"pk8000", '2', "Shift+2"},
    {"pk8000", '3', "Shift+3"},
    {"pk8000", '4', "Shift+4"},
    {"pk8000", '5', "Shift+5"},
    {"pk8000", '6', "Shift+6"},
    {"pk8000", '7', "Shift+7"},
    {"pk8000", '8', "Shift+8"},
    {"pk8000", '9', "Shift+9"},
    {"pk8000", '0', "Shift+0"},
    {"kaypro", '"', "Shift+Apostrophe"},
    {"kaypro", '#', "Shift+3"},
    {"kaypro", '$', "Shift+4"},
    {"kaypro", '%', "Shift+5"},
    {"kaypro", '&', "Shift+7"},
    {"kaypro", '@', "Shift+2"},
    {"kaypro", '^', "Shift+6"},
    {"kaypro", '\'', "Apostrophe"},
    {"kaypro", '\\', "Backslash"},
    {"kaypro", '`', "Grave"},
    {"kaypro", '~', "Shift+Grave"},
    {"kaypro", '{', "Shift+Left Bracket"},
    {"kaypro", '}', "Shift+Right Bracket"},
    {"kaypro", ':', "Shift+Semicolon"},
    {"kaypro", '*', "Shift+8"},
    {"kaypro", '(', "Shift+9"},
    {"kaypro", ')', "Shift+0"},
    {"kaypro", '+', "Shift+Equals"},
    {"kaypro", '?', "Shift+Slash"},
    {"kaypro", '_', "Shift+Minus"},
    {"kaypro", '>', "Shift+Period"},
    {"kaypro", '<', "Shift+Comma"},
    {"kaypro", '|', "Shift+Backslash"},
    {"qx10", '"', "Shift+Apostrophe"},
    {"qx10", '#', "Shift+3"},
    {"qx10", '$', "Shift+4"},
    {"qx10", '%', "Shift+5"},
    {"qx10", '&', "Shift+7"},
    {"qx10", '@', "Shift+2"},
    {"qx10", '\'', "Apostrophe"},
    {"qx10", '\\', "Backslash"},
    {"qx10", ':', "Shift+Semicolon"},
    {"qx10", '*', "Shift+8"},
    {"qx10", '(', "Shift+9"},
    {"qx10", ')', "Shift+0"},
    {"qx10", '+', "Shift+Equals"},
    {"qx10", '?', "Shift+Slash"},
    {"qx10", '_', "Shift+Minus"},
    {"qx10", '>', "Greater Than"},
    {"qx10", '<', "Less Than"},
    {"qx10", ']', "Shift+Greater Than"},
    {"qx10", '[', "Shift+Less Than"},
    {"qx10", '^', "Shift+Caret"},
    {"m20", '"', "Shift+2"},
    {"m20", '#', "Shift+3"},
    {"m20", '$', "Shift+4"},
    {"m20", '%', "Shift+5"},
    {"m20", '&', "Shift+6"},
    {"m20", '\'', "Shift+7"},
    {"m20", '(', "Shift+8"},
    {"m20", ')', "Shift+9"},
    {"m20", '_', "Shift+0"},
    {"m20", '=', "Shift+Minus"},
    {"m20", '~', "Shift+Caret"},
    {"m20", '`', "Shift+At"},
    {"m20", '{', "Shift+Left Bracket"},
    {"m20", '+', "Shift+Semicolon"},
    {"m20", '*', "Shift+Colon"},
    {"m20", '}', "Shift+Right Bracket"},
    {"m20", '<', "Shift+Comma"},
    {"m20", '>', "Shift+Period"},
    {"m20", '?', "Shift+Slash"},
    {"m20", '|', "Shift+Backslash"},
    {"m20", '^', "Caret"},
    {"m20", '@', "At"},
    {"m20", '[', "Left Bracket"},
    {"m20", ']', "Right Bracket"},
    {"m20", ':', "Colon"},
    {"m20", '\\', "Backslash"},
    {"newbrain", ':', "Shift+;"},
    {"newbrain", '#', "Shift+3"},
    {"newbrain", '<', "Shift+,"},
    {"newbrain", '^', "Shift++"},
    {"oric", '"', "Left Shift+Quote"},
    {"oric", '!', "Left Shift+1"},
    {"oric", '@', "Left Shift+2"},
    {"oric", '#', "Left Shift+3"},
    {"oric", '$', "Left Shift+4"},
    {"oric", '%', "Left Shift+5"},
    {"oric", '^', "Left Shift+6"},
    {"oric", '&', "Left Shift+7"},
    {"oric", '*', "Left Shift+8"},
    {"oric", '(', "Left Shift+9"},
    {"oric", ')', "Left Shift+0"},
    {"oric", '+', "Left Shift+Equals"},
    {"oric", '|', "Left Shift+Backslash"},
    {"oric", '{', "Left Shift+LeftBracket"},
    {"oric", '}', "Left Shift+RightBracket"},
    {"oric", ':', "Left Shift+SemiColon"},
    {"oric", '<', "Left Shift+Comma"},
    {"oric", '>', "Left Shift+Period"},
    {"oric", '?', "Left Shift+Slash"},
    {"compucolor", '#', "Shift+3"},
    {"compucolor", '$', "Shift+4"},
    {"compucolor", '%', "Shift+5"},
    {"compucolor", '&', "Shift+6"},
    {"compucolor", '\'', "Shift+7"},
    {"compucolor", '=', "Shift+-"},
    {"compucolor", '+', "Shift+;"},
    {"compucolor", '?', "Shift+/"},
    {"compucolor", '<', "Shift+,"},
    {"compucolor", '>', "Shift+."},
    {"apf", '#', "Shift+3"},
    {"apf", '$', "Shift+4"},
    {"apf", '%', "Shift+5"},
    {"apf", '&', "Shift+6"},
    {"apf", '\'', "Shift+7"},
    {"apf", '=', "Shift+-"},
    {"apf", '+', "Shift+;"},
    {"apf", '?', "Shift+/"},
    {"apf", '<', "Shift+,"},
    {"apf", '>', "Shift+."},
    {"apf", '^', "Shift+N"},
    {"apf", '@', "Shift+P"},
    {"homelab", '"', "Shift+2"},
    {"homelab", '$', "Shift+4"},
    {"homelab", '(', "Shift+8"},
    {"homelab", ')', "Shift+9"},
    {"homelab", '*', "Shift+:"},
    {"homelab", '+', "Shift+;"},
    {"mpf2", '!', "Shift+1"},
    {"mpf2", '"', "Shift+2"},
    {"mpf2", '#', "Shift+3"},
    {"mpf2", '$', "Shift+4"},
    {"mpf2", '%', "Shift+5"},
    {"mpf2", '&', "Shift+6"},
    {"mpf2", '\'', "Shift+7"},
    {"mpf2", '(', "Shift+8"},
    {"mpf2", ')', "Shift+9"},
    {"mpf2", '*', "Shift+0"},
    {"mpf2", '-', "Shift+I"},
    {"mpf2", '=', "Shift+O"},
    {"mpf2", '+', "Shift+P"},
    {"mpf2", '^', "Shift+K"},
    {"mpf2", '@', "Shift+L"},
    {"mpf2", ';', "Shift+:"},
    {"mpf2", '<', "Shift+,"},
    {"mpf2", '>', "Shift+."},
    {"mpf2", '/', "Shift+?"},
    {"orao", '"', "Shift+2"},
    {"orao", '$', "Shift+4"},
    {"orao", '(', "Shift+8"},
    {"orao", ')', "Shift+9"},
    {"orao", '*', "Shift+:"},
    {"orao", '+', "Shift+;"},
    {"orao", '=', "Shift+-"},
    {"orao", '?', "Shift+/"},
    {"orao", '@', "Shift+@"},
    {"jr100", '=', "Shift+-"},
    {"jr200", '=', "Shift+-"},
    {"jr200", '$', "Shift+4"},
    {"jr100", '$', "Shift+4"},
    {"m100", '"', "Shift+'"},
    {"m100", ':', "Shift+;"},
    {"m100", '*', "Shift+8"},
    {"m100", '(', "Shift+9"},
    {"m100", ')', "Shift+0"},
    {"psion2", '1', "Shift+U"}, // the Organiser II's
    {"psion2", '2', "Shift+V"},
    {"psion2", '3', "Shift+W"},
    {"psion2", '4', "Shift+O"},
    {"psion2", '5', "Shift+P"},
    {"psion2", '6', "Shift+Q"},
    {"psion2", '7', "Shift+I"},
    {"psion2", '8', "Shift+J"},
    {"psion2", '9', "Shift+K"},
    {"psion2", '0', "Shift+Y"},
    {"psion2", '<', "Shift+A"},
    {"psion2", '>', "Shift+B"},
    {"psion2", '(', "Shift+C"},
    {"psion2", ')', "Shift+D"},
    {"psion2", '%', "Shift+E"},
    {"psion2", '/', "Shift+F"},
    {"psion2", '=', "Shift+G"},
    {"psion2", '"', "Shift+H"},
    {"psion2", '*', "Shift+L"},
    {"psion2", ',', "Shift+M"},
    {"psion2", '$', "Shift+N"},
    {"psion2", '-', "Shift+R"},
    {"psion2", ';', "Shift+S"},
    {"psion2", ':', "Shift+T"},
    {"psion2", '+', "Shift+X"},
    {"psion2", '.', "Shift+Z"},
    {"px4", '"', "Shift+2"},
    {"px4", '&', "Shift+6"},
    {"px4", '\'', "Shift+7"},
    {"px4", '(', "Shift+8"},
    {"px4", ')', "Shift+9"},
    {"px4", '_', "Shift+0"},
    {"px4", '=', "Shift+-"},
    {"px4", '~', "Shift+^"},
    {"px4", '+', "Shift+;"},
    {"px4", '*', "Shift+:"},
    {"px4", '<', "Shift+,"},
    {"px4", '>', "Shift+."},
    {"px4", '?', "Shift+/"},
    {"px4", '\\', "Backslash"},
    {"px8", '"', "Shift+2"},
    {"px8", '&', "Shift+6"},
    {"px8", '\'', "Shift+7"},
    {"px8", '(', "Shift+8"},
    {"px8", ')', "Shift+9"},
    {"px8", '_', "Shift+0"},
    {"px8", '=', "Shift+-"},
    {"px8", '~', "Shift+^"},
    {"px8", '+', "Shift+;"},
    {"px8", '*', "Shift+:"},
    {"px8", '<', "Shift+,"},
    {"px8", '>', "Shift+."},
    {"px8", '?', "Shift+/"},
    {"px8", '\\', "Backslash"},
    {"nc100", '(', "Shift+9"},
    {"nc100", ')', "Shift+0"},
    {"nc100", '*', "Shift+8"},
    {"nc100", '&', "Shift+7"},
    {"nc100", ':', "Shift+;"},
    {"nc100", '+', "Shift+="},
    {"nc100", '@', "Shift+'"},
    {"nc100", '?', "Shift+/"},
    {"nc100", '<', "Shift+,"},
    {"nc100", '>', "Shift+."},
    {"nc100", '_', "Shift+-"},
    {"nc100", '$', "Shift+4"},
    {"nc100", '%', "Shift+5"},
    {"nc100", '^', "Shift+6"},
    {"nc100", '~', "Shift+#"},
    {"nc100", '\\', "Backslash"},
    {"dragonbeta", '=', "Shift+Minus"},
    {"dragonbeta", '+', "Shift+SemiColon"},
    {"dragonbeta", '_', "Shift+0"},
    {"dragonbeta", '<', "Shift+Comma"},
    {"dragonbeta", '>', "Shift+Period"},
    {"dragonbeta", '?', "Shift+Slash"},
    {"dragonbeta", '\\', "Backslash"},
    {"trs80", '#', "Shift+3"},
    {"trs80", '$', "Shift+4"},
    {"trs80", '%', "Shift+5"},
    {"trs80", '\'', "Shift+7"},
    {"trs80", '=', "Shift+Minus"},
    {"trs80", '+', "Shift+Semicolon"},
    {"trs80", '<', "Shift+Comma"},
    {"trs80", '>', "Shift+Period"},
    {"trs80", '?', "Shift+Slash"},
    {"iq151", '=', "Shift+-"},
    {"iq151", '+', "Shift+;"},
    {"iq151", '$', "Shift+4"},
    {"iq151", '#', "Shift+3"},
    {"iq151", '&', "Shift+6"},
    {"iq151", '<', "Shift+,"},
    {"iq151", '>', "Shift+."},
    {"iq151", '?', "Shift+/"},
    {"juku", '=', "Shift+-"},
    {"juku", '+', "Shift+;"},
    {"juku", '$', "Shift+4"},
    {"juku", '<', "Shift+,"},
    {"juku", '>', "Shift+."},
    {"juku", '?', "Shift+/"},
    {"a5105", '=', "Shift+0"},
    {"a5105", '*', "Shift++"},
    {"a5105", '$', "Shift+4"},
    {"a5105", ':', "Shift+."},
    {"a5105", ';', "Shift+,"},
    {"a5105", '>', "Shift+<"},
    {"a5105", '?', "Shift+ß"},
    {"a5105", '/', "Shift+7"},
    {"ondra", '1', "Numbers+Q"},
    {"ondra", '2', "Numbers+W"},
    {"ondra", '3', "Numbers+E"},
    {"ondra", '4', "Numbers+R"},
    {"ondra", '5', "Numbers+T"},
    {"ondra", '6', "Numbers+Y"},
    {"ondra", '7', "Numbers+U"},
    {"ondra", '8', "Numbers+I"},
    {"ondra", '9', "Numbers+O"},
    {"ondra", '0', "Numbers+P"},
    {"uknc", '+', "Shift+;"}, // BASIC takes no keypad keys
    {"dvk", '+', "Shift+;"},
    {"dvk", '=', "Shift+-"},
    {"dvk", '?', "Shift+/"},
    {"dvk", '<', "Shift+,"},
    {"dvk", '>', "Shift+."},
    {"dvk", '#', "Shift+3"},
    {"dvk", '$', "Shift+4"},
    {"dvk", '%', "Shift+5"},
    {"idpartner", '!', "Shift+1"},
    {"idpartner", '"', "Shift+2"},
    {"idpartner", '#', "Shift+3"},
    {"idpartner", '$', "Shift+4"},
    {"idpartner", '%', "Shift+5"},
    {"idpartner", '\'', "Shift+6"},
    {"idpartner", '&', "Shift+7"},
    {"idpartner", '*', "Shift+8"},
    {"idpartner", '(', "Shift+9"},
    {"idpartner", ')', "Shift+0"},
    {"idpartner", '_', "Shift+-"},
    {"idpartner", '+', "Shift+="},
    {"idpartner", '?', "Shift+/"},
    {"idpartner", ';', "Shift+,"},
    {"idpartner", ':', "Shift+."},
    {"idpartner", '>', "Shift+<"},
    {"idpartner", '{', "Š"}, // the Yugoslav letters have ASCII's places
    {"idpartner", '|', "Đ"},
    {"idpartner", '~', "Č"},
    {"idpartner", '}', "Ć"},
    {"idpartner", '`', "Ž"},
    {"idpartner", '[', "Shift+Š"},
    {"idpartner", '\\', "Shift+Đ"},
    {"idpartner", '^', "Shift+Č"},
    {"idpartner", ']', "Shift+Ć"},
    {"idpartner", '@', "Shift+Ž"},
    {"rc702", '"', "Shift+2"},
    {"rc702", '#', "Shift+3"},
    {"rc702", '$', "Shift+4"},
    {"rc702", '%', "Shift+5"},
    {"rc702", '&', "Shift+6"},
    {"rc702", '\'', "Shift+7"},
    {"rc702", '(', "Shift+8"},
    {"rc702", ')', "Shift+9"},
    {"rc702", '_', "Shift+0"},
    {"rc702", '=', "Shift+-"},
    {"rc702", '^', "Arrow"},
    {"rc702", '~', "Shift+Arrow"},
    {"rc702", '+', "Shift+;"},
    {"rc702", '*', "Shift+:"},
    {"rc702", '<', "Shift+,"},
    {"rc702", '>', "Shift+."},
    {"rc702", '?', "Shift+/"},
    {"rc702", '@', "Ü"}, // Denmark's letters have ASCII's places
    {"rc702", '`', "Shift+Ü"},
    {"rc702", '{', "Æ"},
    {"rc702", '|', "Ø"},
    {"rc702", '}', "Å"},
    {"rc702", '[', "Shift+Æ"},
    {"rc702", '\\', "Shift+Ø"},
    {"rc702", ']', "Shift+Å"},
    {"pet", '!', "Shift+1"},
    {"pet", '"', "Shift+2"},
    {"pet", '#', "Shift+3"},
    {"pet", '$', "Shift+4"},
    {"pet", '%', "Shift+5"},
    {"pet", '&', "Shift+6"},
    {"pet", '\'', "Shift+7"},
    {"pet", '(', "Shift+8"},
    {"pet", ')', "Shift+9"},
    {"pet", '=', "Shift+-"},
    {"pet", '+', "Shift+;"},
    {"pet", '*', "Shift+:"},
    {"pet", '<', "Shift+,"},
    {"pet", '>', "Shift+."},
    {"pet", '?', "Shift+/"},
    {"attache", '@', "Shift+2"},
    {"attache", '#', "Shift+3"},
    {"attache", '$', "Shift+4"},
    {"attache", '%', "Shift+5"},
    {"attache", '&', "Shift+6"},
    {"attache", '*', "Shift+7"},
    {"attache", '(', "Shift+8"},
    {"attache", ')', "Shift+9"},
    {"attache", '^', "Shift+0"},
    {"attache", ':', "Shift+;"},
    {"attache", '"', "Shift+'"},
    {"attache", '<', "Shift+,"},
    {"attache", '>', "Shift+."},
    {"attache", '?', "Shift+/"},
    {"attache", '+', "Shift+="},
    {"attache", '_', "Shift+-"},
    {"attache", '|', "Shift+\\"},
    {"jis", '+', "Shift+;"},
    {"jis", '<', "Shift+,"},
    {"jis", '>', "Shift+."},
    {"jis", '?', "Shift+/"},
    {"jis", '#', "Shift+3"},
    {"jis", '$', "Shift+4"},
    {"jis", '%', "Shift+5"},
    {"jis", '\'', "Shift+7"},
    {"comx35", '#', "Shift+3"},
    {"comx35", '$', "Shift+4"},
    {"comx35", '%', "Shift+5"},
    {"comx35", '&', "Shift+6"},
    {"comx35", '\'', "Shift+7"},
    {"comx35", '[', "Shift+8"},
    {"comx35", ']', "Shift+9"},
    {"comx35", '@', "Shift+0"},
    {"comx35", ':', "Shift+."},
    {"comx35", ';', "Shift+,"},
    {"comx35", '(', "Shift+<"},
    {"comx35", ')', "Shift+>"},
    {"comx35", '^', "Shift+="},
    {"comx35", '_', "Shift+\\"},
    {"pecom", '#', "Shift+3"},
    {"pecom", '$', "Shift+4"},
    {"pecom", '%', "Shift+5"},
    {"pecom", '&', "Shift+6"},
    {"pecom", '\'', "Shift+7"},
    {"pecom", '+', "Shift+;"},
    {"pecom", '<', "Shift+,"},
    {"pecom", '>', "Shift+."},
    {"pecom", '?', "Shift+/"},
    {"pecom", '-', "Shift+="},
    {"tmc600", '#', "Shift+3"},
    {"tmc600", '$', "Shift+4"},
    {"tmc600", '%', "Shift+5"},
    {"tmc600", '&', "Shift+6"},
    {"tmc600", '\'', "Shift+7"},
    {"tmc600", '+', "Shift+;"},
    {"tmc600", '<', "Shift+,"},
    {"tmc600", '>', "Shift+."},
    {"tmc600", '?', "Shift+/"},
    {"tmc600", '=', "Shift+-"},
    {"tmc600", '_', "Shift+0"},
    {"", '"', "Shift+2"},
    {"", '*', "Shift+Colon"},
    {"", '*', "Shift+:"},
    {"", '!', "Shift+1"},
    {"", '(', "Shift+8"},
    {"", ')', "Shift+9"},
    {"", '&', "Shift+6"},
    {"", '=', "Shift+-"},
};

// The Astrocade's 24 keys type a character of BASIC's overlay each, and three more after a green, red or blue one.
struct AfterKey {
  char c;
  std::string_view first; // empty: none
  std::string_view key;
};
constexpr std::string_view kGreen = "CE";
constexpr std::string_view kRed = "0";
constexpr std::string_view kBlue = ".";
constexpr AfterKey kAstrocade[] = {
    {'\n', "", "C"},     {' ', "", "1"},      {'0', "", "2"},      {'1', "", "4"},      {'2', "", "5"},
    {'3', "", "6"},      {'4', "", "7"},      {'5', "", "8"},      {'6', "", "9"},      {'7', "", "MR"},
    {'8', "", "MS"},     {'9', "", "CH"},     {'-', "", "*"},      {'+', "", "-"},      {'=', "", "+"},
    {'A', kGreen, "MR"}, {'B', kRed, "MR"},   {'C', kBlue, "MR"},  {'D', kGreen, "MS"}, {'E', kRed, "MS"},
    {'F', kBlue, "MS"},  {'G', kGreen, "CH"}, {'H', kRed, "CH"},   {'I', kBlue, "CH"},  {'J', kGreen, "/"},
    {'K', kRed, "/"},    {'L', kBlue, "/"},   {'M', kGreen, "7"},  {'N', kRed, "7"},    {'O', kBlue, "7"},
    {'P', kGreen, "8"},  {'Q', kRed, "8"},    {'R', kBlue, "8"},   {'S', kGreen, "9"},  {'T', kRed, "9"},
    {'U', kBlue, "9"},   {'V', kGreen, "*"},  {'W', kRed, "*"},    {'X', kBlue, "*"},   {'Y', kGreen, "4"},
    {'Z', kRed, "4"},    {'!', kBlue, "4"},   {'\'', kRed, "5"},   {'.', kRed, "6"},    {'&', kGreen, "-"},
    {'@', kRed, "-"},    {'*', kBlue, "-"},   {'$', kGreen, "1"},  {',', kRed, "1"},    {'?', kBlue, "1"},
    {'<', kGreen, "2"},  {'"', kRed, "2"},    {'>', kBlue, "2"},   {'(', kGreen, "3"},  {';', kRed, "3"},
    {')', kBlue, "3"},   {'#', kGreen, "+"},  {'%', kRed, "+"},    {':', kBlue, "+"},   {'/', kRed, "Up"},
    {'[', kRed, "%"},    {']', kBlue, "%"},
};

// The VideoBrain's SHIFT stays on until it is pressed again: these characters are the ones it brings.
struct Locked {
  char c;
  std::string_view key;
};
constexpr Locked kVideoBrain[] = {
    {'%', "Q"}, {'7', "W"}, {'8', "E"}, {'9', "R"}, {'!', "U"}, {'"', "I"}, {'#', "O"}, {'.', "A"}, {'4', "S"},
    {'5', "D"}, {'6', "F"}, {'-', "G"}, {'/', "H"}, {'(', "J"}, {')', "K"}, {'$', "L"}, {'1', "Z"}, {'2', "X"},
    {'3', "C"}, {'+', "V"}, {'=', "B"}, {',', "N"}, {':', "M"}, {'*', "'"}, {'0', "?"},
};

// BASIC knows its words only by the overlay's WORDS key and one other. It misses keys while it prints a word.
struct Word {
  std::string_view word;
  std::string_view key;
};
constexpr Word kAstrocadeWords[] = {
    {"RUN", "Down"}, {"LIST", "%"},  {"FOR", "MR"},  {"TO", "MS"}, {"STEP", "CH"}, {"NEXT", "/"},
    {"GOSUB", "7"},  {"RETURN", "8"}, {"RND", "9"},  {"IF", "*"},  {"CLEAR", "4"}, {"LINE", "5"},
    {"BOX", "6"},    {"GOTO", "-"},  {"INPUT", "2"}, {"PRINT", "+"},
};
constexpr int kWordPrints = 24; // frames

// The word that starts at `at`, or the table's end. Letters beside it would make it a part of something else.
const Word* word_at(std::string_view script, std::size_t at) {
  const auto letter = [&](std::size_t i) {
    return i < script.size() && std::isalpha(static_cast<unsigned char>(script[i])) != 0;
  };
  if (at > 0 && letter(at - 1)) {
    return std::end(kAstrocadeWords);
  }
  return std::ranges::find_if(kAstrocadeWords, [&](const Word& entry) {
    return !letter(at + entry.word.size()) &&
           std::ranges::equal(script.substr(at, entry.word.size()), entry.word,
                              [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) == b; });
  });
}

constexpr std::string_view kReturns[] = {"Return", "Enter", "RET", "CR", "NewLine", "New Line", "Exe", "Go"};
constexpr std::string_view kShifts[] = {"Shift", "Left Shift", "SHIFT (L)"};

// Machines with the PC's American layout, and its names for the keys.
constexpr std::string_view kPcLayouts[] = {"ampro", "sage2", "concept", "dim68k", "applix", "aquariusplus", "geneve", "husky", "pegasus", "poisk", "smc777", "tandy2000", "trs80m2", "neo6502", "x16", "xerox820", "zorba", "v1050"};
// Those with the Japanese one, whose marks have those names too.
constexpr std::string_view kJapaneseLayouts[] = {"bondwell", "phc25", "rx78", "fp1100", "multi8", "x07"};

std::string_view layout_of(std::string_view system) {
  if (std::ranges::find(kPcLayouts, system) != std::end(kPcLayouts)) {
    return "ibmpc";
  }
  return std::ranges::find(kJapaneseLayouts, system) != std::end(kJapaneseLayouts) ? "jis" : system;
}

bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

} // namespace

Typist::Typist(emu::Core& core, std::string_view system)
    : system_(layout_of(system)),
      hold_(system == "m100" || system == "ut88" || system == "ondra" || system == "psion2" || system == "cc40" ||
                    system == "ti74" || system == "hp85"
                ? kHoldSlow
                : system == "pc1500" ? kHoldSlowest : kHold),
      prefix_shift_(system == "pc1500"), deck_(core.service<emu::TapeDeckStatus>()) {
  for (const auto& button : core.controller().buttons()) {
    names_.push_back(button.name);
  }
  for (const auto& axis : core.controller().axes()) {
    axes_.push_back({axis.name, axis.spec.neutral});
  }
  // The Model 100's sisters are marked otherwise, the Olivetti M10 by its country too; the SPC-1500 unlike the SPC-1000.
  // The Pravetz, which are Apple IIs too, have the shifted marks that most machines share.
  const bool own_marks = find("Quote") != kNone || find("Pad Esc") != kNone || find("TTY Lock") != kNone;
  const bool apple = (system == "apple2" && own_marks) || system == "apple2gs";
  if ((system == "m100" && find("'") == kNone) || system == "spc1000" || system == "hx20" || apple ||
      system == "mbc55x" || system == "dmv" || system == "rainbow" || system == "swtpc" || system == "altair680" ||
      system == "horizon" || system == "cc40" || system == "ti74" || system == "pc1500" || system == "hp85" ||
      system == "cromemco" || system == "abc1600" || system == "p2000c" || system == "hp150" || system == "pyldin" ||
      system == "fp1100" ||                              // the FP-1000 is Spanish
      (system == "elf2" && find("Key Caps Lock") != kNone) || // Full BASIC's terminal
      (system == "ti99" && find("Key =") == kNone) ||    // the first TI-99/4
      (system == "ql" && find("Left Shift") != kNone) || // the Thor's keyboard
      (system == "ibmpc" && find(":") != kNone)) {       // the ES-1840's
    learn_legends(core.service<emu::OnScreenKeyboard>());
  }
  learn_shifted(core.service<emu::OnScreenKeyboard>());
}

void Typist::learn_shifted(const emu::OnScreenKeyboard* keyboard) {
  const std::size_t shift = find("Shift");
  if (keyboard == nullptr || shift == kNone || find("Symbol Shift") != kNone) {
    return;
  }
  for (const auto& row : keyboard->keyboard_layout()) {
    for (const auto& key : row.keys) {
      const std::size_t button = find(key.control);
      if (button == kNone || key.label.size() != 1) {
        continue;
      }
      if (key.alt.size() == 1) {
        printed_.try_emplace(key.alt.front(), std::vector<std::size_t>{shift, button});
      }
      for (const auto& legend : key.legends) { // an Atom's are drawn in their places
        if (legend.place == emu::KeyLegend::Place::Top && legend.text.size() == 1) {
          printed_.try_emplace(legend.text.front(), std::vector<std::size_t>{shift, button});
        }
      }
    }
  }
}

void Typist::learn_legends(const emu::OnScreenKeyboard* keyboard) {
  if (keyboard == nullptr) {
    return;
  }
  const std::size_t shift = find("Shift");
  const auto on_pad = [](std::string_view control) {
    return control.starts_with("Pad ") || control.starts_with("Key Pad ");
  };
  const auto layout = keyboard->keyboard_layout();
  const bool spanish = std::ranges::any_of(
      layout, [](const auto& row) { return std::ranges::find(row.keys, "Ñ", &emu::KeyCap::label) != row.keys.end(); });
  for (const auto& row : layout) {
    for (const auto& key : row.keys) {
      const std::size_t button = find(key.control);
      if (on_pad(key.control)) {
        continue; // they come last
      }
      if (button == kNone || key.control.starts_with("Key Num ") || key.control.starts_with("Num ") ||
          key.control.starts_with("Keypad ")) {
        continue;
      }
      if (key.label.size() == 1) {
        const char c = key.label.front();
        legends_[c] = {button};
        legends_[static_cast<char>(std::tolower(static_cast<unsigned char>(c)))] = {button};
        // a Unix's names, a word processor's text, and an FP-1000 that starts with small letters
        const bool two_cases = system_ == "abc1600" || system_ == "psion3" || spanish;
        if (two_cases && std::isupper(static_cast<unsigned char>(c)) != 0 && shift != kNone) {
          legends_[c] = {shift, button};
        }
      }
      if (key.alt.size() == 1 && shift != kNone) {
        legends_.try_emplace(key.alt.front(), std::vector<std::size_t>{shift, button});
      }
      if (const std::size_t psion = system_ == "psion3" ? find("Psion") : kNone; psion != kNone) {
        for (const auto& legend : key.legends) {
          if (legend.place == emu::KeyLegend::Place::TopRight && legend.text.size() == 1) {
            legends_.try_emplace(legend.text.front(), std::vector<std::size_t>{psion, button});
          }
        }
      }
      if (system_ == "abc1600" && shift != kNone) { // the Swedish letters have the places of these signs in its codes
        struct Swedish {
          std::string_view mark;
          char plain;
          char shifted;
        };
        static constexpr std::array<Swedish, 5> kSwedish{
            {{"Ä", '{', '['}, {"Ö", '|', '\\'}, {"Å", '}', ']'}, {"Ü", '~', '^'}, {"É", '`', '@'}}};
        for (const auto& letter : kSwedish) {
          if (key.label == letter.mark) {
            legends_[letter.plain] = {button};
            legends_[letter.shifted] = {shift, button};
          }
        }
        if (key.alt == "¤") {
          legends_['$'] = {shift, button};
        }
      }
    }
  }
  // The pad's keys only for what the others lack: some pads are the cursor keys until Num Lock is pressed.
  for (const auto& row : layout) {
    for (const auto& key : row.keys) {
      if (const std::size_t button = find(key.control);
          button != kNone && on_pad(key.control) && key.label.size() == 1) {
        legends_.try_emplace(key.label.front(), std::vector<std::size_t>{button});
      }
    }
  }
}

std::size_t Typist::find(std::string_view control) const {
  const auto key = "Key " + std::string(control);
  for (std::size_t i = 0; i < names_.size(); ++i) {
    if (same(names_[i], key)) {
      return i;
    }
  }
  for (std::size_t i = 0; i < names_.size(); ++i) {
    if (same(names_[i], control)) {
      return i;
    }
  }
  if (same(control, "Shift")) { // a keyboard with two
    for (const auto& name : kShifts) {
      if (const auto i = same(name, "Shift") ? kNone : find(name); i != kNone) {
        return i;
      }
    }
  }
  return kNone;
}

std::vector<std::size_t> Typist::chord(std::string_view names) const {
  std::vector<std::size_t> keys;
  while (!names.empty()) {
    const auto plus = names.find('+', 1);
    const auto i = find(names.substr(0, plus));
    if (i == kNone) {
      return {};
    }
    keys.push_back(i);
    names.remove_prefix(plus == std::string_view::npos ? names.size() : plus + 1);
  }
  return keys;
}

std::vector<std::size_t> Typist::keys_for(char c) const {
  if (c == '\n') {
    for (const auto& name : kReturns) {
      if (const auto i = find(name); i != kNone) {
        return {i};
      }
    }
    return {};
  }
  if (const auto legend = legends_.find(c); legend != legends_.end()) {
    return legend->second;
  }
  for (const auto& s : kShifted) {
    if (s.c == c && s.core == system_) {
      if (const auto i = find(std::string_view(&c, 1)); system_ == "pet" && i != kNone) {
        return {i}; // the graphics keyboard has a key for each sign
      }
      return chord(s.keys);
    }
  }
  if (const auto i = find(std::string_view(&c, 1)); i != kNone) {
    return {i};
  }
  for (const auto& n : kNamed) {
    if (n.c == c) {
      if (const auto i = find(n.name); i != kNone) {
        return {i};
      }
    }
  }
  for (const auto& s : kShifted) {
    if (s.c == c && s.core.empty()) {
      if (auto keys = chord(s.keys); !keys.empty()) {
        return keys;
      }
    }
  }
  const auto printed = printed_.find(c);
  return printed != printed_.end() ? printed->second : std::vector<std::size_t>{};
}

void Typist::press(const std::vector<std::size_t>& keys, bool keep_modifiers) {
  if (keys.empty()) {
    return;
  }
  const std::vector<std::size_t> modifiers(keys.begin(), keys.end() - 1);
  if (prefix_shift_ && !modifiers.empty()) { // SHIFT is pressed and let go before the key
    const int gap = std::max(kGap, hold_);
    steps_.push_back({hold_, modifiers});
    steps_.push_back({gap, {}});
    steps_.push_back({hold_, {keys.back()}});
    steps_.push_back({gap, {}});
    return;
  }
  if (!modifiers.empty()) {
    steps_.push_back({2, modifiers});
  }
  steps_.push_back({hold_, keys});
  if (!modifiers.empty()) {
    steps_.push_back({keep_modifiers ? kKeepModifiers : 1, modifiers});
  }
  steps_.push_back({std::max(kGap, hold_), {}});
}

void Typist::type(std::string_view script) {
  bool locked = false; // a VideoBrain's SHIFT
  const auto lock = [&](bool on) {
    if (locked != on) {
      press(chord("Shift"));
      locked = on;
    }
  };
  for (std::size_t i = 0; i < script.size(); ++i) {
    const char c = script[i];
    if (c == '~') {
      int frames = 0;
      const auto* end = script.data() + script.size();
      const auto r = std::from_chars(script.data() + i + 1, end, frames);
      if (r.ec == std::errc{} && frames > 0) {
        steps_.push_back({frames, {}});
        i = static_cast<std::size_t>(r.ptr - script.data()) - 1;
      }
    } else if (const auto close = c == '{' ? script.find('}', i) : std::string_view::npos;
               close != std::string_view::npos) {
      auto names = script.substr(i + 1, close - i - 1);
      i = close;
      if (names == "Play") {
        steps_.push_back({1, {}, Kind::Play});
        continue;
      }
      if (constexpr std::string_view kPlace = "Tape@"; names.starts_with(kPlace)) {
        int place = 0;
        std::from_chars(names.data() + kPlace.size(), names.data() + names.size(), place);
        steps_.push_back({kTapeLongest, {}, Kind::TapePlace, 0, place});
        continue;
      }
      if (names == "Tape" || names.starts_with("Tape*")) {
        int still = kTapeStill;
        if (const auto star = names.find('*'); star != std::string_view::npos) {
          std::from_chars(names.data() + star + 1, names.data() + names.size(), still);
        }
        steps_.push_back({kTapeLongest, {}, Kind::Tape, still});
        continue;
      }
      const auto equals = names.find('=', 1);
      const auto axis =
          std::ranges::find_if(axes_, [&](const Known& known) { return same(known.name, names.substr(0, equals)); });
      if (equals != std::string_view::npos && axis != axes_.end()) {
        int value = 0;
        int frames = 1;
        const auto* end = names.data() + names.size();
        const auto r = std::from_chars(names.data() + equals + 1, end, value);
        if (r.ptr != end && *r.ptr == '*') {
          std::from_chars(r.ptr + 1, end, frames);
        }
        if (r.ec == std::errc{} && frames > 0) {
          steps_.push_back({frames, {}, Kind::Keys, 0, 0, {{static_cast<std::size_t>(axis - axes_.begin()), value}}});
        }
        continue;
      }
      if (const auto star = names.find('*', 1); star != std::string_view::npos) {
        int frames = 0;
        std::from_chars(names.data() + star + 1, names.data() + names.size(), frames);
        if (const auto key = find(names.substr(0, star)); key != kNone && frames > 0) {
          steps_.push_back({frames, {key}});
          steps_.push_back({kGap, {}});
        }
        continue;
      }
      const bool keep = names.size() > 1 && names.ends_with('+');
      if (keep) {
        names.remove_suffix(1);
      }
      press(chord(names), keep);
    } else if (const auto word = system_ == "astrocade" ? word_at(script, i) : std::end(kAstrocadeWords);
               word != std::end(kAstrocadeWords)) {
      press(chord("="));
      press(chord(word->key));
      steps_.push_back({kWordPrints, {}});
      i += word->word.size() - 1;
      if (i + 1 < script.size() && script[i + 1] == ' ') {
        ++i; // BASIC prints one after the word
      }
    } else if (system_ == "astrocade") {
      const auto entry =
          std::ranges::find(kAstrocade, static_cast<char>(std::toupper(static_cast<unsigned char>(c))), &AfterKey::c);
      if (entry != std::end(kAstrocade)) {
        press(chord(entry->first));
        press(chord(entry->key));
      }
    } else if (system_ == "videobrain") {
      const auto shifted = std::ranges::find(kVideoBrain, c, &Locked::c);
      if (c == '\n') {
        press(chord("Next")); // the same key with SHIFT or without
      } else {
        lock(shifted != std::end(kVideoBrain));
        press(shifted != std::end(kVideoBrain) ? chord(shifted->key) : keys_for(c));
      }
    } else {
      press(keys_for(c));
    }
  }
  lock(false);
}

std::vector<std::size_t> Typist::next_frame() {
  moved_.clear();
  if (steps_.empty()) {
    return {};
  }
  if (steps_.front().kind == Kind::Play) {
    steps_.pop_front();
    if (deck_ != nullptr && !deck_->playing()) {
      if (const auto play = find(deck_->controls().play); play != kNone) {
        steps_.push_front({kGap, {}});
        steps_.push_front({kHold, {play}});
      }
    }
    return next_frame();
  }
  if (steps_.front().kind == Kind::Tape && tape_done(steps_.front().still)) {
    steps_.pop_front();
    return next_frame();
  }
  if (steps_.front().kind == Kind::TapePlace &&
      (deck_ == nullptr || !deck_->playing() || deck_->position_seconds() >= steps_.front().place)) {
    steps_.pop_front();
    return next_frame();
  }
  auto& step = steps_.front();
  auto held = step.held;
  moved_ = step.axes;
  if (--step.frames <= 0) {
    steps_.pop_front();
  }
  return held;
}

bool Typist::tape_done(int still) {
  if (deck_ == nullptr || !deck_->loaded()) {
    return true;
  }
  const double at = deck_->position_seconds();
  const bool moved = tape_at_ >= 0 && at != tape_at_;
  tape_at_ = at;
  tape_ran_ = tape_ran_ || moved;
  tape_still_ = moved ? 0 : tape_still_ + 1;
  if (tape_still_ < (tape_ran_ ? still : kTapeStart)) {
    return false;
  }
  tape_at_ = -1;
  tape_ran_ = false;
  tape_still_ = 0;
  return true;
}

void Typist::fill(emu::InputFrame& input) {
  for (const auto i : pressed_) {
    input.set_pressed(i, false);
  }
  const auto was = moved_;
  pressed_ = next_frame();
  for (const auto i : pressed_) {
    input.set_pressed(i, true);
  }
  for (const auto& axis : was) {
    input.set_axis(axis.index, axes_[axis.index].neutral);
  }
  for (const auto& axis : moved_) {
    input.set_axis(axis.index, axis.value);
  }
}

} // namespace vitrine::host
