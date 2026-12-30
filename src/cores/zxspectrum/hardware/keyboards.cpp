// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/hardware/keyboards.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::cores::zx {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

// The 48K's printing: red for symbol shift, green for extended mode, the colour keys in their colours.
constexpr std::uint32_t kRed = 0xFF4B3E;
constexpr std::uint32_t kGreen = 0x55D255;
constexpr std::uint32_t kBlue = 0x3FA9F5;
constexpr std::uint32_t kMagenta = 0xF05BE0;
constexpr std::uint32_t kCyan = 0x3FD9E8;
constexpr std::uint32_t kYellow = 0xFFC93C;
constexpr std::uint32_t kWhite = 0xFFFFFF;

// The block graphics on keys 1 to 8 (CHR$ 129-135, then 128): ink quadrants, bit 0 top left,
// 1 top right, 2 bottom left, 3 bottom right.
constexpr std::uint8_t kGraphic[8] = {0x02, 0x01, 0x03, 0x08, 0x0A, 0x09, 0x0B, 0x80};

KeyLegend text(Place place, std::string s, std::uint32_t color = 0) { return {place, std::move(s), color, 0, false}; }
KeyLegend graphic(Place place, std::uint8_t bits) { return {place, {}, 0, bits, false}; }

KeyCap key(std::string control, std::vector<KeyLegend> legends, float width = 1.0f, bool sticky = false) {
  KeyCap k{"Key " + control, {}, {}, width, sticky, std::move(legends)};
  for (const auto& l : k.legends) {
    if (l.place == Place::Main) {
      k.label = l.text;  // for anything drawing plain keys
    }
  }
  return k;
}

// ---- 16K / 48K ----

struct Rubber {
  const char* key;
  const char* above;     // green (letters) or the colour name (numbers)
  std::uint32_t above_color;
  const char* above2;    // white, under the first (numbers: EDIT, CAPS LOCK...)
  const char* symbol;    // red, on the key
  const char* keyword;   // white, on the key
  const char* below;     // red, under the key
};

constexpr Rubber kRubberNumbers[] = {
    {"1", "BLUE", kBlue, "EDIT", "!", nullptr, "DEF FN"},
    {"2", "RED", kRed, "CAPS LOCK", "@", nullptr, "FN"},
    {"3", "MAGENTA", kMagenta, "TRUE VIDEO", "#", nullptr, "LINE"},
    {"4", "GREEN", kGreen, "INV.VIDEO", "$", nullptr, "OPEN #"},
    {"5", "CYAN", kCyan, "\xE2\x86\x90", "%", nullptr, "CLOSE #"},
    {"6", "YELLOW", kYellow, "\xE2\x86\x93", "&", nullptr, "MOVE"},
    {"7", "WHITE", kWhite, "\xE2\x86\x91", "'", nullptr, "ERASE"},
    {"8", nullptr, 0, "\xE2\x86\x92", "(", nullptr, "POINT"},
    {"9", nullptr, 0, "GRAPHICS", ")", nullptr, "CAT"},
    {"0", "BLACK", 0, "DELETE", "_", nullptr, "FORMAT"},
};

constexpr Rubber kRubberLetters[] = {
    {"Q", "SIN", kGreen, nullptr, "<=", "PLOT", "ASN"},       {"W", "COS", kGreen, nullptr, "<>", "DRAW", "ACS"},
    {"E", "TAN", kGreen, nullptr, ">=", "REM", "ATN"},        {"R", "INT", kGreen, nullptr, "<", "RUN", "VERIFY"},
    {"T", "RND", kGreen, nullptr, ">", "RAND", "MERGE"},      {"Y", "STR$", kGreen, nullptr, "AND", "RETURN", "["},
    {"U", "CHR$", kGreen, nullptr, "OR", "IF", "]"},          {"I", "CODE", kGreen, nullptr, "AT", "INPUT", "IN"},
    {"O", "PEEK", kGreen, nullptr, ";", "POKE", "OUT"},       {"P", "TAB", kGreen, nullptr, "\"", "PRINT", "\xC2\xA9"},
    {"A", "READ", kGreen, nullptr, "STOP", "NEW", "~"},       {"S", "RESTORE", kGreen, nullptr, "NOT", "SAVE", "|"},
    {"D", "DATA", kGreen, nullptr, "STEP", "DIM", "\\"},      {"F", "SGN", kGreen, nullptr, "TO", "FOR", "{"},
    {"G", "ABS", kGreen, nullptr, "THEN", "GOTO", "}"},       {"H", "SQR", kGreen, nullptr, "\xE2\x86\x91", "GOSUB", "CIRCLE"},
    {"J", "VAL", kGreen, nullptr, "-", "LOAD", "VAL$"},       {"K", "LEN", kGreen, nullptr, "+", "LIST", "SCREEN$"},
    {"L", "USR", kGreen, nullptr, "=", "LET", "ATTR"},        {"Z", "LN", kGreen, nullptr, ":", "COPY", "BEEP"},
    {"X", "EXP", kGreen, nullptr, "\xC2\xA3", "CLEAR", "INK"}, {"C", "L PRINT", kGreen, nullptr, "?", "CONT", "PAPER"},
    {"V", "L LIST", kGreen, nullptr, "/", "CLS", "FLASH"},    {"B", "BIN", kGreen, nullptr, "*", "BORDER", "BRIGHT"},
    {"N", "IN KEY$", kGreen, nullptr, ",", "NEXT", "OVER"},   {"M", "PI", kGreen, nullptr, ".", "PAUSE", "INVERSE"},
};

KeyCap rubber(const Rubber& r, int graphic_index = -1) {
  std::vector<KeyLegend> l;
  if (r.above != nullptr) {
    auto above = text(Place::Above, r.above, r.above_color);
    above.boxed = std::string(r.above) == "BLACK";  // black ink can't be printed on a black case
    l.push_back(above);
  }
  if (r.above2 != nullptr) {
    l.push_back(text(Place::Above, r.above2, kWhite));
  }
  l.push_back(text(Place::Main, r.key));
  if (graphic_index >= 0) {
    l.push_back(graphic(Place::TopRight, kGraphic[graphic_index]));
    l.push_back(text(Place::BottomRight, r.symbol, kRed));
  } else {
    l.push_back(text(Place::TopRight, r.symbol, kRed));
    if (r.keyword != nullptr) {
      l.push_back(text(Place::BottomRight, r.keyword, kWhite));
    }
  }
  if (r.below != nullptr) {
    l.push_back(text(Place::Below, r.below, kRed));
  }
  return key(r.key, std::move(l));
}

std::vector<KeyboardRow> rubber48() {
  KeyboardRow numbers;
  for (int i = 0; i < 10; ++i) {
    numbers.keys.push_back(rubber(kRubberNumbers[i], i < 8 ? i : -1));
  }
  KeyboardRow q{{}, 0.5f};
  KeyboardRow a{{}, 0.75f};
  KeyboardRow z;
  z.keys.push_back(key("Caps Shift", {text(Place::Main, "CAPS SHIFT")}, 1.3f, true));
  for (const auto& r : kRubberLetters) {
    const char c = r.key[0];
    auto& row = std::string_view("QWERTYUIOP").find(c) != std::string_view::npos   ? q
                : std::string_view("ASDFGHJKL").find(c) != std::string_view::npos ? a
                                                                                   : z;
    row.keys.push_back(rubber(r));
  }
  a.keys.push_back(key("Return", {text(Place::Main, "ENTER")}));
  z.keys.push_back(key("Symbol Shift", {text(Place::Main, "SYMBOL SHIFT", kRed)}, 1.0f, true));
  z.keys.push_back(key("Space", {text(Place::Top, "BREAK"), text(Place::Main, "SPACE")}, 1.6f));
  return {numbers, q, a, z};
}

// ---- Spectrum+ and 128K: the legends on the keys ----

struct Plus {
  const char* key;
  const char* top1;    // extended mode
  const char* top2;    // extended mode with symbol shift
  const char* middle;  // the keyword
  const char* symbol;  // symbol shift
};

constexpr Plus kPlusNumbers[] = {
    {"1", "BLUE", "DEF FN", nullptr, "!"},  {"2", "RED", "FN", nullptr, "@"},
    {"3", "MGNTA", "LINE", nullptr, "#"},   {"4", "GREEN", "OPEN #", nullptr, "$"},
    {"5", "CYAN", "CLOSE #", nullptr, "%"}, {"6", "YELLOW", "MOVE", nullptr, "&"},
    {"7", "WHITE", "ERASE", nullptr, "'"},  {"8", "POINT", nullptr, nullptr, "("},
    {"9", "CAT", nullptr, nullptr, ")"},    {"0", "BLACK", "FORMAT", nullptr, "_"},
};

constexpr Plus kPlusLetters[] = {
    {"Q", "SIN", "ASN", "PLOT", "<="},       {"W", "COS", "ACS", "DRAW", "<>"},
    {"E", "TAN", "ATN", "REM", ">="},        {"R", "INT", "VERIFY", "RUN", "<"},
    {"T", "RND", "MERGE", "RAND", ">"},      {"Y", "STR$", "[", "RETURN", "AND"},
    {"U", "CHR$", "]", "IF", "OR"},          {"I", "CODE", "IN", "INPUT", "AT"},
    {"O", "PEEK", "OUT", "POKE", ";"},       {"P", "TAB", "\xC2\xA9", "PRINT", "\""},
    {"A", "READ", "~", "NEW", "STOP"},       {"S", "RESTR", "|", "SAVE", "NOT"},
    {"D", "DATA", "\\", "DIM", "STEP"},      {"F", "SGN", "{", "FOR", "TO"},
    {"G", "ABS", "}", "GOTO", "THEN"},       {"H", "SQR", "CIRCLE", "GOSUB", "\xE2\x86\x91"},
    {"J", "VAL", "VAL$", "LOAD", "-"},       {"K", "LEN", "SCRN$", "LIST", "+"},
    {"L", "USR", "ATTR", "LET", "="},        {"Z", "LN", "BEEP", "COPY", ":"},
    {"X", "EXP", "INK", "CLEAR", "\xC2\xA3"}, {"C", "LPRINT", "PAPER", "CONT", "?"},
    {"V", "LLIST", "FLASH", "CLS", "/"},     {"B", "BIN", "BRIGHT", "BORDER", "*"},
    {"N", "INKEY$", "OVER", "NEXT", nullptr}, {"M", "PI", "INVERS", "PAUSE", nullptr},
};

KeyCap plus(const Plus& p, int graphic_index = -1) {
  std::vector<KeyLegend> l;
  for (const char* t : {p.top1, p.top2}) {
    if (t != nullptr) {
      l.push_back(text(Place::Top, t));
    }
  }
  if (graphic_index >= 0) {
    l.push_back(graphic(Place::Middle, kGraphic[graphic_index]));
  }
  if (p.middle != nullptr) {
    l.push_back(text(Place::Middle, p.middle));
  }
  if (p.symbol != nullptr) {
    // beside the block graphic on the number keys, under the keyword on the letters
    l.push_back(text(graphic_index >= 0 ? Place::TopRight : Place::Middle, p.symbol));
  }
  l.push_back(text(Place::Main, p.key));
  return key(p.key, std::move(l));
}

// ---- +2, +2A, +3: the symbol above the character, a few words ----

const char* plus2_symbol(char c) {
  switch (c) {
  case '1': return "!";
  case '2': return "@";
  case '3': return "#";
  case '4': return "$";
  case '5': return "%";
  case '6': return "&";
  case '7': return "'";
  case '8': return "(";
  case '9': return ")";
  case '0': return "_";
  case 'R': return "< RUN";
  case 'T': return ">";
  case 'I': return "CODE";
  case 'H': return "\xE2\x86\x91";
  case 'J': return "- LOAD";
  case 'K': return "+";
  case 'L': return "=";
  case 'Z': return ":";
  case 'X': return "\xC2\xA3";
  case 'C': return "?";
  case 'V': return "/";
  case 'B': return "*";
  default: return nullptr;
  }
}

KeyCap plus2(char c) {
  std::vector<KeyLegend> l;
  if (const char* s = plus2_symbol(c)) {
    l.push_back(text(Place::Top, s));
  }
  l.push_back(text(Place::Main, std::string(1, c)));
  return key(std::string(1, c), std::move(l));
}

// The 58-key arrangement shared by the Spectrum+, 128K, +2, +2A and +3: the extra keys in their
// places, ENTER over two rows, two CAPS SHIFTs and two SYMBOL SHIFTs.
std::vector<KeyboardRow> keys58(KeyboardModel k) {
  const bool p = k == KeyboardModel::Plus;
  const auto word = [](std::string control, std::string label, float width = 1.0f, bool sticky = false) {
    return key(std::move(control), {text(Place::Main, std::move(label))}, width, sticky);
  };
  const auto letter = [&](char c) -> KeyCap {
    if (!p) {
      return plus2(c);
    }
    for (const auto& r : kPlusLetters) {
      if (r.key[0] == c) {
        return plus(r);
      }
    }
    for (int i = 0; i < 10; ++i) {
      if (kPlusNumbers[i].key[0] == c) {
        return plus(kPlusNumbers[i], i < 8 ? i : -1);
      }
    }
    return word(std::string(1, c), std::string(1, c));
  };
  const auto letters = [&](std::string_view s) {
    std::vector<KeyCap> out;
    for (const char c : s) {
      out.push_back(letter(c));
    }
    return out;
  };
  const auto row = [](std::vector<KeyCap> a, const std::vector<KeyCap>& b, std::vector<KeyCap> c) {
    a.insert(a.end(), b.begin(), b.end());
    a.insert(a.end(), c.begin(), c.end());
    return KeyboardRow{std::move(a), 0.0f};
  };
  const char* symb = p ? "SYMBOL SHIFT" : "SYMB SHIFT";
  return {
      row({word("True Video", "TRUE VIDEO", 1.25f), word("Inv Video", "INV VIDEO", 1.25f)}, letters("1234567890"),
          {word("Break", "BREAK", 1.5f)}),
      row({word("Delete", "DELETE", 1.5f), word("Graph", "GRAPH")}, letters("QWERTYUIOP"), {word("Return", "ENTER", 1.5f)}),
      row({word("Extend Mode", "EXTEND MODE", 1.5f), word("Edit", "EDIT")}, letters("ASDFGHJKL"),
          {word("Return", "ENTER", 2.5f)}),
      row({word("Caps Shift", "CAPS SHIFT", 2.0f, true), word("Caps Lock", "CAPS LOCK")}, letters("ZXCVBNM"),
          {word("Period", "."), word("Caps Shift", "CAPS SHIFT", 3.0f, true)}),
      row({word("Symbol Shift", symb, 1.25f, true), word("Semi-Colon", ";"), word("Quote", "\"")},
          {word("Left Cursor", p ? "\xE2\x86\x90" : "<"), word("Right Cursor", p ? "\xE2\x86\x92" : ">"),
           word("Space", "", 4.5f), word("Up Cursor", p ? "\xE2\x86\x91" : "^"), word("Down Cursor", p ? "\xE2\x86\x93" : "v"),
           word("Comma", ",")},
          {word("Symbol Shift", symb, 1.25f, true)}),
  };
}

// ---- the Timex machines: 42 typewriter keys, from photographs of a TS2068 and a TC2048 ----

// On the case above a key, the colour (number keys) and the shifted function or extended word; on the key, its
// character, its keyword and, white on a black strip, its symbol; on the case below it, the other extended word.
KeyCap timex_key(const Rubber& r, int graphic_index, bool is_2068) {
  std::vector<KeyLegend> l;
  if (r.above2 != nullptr && r.above != nullptr) {
    l.push_back(text(Place::Above, r.above, r.above_color));
  }
  l.push_back(text(Place::Above, r.above2 != nullptr ? r.above2 : r.above));
  l.push_back(text(Place::Main, r.key));
  if (graphic_index >= 0) {
    l.push_back(graphic(Place::TopRight, kGraphic[graphic_index]));
  }
  if (r.keyword != nullptr) {
    // (two are shortened to fit)
    const std::string_view word = r.keyword;
    l.push_back(text(Place::Middle, word == "RETURN" ? "RETRN" : word == "BORDER" ? "BORDR" : r.keyword));
  }
  l.push_back(text(Place::BottomRight, r.symbol));
  std::string below = r.below;
  if (is_2068) {
    // the 2068's own BASIC words, where the Spectrum has characters
    switch (r.key[0]) {
    case 'P': below = "RESET"; break;
    case 'A': below = "FREE"; break;
    case 'S': below = "STICK"; break;
    case 'F': below = "ON ERR"; break;
    case 'G': below = "SOUND"; break;
    default: break;
    }
  }
  l.push_back(text(Place::Below, std::move(below)));
  return key(r.key, std::move(l));
}

std::vector<KeyboardRow> timex(bool is_2068) {
  const auto word = [](const char* control, const char* label, float width, bool sticky) {
    return key(control, {text(Place::Main, label)}, width, sticky);
  };
  KeyboardRow numbers;
  for (int i = 0; i < 10; ++i) {
    numbers.keys.push_back(timex_key(kRubberNumbers[i], i < 8 ? i : -1, is_2068));
  }
  KeyboardRow q{{}, 0.5f};
  KeyboardRow a{{}, 0.75f};
  KeyboardRow z;
  z.keys.push_back(word("Caps Shift", "CAPS SHIFT", 1.25f, true));
  for (const auto& r : kRubberLetters) {
    const char c = r.key[0];
    auto& row = std::string_view("QWERTYUIOP").find(c) != std::string_view::npos  ? q
                : std::string_view("ASDFGHJKL").find(c) != std::string_view::npos ? a
                                                                                  : z;
    row.keys.push_back(timex_key(r, -1, is_2068));
  }
  a.keys.push_back(word("Return", "ENTER", 1.75f, false));
  z.keys.push_back(word("Symbol Shift", "SYMBL SHIFT", 1.0f, true));
  z.keys.push_back(word("Break", "BREAK", 1.0f, false));
  z.keys.push_back(word("Caps Shift", "CAPS SHIFT", 1.25f, true));
  KeyboardRow space{{word("Space", "", 7.0f, false)}, 2.25f};
  return {numbers, q, a, z, space};
}

// ---- the 48K clones, from photographs of each ----

// The row of a 40-key keyboard that a letter is in: 0 for Q to P, 1 for A to L, 2 for Z to M.
std::size_t letter_row(char letter) {
  if (std::string_view("QWERTYUIOP").find(letter) != std::string_view::npos) {
    return 0;
  }
  return std::string_view("ASDFGHJKL").find(letter) != std::string_view::npos ? 1 : 2;
}

// Microdigital's words where Sinclair's differ: TRACE for the copyright sign, UDG for the pound, SOUND for BEEP.
Rubber microdigital(Rubber printed) {
  switch (printed.key[0]) {
  case 'P': printed.below = "TRACE"; break;
  case 'X': printed.symbol = "UDG"; break;
  case 'Z': printed.below = "SOUND"; break;
  default: break;
  }
  return printed;
}

// The TK90X: the 48K's keys in their places, the extended words above them in blue.
std::vector<KeyboardRow> tk90x() {
  auto rows = rubber48();
  for (const auto& letter : kRubberLetters) {
    auto printed = microdigital(letter);
    printed.above_color = kBlue;
    for (auto& existing : rows[letter_row(letter.key[0]) + 1].keys) {
      if (existing.control == std::string("Key ") + letter.key) {
        existing = rubber(printed);
      }
    }
  }
  return rows;
}

// The TK95: 57 full-travel keys and a space bar, the function keys at the sides blue.
KeyCap tk95_key(const Rubber& letter, int graphic_index = -1) {
  const auto printed = microdigital(letter);
  std::vector<KeyLegend> legends{text(Place::Main, printed.key)};
  if (graphic_index >= 0) {
    legends.push_back(graphic(Place::TopRight, kGraphic[graphic_index]));
  }
  if (printed.keyword != nullptr) {
    legends.push_back(text(Place::TopRight, printed.symbol));
    legends.push_back(text(Place::BottomRight, printed.keyword));
  } else {
    legends.push_back(text(Place::BottomRight, printed.symbol));
  }
  if (printed.keyword != nullptr && printed.above != nullptr) {
    legends.push_back(text(Place::Below, printed.above));
  }
  legends.push_back(text(Place::Below, printed.below));
  return key(printed.key, std::move(legends));
}

std::vector<KeyboardRow> tk95() {
  const auto word = [](const char* control, const char* label, float width = 1.0f, bool sticky = false) {
    return key(control, {text(Place::Main, label)}, width, sticky);
  };
  const auto blue = [&word](const char* control, const char* label, float width, bool sticky = false) {
    auto cap = word(control, label, width, sticky);
    cap.accent = true;
    return cap;
  };
  const auto sign = [](const char* control, const char* label) { return key(control, {text(Place::Main, label)}); };
  std::vector<KeyboardRow> rows(5);
  rows[0].keys.push_back(blue("Edit", "EDIT", 1.25f));
  for (int i = 0; i < 10; ++i) {
    rows[0].keys.push_back(tk95_key(kRubberNumbers[i], i < 8 ? i : -1));
  }
  rows[1].keys.push_back(blue("Graph", "GRAPHICS", 1.75f));
  rows[2].keys.push_back(blue("Extend Mode", "EXTENDED MODE", 2.0f));
  rows[3].keys.push_back(blue("Caps Shift", "CAPS SHIFT", 1.5f, true));
  rows[3].keys.push_back(word("Caps Lock", "CAPS LOCK"));
  for (const auto& letter : kRubberLetters) {
    rows[letter_row(letter.key[0]) + 1].keys.push_back(tk95_key(letter));
  }
  rows[0].keys.push_back(sign("Quote", "\""));
  rows[0].keys.push_back(word("True Video", "TRUE VIDEO"));
  rows[0].keys.push_back(word("Inv Video", "INVERSE VIDEO"));
  rows[0].keys.push_back(blue("Break", "BREAK", 1.0f));
  rows[1].keys.push_back(sign("Up Cursor", "\xE2\x86\x91"));
  rows[1].keys.push_back(sign("Down Cursor", "\xE2\x86\x93"));
  rows[1].keys.push_back(blue("Return", "ENTER", 1.5f));
  rows[2].keys.push_back(sign("Semi-Colon", ";"));
  rows[2].keys.push_back(sign("Left Cursor", "\xE2\x86\x90"));
  rows[2].keys.push_back(sign("Right Cursor", "\xE2\x86\x92"));
  rows[2].keys.push_back(blue("Delete", "DELETE", 1.25f));
  rows[3].keys.push_back(sign("Period", "."));
  rows[3].keys.push_back(sign("Comma", ","));
  rows[3].keys.push_back(word("Caps Shift", "CAPS SHIFT", 1.0f, true));
  rows[3].keys.push_back(blue("Symbol Shift", "SYMBOL SHIFT", 2.75f, true));
  rows[4] = KeyboardRow{{word("Space", "", 9.0f)}, 2.9f};
  return rows;
}

// The Didaktik Gama: 40 full-travel keys with a 48K's legends, all of them on the key.
KeyCap gama_key(const Rubber& printed, int graphic_index = -1) {
  std::vector<KeyLegend> legends{text(Place::Main, printed.key)};
  if (printed.keyword != nullptr) {
    legends.push_back(text(Place::TopRight, printed.above));
    legends.push_back(text(Place::TopRight, printed.symbol, kRed));
    legends.push_back(text(Place::TopRight, printed.keyword));
  } else {
    if (printed.above != nullptr) {
      legends.push_back(text(Place::Top, printed.above));
    }
    if (printed.above2 != nullptr) {
      legends.push_back(text(Place::Top, printed.above2));
    }
    if (graphic_index >= 0) {
      legends.push_back(graphic(Place::Middle, kGraphic[graphic_index]));
    }
    legends.push_back(text(Place::BottomRight, printed.symbol, kRed));
  }
  legends.push_back(text(Place::Below, printed.below, kRed));
  auto cap = key(printed.key, std::move(legends));
  cap.modifier = printed.keyword == nullptr; // (the number keys are laid out their own way)
  return cap;
}

std::vector<KeyboardRow> didaktik_gama() {
  const auto word = [](const char* control, const char* label, float width, bool sticky = false) {
    return key(control, {text(Place::Main, label)}, width, sticky);
  };
  KeyboardRow numbers{{}, 0.2f};
  for (int i = 0; i < 10; ++i) {
    numbers.keys.push_back(gama_key(kRubberNumbers[i], i < 8 ? i : -1));
  }
  std::vector<KeyboardRow> rows{numbers, {{}, 0.6f}, {{}, 1.05f}, {}};
  rows[3].keys.push_back(word("Caps Shift", "CAPS SHIFT", 1.5f, true));
  for (const auto& letter : kRubberLetters) {
    rows[letter_row(letter.key[0]) + 1].keys.push_back(gama_key(letter));
  }
  rows[2].keys.push_back(word("Return", "ENTER", 1.0f));
  auto symbol_shift = key("Symbol Shift", {text(Place::Main, "SYMBOL SHIFT", kRed)}, 1.0f, true);
  rows[3].keys.push_back(std::move(symbol_shift));
  rows[3].keys.push_back(word("Space", "BREAK SPACE", 1.5f));
  return rows;
}

KeyCap gap(float width) { return KeyCap{{}, {}, {}, width, false, {}}; }

// The machine's own RESET, which isn't in the matrix.
KeyCap reset_key(const char* printed) {
  auto cap = key("", {text(Place::Main, printed)});
  cap.control = "Reset";
  return cap;
}

// The Didaktik M: the Gama's forty keys in cream, four cursor keys and RESET (from a photograph).
std::vector<KeyboardRow> didaktik_m() {
  auto rows = didaktik_gama();
  rows[0].indent = 0.05f;
  rows[1].indent = 0.55f;
  rows[2].indent = 1.05f;
  const auto arrow = [](const char* control, const char* printed) {
    auto cap = key(control, {text(Place::Main, printed)});
    cap.accent = true;
    return cap;
  };
  // (8 and 9 have the ROM's flash and bright switches, F.B.OFF and F.B.ON, where the 48K has nothing)
  rows[0].keys[7].legends.push_back(text(Place::TopRight, "F.B.OFF"));
  rows[0].keys[8].legends.push_back(text(Place::TopRight, "F.B.ON"));
  auto reset = reset_key("RESET");
  reset.accent = true;
  rows[0].keys.push_back(gap(4.2f));
  rows[0].keys.push_back(std::move(reset));
  rows[2].keys.push_back(gap(1.65f));
  rows[2].keys.push_back(arrow("Up Cursor", "\xE2\x86\x91"));
  rows[3].keys.push_back(gap(0.7f));
  rows[3].keys.push_back(arrow("Left Cursor", "\xE2\x86\x90"));
  rows[3].keys.push_back(arrow("Down Cursor", "\xE2\x86\x93"));
  rows[3].keys.push_back(arrow("Right Cursor", "\xE2\x86\x92"));
  return rows;
}

// The Hobbit (from a photograph): on each key its character, the Cyrillic letter in the same place, and two of the
// Spectrum's words.
struct HobbitKey {
  const char* control;
  const char* label;
  const char* corner;  // the Cyrillic letter, or the shifted character
  const char* first;
  const char* second;
  float width = 1.0f;
  bool grey = false;
};

KeyCap hobbit_key(const HobbitKey& printed) {
  std::vector<KeyLegend> legends{text(Place::Main, printed.label)};
  if (printed.corner != nullptr) {
    legends.push_back(text(Place::TopRight, printed.corner));
  }
  if (printed.first != nullptr) {
    legends.push_back(text(Place::Middle, printed.first));
  }
  if (printed.second != nullptr) {
    legends.push_back(text(Place::BottomRight, printed.second));
  }
  const std::string_view control = printed.control;
  auto cap = key(printed.control, std::move(legends), printed.width, control == "Caps Shift" || control == "Symbol Shift");
  cap.modifier = printed.grey;
  return cap;
}

constexpr HobbitKey kHobbitTop[] = {
    {"Paper", "PAPER", nullptr, nullptr, "INK", 1.4f, true},
    {"Bright", "BRIGHT", nullptr, nullptr, "FLASH", 1.4f, true},
    {"Over", "OVER", nullptr, nullptr, "INVERSE", 1.4f, true},
    {"Verify", "VERIFY", nullptr, nullptr, "MERGE", 1.4f, true},
    {"LPrint", "LPRINT", nullptr, nullptr, "LLIST", 1.4f, true},
    {"", "", nullptr, nullptr, nullptr, 3.1f},
    {"Move", "MOVE", nullptr, nullptr, "ERASE", 1.4f, true},
    {"Open", "OPEN#", nullptr, nullptr, "CLOSE#", 1.4f, true},
    {"Cat", "CAT", nullptr, nullptr, "FORMAT", 1.4f, true},
    {"", "", nullptr, nullptr, nullptr, 0.75f},
    {"Shadow", "PAGE", nullptr, nullptr, "SHADOW", 1.4f, true},
};
constexpr HobbitKey kHobbitNumbers[] = {
    {"Delete", "DEL", "!", nullptr, nullptr, 1.0f, true},
    {"Colon", ":", "?", nullptr, nullptr},
    {"1", "1", nullptr, nullptr, "BLUE"},
    {"2", "2", nullptr, nullptr, "RED"},
    {"3", "3", nullptr, nullptr, "MAGENTA"},
    {"4", "4", nullptr, nullptr, "GREEN"},
    {"5", "5", nullptr, nullptr, "CYAN"},
    {"6", "6", nullptr, nullptr, "YELLOW"},
    {"7", "7", nullptr, nullptr, "WHITE"},
    {"8", "8", nullptr, nullptr, "BRIGHT"},
    {"9", "9", nullptr, nullptr, "FLASH"},
    {"0", "0", nullptr, nullptr, "BLACK"},
    {"Left Paren", "(", nullptr, nullptr, "INVERSE"},
    {"Right Paren", ")", "%", nullptr, nullptr},
    {"Break", "BREAK", nullptr, nullptr, "GRAPH", 1.45f, true},
    {"", "", nullptr, nullptr, nullptr, 0.75f},
    {"Plus", "+", nullptr, nullptr, "SIN"},
    {"Minus", "-", nullptr, nullptr, "COS"},
    {"Asterisk", "*", nullptr, nullptr, "TAN"},
};
constexpr HobbitKey kHobbitQ[] = {
    {"Edit", "EDIT", ";", nullptr, nullptr, 1.45f, true},
    {"Q", "Q", "\xD0\x99", "PLOT", "POINT"},
    {"W", "W", "\xD0\xA6", "DRAW", "CIRCLE"},
    {"E", "E", "\xD0\xA3", "REM", "PI"},
    {"R", "R", "\xD0\x9A", "RUN", "READ"},
    {"T", "T", "\xD0\x95", "RAND", "RND"},
    {"Y", "Y", "\xD0\x9D", "RETURN", "ATTR"},
    {"U", "U", "\xD0\x93", "IF", "THEN"},
    {"I", "I", "\xD0\xA8", "INPUT", "INKEY$"},
    {"O", "O", "\xD0\xA9", "POKE", "PEEK"},
    {"P", "P", "\xD0\x97", "PRINT", "AT"},
    {"Out", "\xD0\xA5", nullptr, "OUT", "IN"},
    {"Left Bracket", "[", "{", nullptr, nullptr},
    {"Right Bracket", "]", "}", nullptr, nullptr},
    {"Return", "ENTER", nullptr, nullptr, nullptr, 1.0f, true},
    {"", "", nullptr, nullptr, nullptr, 0.75f},
    {"Slash", "/", nullptr, nullptr, "ASN"},
    {"Caret", "\xE2\x86\x91", nullptr, nullptr, "ACS"},
    {"Period", ".", nullptr, nullptr, "ATN"},
};
constexpr HobbitKey kHobbitA[] = {
    {"Rus Lat", "RUS/LAT", nullptr, nullptr, nullptr, 1.6f, true},
    {"A", "A", "\xD0\xA4", "NEW", "RESTR"},
    {"S", "S", "\xD0\xAB", "SAVE", "LINE"},
    {"D", "D", "\xD0\x92", "DIM", "DATA"},
    {"F", "F", "\xD0\x90", "FOR", "TO"},
    {"G", "G", "\xD0\x9F", "GO TO", "STEP"},
    {"H", "H", "\xD0\xA0", "GOSUB", "TAB"},
    {"J", "J", "\xD0\x9E", "LOAD", "CODE"},
    {"K", "K", "\xD0\x9B", "LIST", "BIN"},
    {"L", "L", "\xD0\x94", "LET", "USR"},
    {"Beep", "\xD0\x96", nullptr, nullptr, "BEEP"},
    {"Quote", "\"", "\xD0\xAD", nullptr, "_"},
    {"Ampersand", "&", "|", nullptr, nullptr},
    {"Return", "ENTER", nullptr, nullptr, nullptr, 1.85f, true},
    {"", "", nullptr, nullptr, nullptr, 0.75f},
    {"Comma", ",", nullptr, nullptr, "LN"},
    {"Equals", "=", nullptr, nullptr, "EXP"},
    {"Greater", ">", nullptr, nullptr, "SQR"},
};
constexpr HobbitKey kHobbitZ[] = {
    {"Caps Lock", "C LOCK", nullptr, nullptr, "FN", 1.0f, true},
    {"Register", "C SHIFT", nullptr, nullptr, "DEF FN", 1.0f, true},
    {"Z", "Z", "\xD0\xAF", "COPY", "VAL"},
    {"X", "X", "\xD0\xA7", "CLEAR", "VAL$"},
    {"C", "C", "\xD0\xA1", "CONT", "CHR$"},
    {"V", "V", "\xD0\x9C", "CLS", "LEN"},
    {"B", "B", "\xD0\x98", "BORDER", "STR$"},
    {"N", "N", "\xD0\xA2", "NEXT", "SCREEN$"},
    {"M", "M", "\xD0\xAC", "PAUSE", "STOP"},
    {"Pound", "\xC2\xA3", "\xD0\x91", nullptr, "\\"},
    {"At", "@", "\xD0\xAE", nullptr, "\xC2\xA9"},
    {"Apostrophe", "'", "\xD0\xAA", nullptr, "~"},
    {"", "", nullptr, nullptr, nullptr, 1.25f},
    {"Up Cursor", "\xE2\x86\x91", nullptr, nullptr, nullptr, 1.0f, true},
    {"", "", nullptr, nullptr, nullptr, 1.95f},
    {"Less", "<", nullptr, nullptr, "INT"},
    {"Greater Equal", ">=", nullptr, nullptr, "ABS"},
    {"Less Equal", "<=", nullptr, nullptr, "SGN"},
};
constexpr HobbitKey kHobbitSpace[] = {
    {"Caps Shift", "\xE2\x87\xA9", nullptr, nullptr, nullptr, 1.8f, true},
    {"Symbol Shift", "SIMBOL SHIFT", nullptr, nullptr, nullptr, 1.2f, true},
    {"Space", "", nullptr, nullptr, nullptr, 7.0f},
    {"Caps Shift", "\xE2\x87\xA9", nullptr, nullptr, nullptr, 2.0f, true},
    {"Left Cursor", "\xE2\x86\x90", nullptr, nullptr, nullptr, 1.25f, true},
    {"Down Cursor", "\xE2\x86\x93", nullptr, nullptr, nullptr, 1.0f, true},
    {"Right Cursor", "\xE2\x86\x92", nullptr, nullptr, nullptr, 1.2f, true},
    {"", "", nullptr, nullptr, nullptr, 0.75f},
    {"Not Equal", "<>", nullptr, nullptr, "AND"},
    {"Dollar", "$", nullptr, nullptr, "OR"},
    {"Hash", "#", nullptr, nullptr, "NOT"},
};

std::vector<KeyboardRow> hobbit() {
  const auto row = [](std::span<const HobbitKey> keys, float indent = 0.0f) {
    KeyboardRow out{{}, indent};
    for (const auto& printed : keys) {
      out.keys.push_back(*printed.control == '\0' ? gap(printed.width) : hobbit_key(printed));
    }
    return out;
  };
  std::vector<KeyboardRow> rows{row(kHobbitTop, 0.4f), row(kHobbitNumbers), row(kHobbitQ),
                                row(kHobbitA),         row(kHobbitZ),       row(kHobbitSpace)};
  auto reset = reset_key("RESET");
  reset.width = 1.4f;
  reset.accent = true;
  rows[0].keys.push_back(std::move(reset));
  return rows;
}

// The Byte (from photographs on zxbyte.ru): white keys with the Cyrillic letter large, the Latin one small at its left
// and the Spectrum's words round them, and grey-green keys with Russian words. (The ten keys for games at its right are
// not drawn.)
struct ByteLetter {
  const char* control;
  const char* cyrillic;
};

constexpr ByteLetter kByteQ[] = {
    {"Q", "\xD0\x99"}, {"W", "\xD0\xA6"}, {"E", "\xD0\xA3"}, {"R", "\xD0\x9A"}, {"T", "\xD0\x95"},
    {"Y", "\xD0\x9D"}, {"U", "\xD0\x93"}, {"I", "\xD0\xA8"}, {"O", "\xD0\xA9"}, {"P", "\xD0\x97"},
};
constexpr ByteLetter kByteA[] = {
    {"A", "\xD0\xA4"}, {"S", "\xD0\xAB"}, {"D", "\xD0\x92"}, {"F", "\xD0\x90"}, {"G", "\xD0\x9F"},
    {"H", "\xD0\xA0"}, {"J", "\xD0\x9E"}, {"K", "\xD0\x9B"}, {"L", "\xD0\x94"},
};
constexpr ByteLetter kByteZ[] = {
    {"Z", "\xD0\xAF"}, {"X", "\xD0\xA7"}, {"C", "\xD0\xA1"}, {"V", "\xD0\x9C"},
    {"B", "\xD0\x98"}, {"N", "\xD0\xA2"}, {"M", "\xD0\xAC"},
};
constexpr const char* kByteColours[] = {"\xD0\xA1\xD0\x98\xD0\x9D\xD0\x98\xD0\x99",
                                        "\xD0\x9A\xD0\xA0\xD0\x90\xD0\xA1\xD0\x9D",
                                        "\xD0\x9F\xD0\xA3\xD0\xA0\xD0\x9F",
                                        "\xD0\x97\xD0\x95\xD0\x9B\xD0\x95\xD0\x9D",
                                        "\xD0\x93\xD0\x9E\xD0\x9B\xD0\xA3\xD0\x91",
                                        "\xD0\x96\xD0\x95\xD0\x9B\xD0\xA2",
                                        "\xD0\x91\xD0\x95\xD0\x9B\xD0\xAB\xD0\x99",
                                        "",
                                        "",
                                        "\xD0\xA7\xD0\x95\xD0\xA0\xD0\x9D"};

std::vector<KeyboardRow> byte_keys() {
  const auto word = [](const char* control, const char* label, float width = 1.0f, bool sticky = false) {
    auto cap = key(control, {text(Place::Main, label)}, width, sticky);
    cap.modifier = true;
    return cap;
  };
  const auto plain = [](const char* control, const char* label, const char* over = nullptr) {
    auto cap = key(control, {text(Place::Main, label)});
    if (over != nullptr) {
      cap.legends.push_back(text(Place::Top, over));
    }
    return cap;
  };
  const auto letters = [](KeyboardRow& row, std::span<const ByteLetter> printed) {
    for (const auto& [control, cyrillic] : printed) {
      const auto* words = std::ranges::find(kPlusLetters, std::string_view(control),
                                            [](const Plus& p) { return std::string_view(p.key); });
      std::vector<KeyLegend> legends{text(Place::Main, cyrillic), text(Place::Middle, control),
                                     text(Place::Top, words->middle),
                                     text(Place::Below, std::string(words->top1) + ' ' + words->top2)};
      if (words->symbol != nullptr) {
        legends.push_back(text(Place::TopRight, words->symbol));
      }
      row.keys.push_back(key(control, std::move(legends)));
    }
  };
  std::vector<KeyboardRow> rows(5);

  rows[0].keys.push_back(word("True Video", "\xD0\x9F\xD0\x9E\xD0\x97\xD0\x98\xD0\xA2"));
  rows[0].keys.push_back(word("Inv Video", "\xD0\x9D\xD0\x95\xD0\x93\xD0\x90\xD0\xA2"));
  for (int i = 0; i < 10; ++i) {
    const auto& printed = kPlusNumbers[i];
    std::vector<KeyLegend> legends{text(Place::Main, printed.key), text(Place::TopRight, printed.symbol)};
    if (i < 8) {
      legends.push_back(graphic(Place::Middle, kGraphic[i]));
    }
    std::string below = kByteColours[i];
    for (const char* t : {i == 7 || i == 8 ? printed.top1 : nullptr, printed.top2}) {
      if (t != nullptr) {
        below += (below.empty() ? "" : " ") + std::string(t);
      }
    }
    legends.push_back(text(Place::Below, below));
    rows[0].keys.push_back(key(printed.key, std::move(legends)));
  }
  rows[0].keys.push_back(word("Lat", "\xD0\x9B\xD0\x90\xD0\xA2"));
  rows[0].keys.push_back(word("Rus Lat", "\xD0\x9B\xD0\x90\xD0\xA2/\xD0\xA0\xD0\xA3\xD0\xA1"));
  rows[0].keys.push_back(word("Break", "\xD0\x9E\xD0\xA1\xD0\xA2\xD0\x90\xD0\x9D\xD0\x9E\xD0\x92", 1.5f));

  rows[1].keys.push_back(word("Delete", "\xD0\xA3\xD0\x94\xD0\x90\xD0\x9B\xD0\x95\xD0\x9D\xD0\x98\xD0\x95", 1.5f));
  rows[1].keys.push_back(word("Graph", "\xD0\x93\xD0\xA0\xD0\x90\xD0\xA4"));
  letters(rows[1], kByteQ);
  rows[1].keys.push_back(plain("PF1", "\xD0\xA5",
                               "\xD0\x9F\xD0\xA4"
                               "1"));
  rows[1].keys.push_back(plain("PF2", "\xD0\xAA",
                               "\xD0\x9F\xD0\xA4"
                               "2"));
  rows[1].keys.push_back(word("Rus", "\xD0\xA0\xD0\xA3\xD0\xA1"));

  rows[2].keys.push_back(word("Extend Mode", "\xD0\xA0\xD0\x95\xD0\x93 2", 1.8f));
  rows[2].keys.push_back(word("Edit", "\xD0\xA0\xD0\x95\xD0\x94"));
  letters(rows[2], kByteA);
  rows[2].keys.push_back(plain("PF3", "\xD0\x96",
                               "\xD0\x9F\xD0\xA4"
                               "3"));
  rows[2].keys.push_back(plain("PF4", "\xD0\xAD",
                               "\xD0\x9F\xD0\xA4"
                               "4"));
  rows[2].keys.push_back(word("Return", "\xD0\x92\xD0\x92\xD0\x9E\xD0\x94", 1.7f));

  rows[3].keys.push_back(
      word("Caps Shift", "\xD0\x9F\xD0\xA0\xD0\x9E\xD0\x9F\xD0\x98\xD0\xA1\xD0\x9D\xD0\xAB\xD0\x95", 2.3f, true));
  rows[3].keys.push_back(word("Caps Lock", "\xD0\x9F\xD0\xA0/\xD0\xA1\xD0\xA2"));
  letters(rows[3], kByteZ);
  rows[3].keys.push_back(plain("PF5", "\xD0\x91",
                               "\xD0\x9F\xD0\xA4"
                               "5"));
  rows[3].keys.push_back(plain("PF6", "\xD0\xAE",
                               "\xD0\x9F\xD0\xA4"
                               "6"));
  rows[3].keys.push_back(plain("Quote", "\""));
  rows[3].keys.push_back(
      word("Caps Shift", "\xD0\x9F\xD0\xA0\xD0\x9E\xD0\x9F\xD0\x98\xD0\xA1\xD0\x9D\xD0\xAB\xD0\x95", 2.2f, true));

  rows[4].keys.push_back(word("Symbol Shift", "\xD0\xA0\xD0\x95\xD0\x93 1", 1.0f, true));
  rows[4].keys.push_back(plain("Colon", ":"));
  rows[4].keys.push_back(plain("Left Cursor", "\xE2\x86\x90"));
  rows[4].keys.push_back(plain("Right Cursor", "\xE2\x86\x92"));
  rows[4].keys.push_back(gap(0.6f));
  rows[4].keys.push_back(key("Space", {text(Place::Main, " ")}, 6.7f));
  rows[4].keys.push_back(gap(0.7f));
  rows[4].keys.push_back(plain("Down Cursor", "\xE2\x86\x93"));
  rows[4].keys.push_back(plain("Up Cursor", "\xE2\x86\x91"));
  rows[4].keys.push_back(plain("Comma", ","));
  rows[4].keys.push_back(word("Symbol Shift", "\xD0\xA0\xD0\x95\xD0\x93 1", 1.0f, true));
  return rows;
}

// The Elwro 800 Junior (from a photograph): cream words on the keys that aren't characters, the Polish letters among the
// others, and BASIC's five disk keys at the left.
std::vector<KeyboardRow> elwro800() {
  const auto word = [](const char* control, const char* label, float width = 1.0f, bool sticky = false) {
    auto cap = key(control, {text(Place::Main, label)}, width, sticky);
    cap.modifier = true;
    return cap;
  };
  const auto shifted = [](const char* control, const char* plain, const char* shift) {
    return key(control, {text(Place::Main, plain), text(Place::Top, shift)});
  };
  const auto letters = [](KeyboardRow& row, std::string_view names) {
    for (const char c : names) {
      const std::string name(1, c);
      row.keys.push_back(key(name, {text(Place::Main, name)}));
    }
  };
  const auto letter = [](const char* control, const char* label) { return key(control, {text(Place::Main, label)}); };
  constexpr float kAfterDiskKeys = 0.6f;
  std::vector<KeyboardRow> rows(5);
  constexpr std::string_view kDigits = "1234567890";
  constexpr const char* kOverDigits[] = {"!", "\"", "#", "\xC2\xA4", "%", "&", "'", "(", ")", "_"};

  rows[0].keys.push_back(word("Dos", "DOS"));
  rows[0].keys.push_back(gap(kAfterDiskKeys));
  rows[0].keys.push_back(word("Escape", "ESC"));
  for (std::size_t i = 0; i < kDigits.size(); ++i) {
    const std::string digit(1, kDigits[i]);
    rows[0].keys.push_back(shifted(digit.c_str(), digit.c_str(), kOverDigits[i]));
  }
  rows[0].keys.push_back(shifted("Semi-Colon", ";", "+"));
  rows[0].keys.push_back(shifted("Colon", ":", "*"));
  rows[0].keys.push_back(shifted("Left Bracket", "[", "{"));
  rows[0].keys.push_back(shifted("Right Bracket", "]", "}"));
  rows[0].keys.push_back(word("Delete", "DEL"));
  rows[0].keys.push_back(word("Backspace", "BS"));

  rows[1].keys.push_back(word("Dir", "DIR"));
  rows[1].keys.push_back(gap(kAfterDiskKeys + 0.4f));
  rows[1].keys.push_back(word("Tab", "TAB"));
  letters(rows[1], "QWERTYUIOP");
  rows[1].keys.push_back(letter("O Acute", "\xC3\x93"));
  rows[1].keys.push_back(letter("Z Dot", "\xC5\xBB"));
  rows[1].keys.push_back(letter("Z Acute", "\xC5\xB9"));
  rows[1].keys.push_back(shifted("Slash", "/", "?"));
  rows[1].keys.push_back(shifted("Caret", "^", "\xC2\xAF"));

  rows[2].keys.push_back(word("Load", "LOAD"));
  rows[2].keys.push_back(gap(kAfterDiskKeys + 0.6f));
  rows[2].keys.push_back(word("Control", "CTRL", 1.0f, true));
  letters(rows[2], "ASDFGHJKL");
  rows[2].keys.push_back(letter("L Stroke", "\xC5\x81"));
  rows[2].keys.push_back(letter("A Ogonek", "\xC4\x84"));
  rows[2].keys.push_back(letter("E Ogonek", "\xC4\x98"));
  rows[2].keys.push_back(shifted("At", "@", "\\"));
  rows[2].keys.push_back(word("Return", "CR", 1.4f));
  rows[2].keys.push_back(gap(1.4f));
  rows[2].keys.push_back(word("Up Cursor", "\xE2\x86\x91", 1.6f));

  rows[3].keys.push_back(word("Save", "SAVE"));
  rows[3].keys.push_back(gap(kAfterDiskKeys + 1.1f));
  rows[3].keys.push_back(word("Caps Lock", "SHIFT LOCK"));
  letters(rows[3], "ZXCVBNM");
  rows[3].keys.push_back(letter("S Acute", "\xC5\x9A"));
  rows[3].keys.push_back(letter("N Acute", "\xC5\x83"));
  rows[3].keys.push_back(letter("C Acute", "\xC4\x86"));
  rows[3].keys.push_back(shifted("Comma", ",", "<"));
  rows[3].keys.push_back(shifted("Period", ".", ">"));
  rows[3].keys.push_back(shifted("Minus", "-", "="));
  rows[3].keys.push_back(gap(2.1f));
  rows[3].keys.push_back(word("Left Cursor", "\xE2\x86\x90"));
  rows[3].keys.push_back(word("Right Cursor", "\xE2\x86\x92"));

  rows[4].keys.push_back(word("Erase", "ERA"));
  rows[4].keys.push_back(gap(kAfterDiskKeys + 1.6f));
  rows[4].keys.push_back(word("Caps Shift", "SHIFT", 1.4f, true));
  rows[4].keys.push_back(word("Symbol Shift", "ALT", 1.0f, true));
  rows[4].keys.push_back(key("Space", {text(Place::Main, "")}, 8.0f));
  rows[4].keys.push_back(word("Symbol Shift", "ALT", 1.0f, true));
  rows[4].keys.push_back(word("Caps Shift", "SHIFT", 1.4f, true));
  rows[4].keys.push_back(gap(2.5f));
  rows[4].keys.push_back(word("Down Cursor", "\xE2\x86\x93", 1.6f));
  auto reset = reset_key("RST"); // (a button on the back)
  reset.accent = true;
  rows[0].keys.push_back(gap(1.0f));
  rows[0].keys.push_back(std::move(reset));
  return rows;
}

// The PC's 84-key keyboard, which an ATM Turbo 2's socket took.
std::vector<KeyboardRow> atm_pc() {
  const auto word = [](const char* control, const char* label, float width, bool sticky = false) {
    auto cap = key(control, {text(Place::Main, label)}, width, sticky);
    cap.modifier = true;
    return cap;
  };
  const auto shifted = [](const char* control, const char* plain, const char* shift) {
    return key(control, {text(Place::Main, plain), text(Place::Top, shift)});
  };
  const auto letters = [](KeyboardRow& row, std::string_view names) {
    for (const char c : names) {
      const std::string name(1, c);
      row.keys.push_back(key(name, {text(Place::Main, name)}));
    }
  };
  std::vector<KeyboardRow> rows(6);
  rows[0].keys.push_back(word("Escape", "Esc", 1.0f));
  rows[0].keys.push_back(gap(1.0f));
  for (int i = 1; i <= 10; ++i) {
    const std::string name = "F" + std::to_string(i);
    rows[0].keys.push_back(word(name.c_str(), name.c_str(), 1.0f));
    if (i == 4 || i == 8) {
      rows[0].keys.push_back(gap(0.5f));
    }
  }
  constexpr std::string_view kDigits = "1234567890";
  constexpr std::string_view kOverDigits = "!@#$%^&*()";
  rows[1].indent = 1.0f;
  for (std::size_t i = 0; i < kDigits.size(); ++i) {
    const std::string digit(1, kDigits[i]);
    const std::string over(1, kOverDigits[i]);
    rows[1].keys.push_back(shifted(digit.c_str(), digit.c_str(), over.c_str()));
  }
  rows[1].keys.push_back(shifted("Minus", "-", "_"));
  rows[1].keys.push_back(shifted("Equals", "=", "+"));
  rows[1].keys.push_back(word("Delete", "\xE2\x86\x90", 2.0f));
  rows[2].keys.push_back(word("Tab", "Tab", 1.5f));
  letters(rows[2], "QWERTYUIOP");
  rows[2].keys.push_back(shifted("Left Bracket", "[", "{"));
  rows[2].keys.push_back(shifted("Right Bracket", "]", "}"));
  rows[2].keys.push_back(shifted("Backslash", "\\", "|"));
  rows[2].keys.push_back(gap(0.75f));
  rows[2].keys.push_back(word("Page Up", "PgUp", 1.0f));
  rows[3].keys.push_back(word("Caps Lock", "Caps Lock", 1.75f));
  letters(rows[3], "ASDFGHJKL");
  rows[3].keys.push_back(shifted("Semi-Colon", ";", ":"));
  rows[3].keys.push_back(shifted("Quote", "'", "\""));
  rows[3].keys.push_back(word("Return", "Enter", 2.25f));
  rows[3].keys.push_back(gap(0.25f));
  rows[3].keys.push_back(word("Page Down", "PgDn", 1.0f));
  rows[4].keys.push_back(word("Caps Shift", "Shift", 2.25f, true));
  letters(rows[4], "ZXCVBNM");
  rows[4].keys.push_back(shifted("Comma", ",", "<"));
  rows[4].keys.push_back(shifted("Period", ".", ">"));
  rows[4].keys.push_back(shifted("Slash", "/", "?"));
  rows[4].keys.push_back(word("Caps Shift", "Shift", 1.75f, true));
  rows[4].keys.push_back(gap(0.25f));
  rows[4].keys.push_back(word("Up Cursor", "\xE2\x86\x91", 1.0f));
  rows[5].keys.push_back(word("Control", "Ctrl", 1.5f, true));
  rows[5].keys.push_back(word("Alt", "Alt", 1.5f, true));
  rows[5].keys.push_back(key("Space", {text(Place::Main, "")}, 6.75f));
  rows[5].keys.push_back(word("Symbol Shift", "Ctrl", 2.5f, true));
  rows[5].keys.push_back(gap(0.75f));
  rows[5].keys.push_back(word("Left Cursor", "\xE2\x86\x90", 1.0f));
  rows[5].keys.push_back(word("Down Cursor", "\xE2\x86\x93", 1.0f));
  rows[5].keys.push_back(word("Right Cursor", "\xE2\x86\x92", 1.0f));
  return rows;
}

// The Profi's: the same with the block of six keys, and the Spectrum's shifts where its controller has them.
std::vector<KeyboardRow> profi_pc() {
  auto rows = atm_pc();
  const auto word = [](const char* control, const char* label) {
    auto cap = key(control, {text(Place::Main, label)}, 1.0f);
    cap.modifier = true;
    return cap;
  };
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      if (cap.control == "Key Caps Shift") {
        cap.control = "Key Symbol Shift";
      } else if (cap.control == "Key Control" || cap.control == "Key Symbol Shift") {
        cap.control = "Key Caps Shift";
      }
    }
  }
  rows[1].indent = 0.0f;
  rows[1].keys.insert(rows[1].keys.begin(), key("Grave", {text(Place::Main, "`"), text(Place::Top, "~")}));
  rows[1].keys.push_back(gap(0.25f));
  rows[1].keys.push_back(word("Insert", "Ins"));
  rows[1].keys.push_back(word("Home", "Home"));
  rows[1].keys.push_back(word("Page Up", "PgUp"));
  rows[2].keys.pop_back(); // (the ATM's Page Up)
  rows[2].keys.push_back(word("Forward Delete", "Del"));
  rows[2].keys.push_back(word("End", "End"));
  rows[2].keys.push_back(word("Page Down", "PgDn"));
  rows[3].keys.resize(rows[3].keys.size() - 2);
  rows[4].keys.insert(rows[4].keys.end() - 1, gap(2.0f));
  rows[5].keys.insert(rows[5].keys.end() - 3, gap(2.25f));
  return rows;
}

// The Inves: the Spectrum+'s keys, its own words in Spanish.
std::vector<KeyboardRow> inves() {
  auto rows = keys58(KeyboardModel::Plus);
  struct Word {
    std::string_view control;
    const char* printed;
  };
  constexpr Word kWords[] = {
      {"Key True Video", "VIDEO"},       {"Key Inv Video", "VIDEO INV."},      {"Key Break", "PARAR"},
      {"Key Delete", "BORRAR"},          {"Key Graph", "GRAF."},               {"Key Edit", "EDITAR"},
      {"Key Extend Mode", "MODO EXTENDIDO"}, {"Key Caps Shift", "\xE2\x87\xA7"}, {"Key Caps Lock", "\xE2\x87\xAA"},
      {"Key Symbol Shift", "CAMBIO"},    {"Key Return", "\xE2\x86\xB5"},
  };
  // the colours over 1 to 0 (8 and 9 have none), and the characters its ROM has on 2, 4 and 5
  constexpr Word kColours[] = {
      {"Key 1", "AZUL"},    {"Key 2", "ROJO"},     {"Key 3", "MORADO"}, {"Key 4", "VERDE"},
      {"Key 5", "CELESTE"}, {"Key 6", "AMRLLO"}, {"Key 7", "BLNCO"},  {"Key 0", "NEGRO"},
  };
  constexpr Word kSymbols[] = {{"Key 2", "\xC2\xA1"}, {"Key 3", "$"}, {"Key 4", "\xC3\x91"}, {"Key 5", "\xC3\xB1"}};
  const auto print = [](KeyCap& cap, Place place, const char* printed) {
    for (auto& legend : cap.legends) {
      if (legend.place == place) {
        legend.text = printed;
        return;
      }
    }
  };
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      for (const auto& w : kWords) {
        if (cap.control == w.control) {
          print(cap, Place::Main, w.printed);
          cap.label = w.printed;
        }
      }
      for (const auto& w : kColours) {
        if (cap.control == w.control) {
          print(cap, Place::Top, w.printed);
        }
      }
      for (const auto& w : kSymbols) {
        if (cap.control == w.control) {
          print(cap, Place::TopRight, w.printed);
        }
      }
    }
  }
  return rows;
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows(KeyboardModel keyboard) {
  switch (keyboard) {
  case KeyboardModel::Rubber48: return rubber48();
  case KeyboardModel::Timex2068: return timex(true);
  case KeyboardModel::Timex2048: return timex(false);
  case KeyboardModel::TK90X: return tk90x();
  case KeyboardModel::TK95: return tk95();
  case KeyboardModel::Inves: return inves();
  case KeyboardModel::DidaktikGama: return didaktik_gama();
  case KeyboardModel::DidaktikM: return didaktik_m();
  case KeyboardModel::Hobbit: return hobbit();
  case KeyboardModel::AtmPc: return atm_pc();
  case KeyboardModel::ProfiPc: return profi_pc();
  case KeyboardModel::Elwro: return elwro800();
  case KeyboardModel::PevmByte:
    return byte_keys();
  default: return keys58(keyboard);
  }
}

std::string_view keyboard_shape(KeyboardModel keyboard) {
  switch (keyboard) {
  case KeyboardModel::Rubber48: return "zx-48k";
  case KeyboardModel::Plus: return "zx-plus";
  case KeyboardModel::Plus2: return "zx-plus2";
  case KeyboardModel::Plus3: return "zx-plus3";
  case KeyboardModel::Timex2068: return "timex-2068";
  case KeyboardModel::Timex2048: return "timex-2048";
  case KeyboardModel::TK90X: return "zx-48k"; // (blue-grey keys on black, as the 48K's)
  case KeyboardModel::TK95: return "tk95";
  case KeyboardModel::Inves: return "zx-plus";
  case KeyboardModel::DidaktikGama: return "didaktik-gama";
  case KeyboardModel::DidaktikM: return "didaktik-m";
  case KeyboardModel::Hobbit: return "hobbit";
  case KeyboardModel::AtmPc:
  case KeyboardModel::ProfiPc: return "atm";
  case KeyboardModel::Elwro: return "elwro";
  case KeyboardModel::PevmByte:
    return "byte";
  }
  return {};
}

} // namespace vitrine::cores::zx
