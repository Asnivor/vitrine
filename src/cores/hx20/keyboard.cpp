// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/epson/hx20.cpp (the matrix and each country's legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/hx20/keyboard.h"

#include <stdexcept>
#include <string_view>
#include <vector>

namespace vitrine::cores::hx20 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kRed = static_cast<std::uint8_t>(MatrixKey::kModifier | MatrixKey::kAccent);

constexpr int kLines = 8;
constexpr unsigned kSwitchColumn = 9; // of the DIP switches, on the first four lines
constexpr int kSwitches = 4;
constexpr int kPrinterLine = 7; // the printer's switch, on the same column
constexpr std::uint8_t kCountrySwitches = 0x07; // on for a 0 in the country's number: all three for the USA
constexpr std::uint8_t kDiskSwitch = 0x08;

constexpr Country kCountries[] = {
    {"usa", "USA", false, 0},
    {"france", "France", false, 1},
    {"germany", "Germany", false, 2},
    {"england", "England", false, 3},
    {"denmark", "Denmark", false, 4},
    {"sweden", "Sweden", false, 5},
    {"italy", "Italy", false, 6},
    {"spain", "Spain", false, 7},
    {"norway", "Norway", true, 0},
    {"france", "France", true, 1},
    {"germany", "Germany", true, 2},
    {"sweden", "Sweden", true, 3},
    {"denmark", "Denmark", true, 4},
    {"france_ascii", "France, ASCII", true, 5},
    {"germany_ascii", "Germany, ASCII", true, 6},
    {"sweden_ascii", "Sweden, ASCII", true, 7},
};

// The physical rows with the American legends. The controls are named after these whatever the country. MAME has the two
// arrow keys the other way round: the ROM (&F859) gives cursor right (&1C) for line 5's contact 6.
std::vector<MatrixRow> american_rows() {
  return {
      {{{"Key Printer Switch", "PRINTER", "", "", -1, 0, "Page Up", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.75f},
        {"Key Paper Feed", "PAPER FEED", "", "", 5, 8, "F8", 1.0f, kModifier}},
       0.25f},
      {{{"Key Pause", "PAUSE", "", "", 7, 3, "F6", 1.0f, kModifier},
        {"Key Menu", "MENU", "", "", 7, 5, "F7", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 7, 2, "Escape", 1.0f, kRed},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key PF1", "PF1", "", "", 0, 8, "F1", 1.0f, kModifier},
        {"Key PF2", "PF2", "", "", 1, 8, "F2", 1.0f, kModifier},
        {"Key PF3", "PF3", "", "", 2, 8, "F3", 1.0f, kModifier},
        {"Key PF4", "PF4", "", "", 3, 8, "F4", 1.0f, kModifier},
        {"Key PF5", "PF5", "", "", 4, 8, "F5", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.75f},
        {"Key Num", "NUM", "", "", 6, 5, "Right Ctrl", 1.0f, kModifier},
        {"Key Home Clr", "CLR", "HOME", "", 7, 0, "Home", 1.0f, kModifier},
        {"Key Scrn", "SCRN", "", "", 7, 1, "Page Down", 1.0f, kModifier},
        {"Key Ins Del", "DEL", "INS", "", 7, 4, "Backspace, Delete", 1.0f, kModifier}},
       0.25f},
      {{{"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 0, 2, "2"},
        {"Key 3", "3", "#", "", 0, 3, "3"},
        {"Key 4", "4", "$", "", 0, 4, "4"},
        {"Key 5", "5", "%", "", 0, 5, "5"},
        {"Key 6", "6", "&", "", 0, 6, "6"},
        {"Key 7", "7", "'", "", 0, 7, "7"},
        {"Key 8", "8", "(", "", 1, 0, "8"},
        {"Key 9", "9", ")", "", 1, 1, "9"},
        {"Key 0", "0", "_", "", 0, 0, "0"},
        {"Key -", "-", "=", "", 1, 5, "-"},
        {"Key [", "[", "{", "", 5, 3, "="},
        {"Key ]", "]", "}", "", 5, 4, "]"},
        {"Key \\", "\\", "|", "", 5, 5, "\\"}},
       0.5f},
      {{{"Key Tab", "TAB", "", "", 6, 2, "Tab", 1.0f, kModifier},
        {"Key Q", "Q", "", "", 4, 1, "Q"},
        {"Key W", "W", "", "", 4, 7, "W"},
        {"Key E", "E", "", "", 2, 5, "E"},
        {"Key R", "R", "", "", 4, 2, "R"},
        {"Key T", "T", "", "", 4, 4, "T"},
        {"Key Y", "Y", "", "", 5, 1, "Y"},
        {"Key U", "U", "", "4", 4, 5, "U"},
        {"Key I", "I", "", "5", 3, 1, "I"},
        {"Key O", "O", "", "6", 3, 7, "O"},
        {"Key P", "P", "", "", 4, 0, "P"},
        {"Key @", "@", "^", "", 2, 0, "["},
        {"Key Left Up", "←", "↑", "", 5, 7, "Left", 1.25f, kModifier},
        {"Key Right Down", "→", "↓", "", 5, 6, "Right", 1.25f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", 6, 9, "Left Ctrl", 1.25f, kShift},
        {"Key A", "A", "", "", 2, 1, "A"},
        {"Key S", "S", "", "", 4, 3, "S"},
        {"Key D", "D", "", "", 2, 4, "D"},
        {"Key F", "F", "", "", 2, 6, "F"},
        {"Key G", "G", "", "", 2, 7, "G"},
        {"Key H", "H", "", "", 3, 0, "H"},
        {"Key J", "J", "", "1", 3, 2, "J"},
        {"Key K", "K", "", "2", 3, 3, "K"},
        {"Key L", "L", "", "3", 3, 4, "L"},
        {"Key ;", ";", "+", "", 1, 3, ";"},
        {"Key :", ":", "*", "", 1, 2, "'"},
        {"Key Return", "RETURN", "", "", 6, 0, "Return", 1.75f, kRed}}},
      {{{"Key Shift", "SHIFT", "", "", 5, 9, "Left Shift, Right Shift", 1.75f, kShift},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key X", "X", "", "", 5, 0, "X"},
        {"Key C", "C", "", "", 2, 3, "C"},
        {"Key V", "V", "", "", 4, 6, "V"},
        {"Key B", "B", "", "", 2, 2, "B"},
        {"Key N", "N", "", "", 3, 6, "N"},
        {"Key M", "M", "", "0", 3, 5, "M"},
        {"Key ,", ",", "<", "", 1, 4, ","},
        {"Key .", ".", ">", "", 1, 6, "."},
        {"Key /", "/", "?", "", 1, 7, "/"},
        {"Key Shift", "SHIFT", "", "", 5, 9, "Left Shift, Right Shift", 1.5f, kShift},
        {"Key Grph", "GRPH", "", "", 6, 6, "Left Alt", 1.25f, kShift}}},
      {{{"Key Caps", "CAPS", "", "", 6, 7, "CapsLock", 1.0f, kModifier},
        {"Key Space", "", "", "", 6, 1, "Space", 7.5f}},
       2.5f},
  };
}

// What a country's key shows instead.
struct Legend {
  const char* control;
  const char* label;
  const char* shifted;
};

constexpr Legend kFrance[] = {
    {"Key @", "à", "^"}, {"Key [", "°", "é"}, {"Key ]", "§", "è"}, {"Key \\", "ç", "ù"}};
constexpr Legend kGermany[] = {
    {"Key @", "§", "^"}, {"Key [", "Ä", "ä"}, {"Key ]", "Ü", "ü"}, {"Key \\", "Ö", "ö"}};
constexpr Legend kEngland[] = {{"Key 3", "3", "£"}};
constexpr Legend kDenmark[] = {{"Key [", "Æ", "æ"}, {"Key ]", "Å", "å"}, {"Key \\", "Ø", "ø"}};
constexpr Legend kSweden[] = {
    {"Key 4", "4", "¤"}, {"Key @", "É", "Ü"}, {"Key [", "Ä", "ä"}, {"Key ]", "Å", "å"}, {"Key \\", "Ö", "ö"}};
constexpr Legend kItaly[] = {{"Key [", "°", "à"}, {"Key ]", "é", "è"}, {"Key \\", "\\", "ò"}};
constexpr Legend kSpain[] = {{"Key 3", "3", "Pt"}, {"Key [", "¡", "¨"}, {"Key ]", "¿", "}"}, {"Key \\", "Ñ", "ñ"}};

// The European keyboards: first what they all have (it is Norway's), then the differences.
constexpr Legend kEurope[] = {
    {"Key Num", "<", ">"}, {"Key Caps", "CAPS", "NUM"}, {"Key 4", "4", "¤"}, {"Key 7", "7", "/"}, {"Key 0", "0", "="},
    {"Key -", "+", "?"},   {"Key [", "É", ""},          {"Key ]", "Ü", ""},  {"Key \\", "'", "*"}, {"Key @", "Å", ""},
    {"Key ;", "Ø", ""},    {"Key :", "Æ", ""},          {"Key ,", ",", ";"}, {"Key .", ".", ":"}, {"Key /", "-", "_"},
};
constexpr Legend kEuropeGermany[] = {
    {"Key 3", "3", "§"},   {"Key 4", "4", "$"}, {"Key -", "ß", "?"}, {"Key [", "+", "*"}, {"Key ]", "#", "'"},
    {"Key \\", "^", "`"}, {"Key @", "Ü", ""},  {"Key ;", "Ö", ""},  {"Key :", "Ä", ""},  {"Key Y", "Z", ""},
    {"Key Z", "Y", ""},
};
constexpr Legend kEuropeGermanyAscii[] = {
    {"Key 3", "3", "@"},   {"Key 4", "4", "$"}, {"Key -", "~", "?"},  {"Key [", "+", "*"}, {"Key ]", "#", "'"},
    {"Key \\", "^", "`"}, {"Key @", "}", "]"}, {"Key ;", "|", "\\"}, {"Key :", "{", "["}, {"Key Y", "Z", ""},
    {"Key Z", "Y", ""},
};
constexpr Legend kEuropeSweden[] = {{"Key ;", "Ö", ""}, {"Key :", "Ä", ""}};
constexpr Legend kEuropeSwedenAscii[] = {
    {"Key 4", "4", "$"},  {"Key @", "}", "]"}, {"Key ;", "|", "\\"},
    {"Key :", "{", "["}, {"Key [", "`", "@"}, {"Key ]", "~", "^"},
};
constexpr Legend kEuropeDenmark[] = {{"Key 4", "4", "$"}, {"Key ;", "Æ", ""}, {"Key :", "Ø", ""}};
constexpr Legend kEuropeFrance[] = {
    {"Key 1", "&", "1"}, {"Key 2", "é", "2"},  {"Key 3", "\"", "3"}, {"Key 4", "'", "4"},  {"Key 5", "(", "5"},
    {"Key 6", "§", "6"}, {"Key 7", "è", "7"},  {"Key 8", "!", "8"},  {"Key 9", "ç", "9"},  {"Key 0", "à", "0"},
    {"Key -", ")", "°"}, {"Key [", "-", "_"},  {"Key ]", "#", "$"},  {"Key \\", "`", "*"}, {"Key @", "^", "¨"},
    {"Key Q", "A", ""},  {"Key A", "Q", ""},   {"Key W", "Z", ""},   {"Key Z", "W", ""},   {"Key ;", "M", ""},
    {"Key :", "ù", "%"}, {"Key M", ",", "?"}, {"Key ,", ";", "."},  {"Key .", ":", "/"},  {"Key /", "=", "+"},
};
// Over the French ones.
constexpr Legend kEuropeFranceAscii[] = {
    {"Key 2", "{", "2"}, {"Key 6", "]", "6"}, {"Key 7", "}", "7"}, {"Key 9", "\\", "9"},
    {"Key 0", "@", "0"}, {"Key -", ")", "["}, {"Key :", "|", "%"}, {"Key @", "^", "~"},
};

std::vector<std::span<const Legend>> legends(const Country& country) {
  if (!country.european) {
    switch (country.switches) {
    case 1: return {kFrance};
    case 2: return {kGermany};
    case 3: return {kEngland};
    case 4: return {kDenmark};
    case 5: return {kSweden};
    case 6: return {kItaly};
    case 7: return {kSpain};
    default: return {};
    }
  }
  switch (country.switches) {
  case 1: return {kEurope, kEuropeFrance};
  case 2: return {kEurope, kEuropeGermany};
  case 3: return {kEurope, kEuropeSweden};
  case 4: return {kEurope, kEuropeDenmark};
  case 5: return {kEurope, kEuropeFrance, kEuropeFranceAscii};
  case 6: return {kEurope, kEuropeGermanyAscii};
  case 7: return {kEurope, kEuropeSwedenAscii};
  default: return {kEurope};
  }
}

std::vector<MatrixRow> country_rows(const Country& country) {
  auto rows = american_rows();
  for (const auto& changes : legends(country)) {
    for (const Legend& legend : changes) {
      for (MatrixRow& row : rows) {
        for (MatrixKey& key : row.keys) {
          if (std::string_view(key.control) == legend.control) {
            key.label = legend.label;
            key.shifted = legend.shifted;
          }
        }
      }
    }
  }
  return rows;
}

} // namespace

std::span<const Country> countries() { return kCountries; }

const Country& find_country(std::string_view id, bool european) {
  for (const Country& country : kCountries) {
    if (country.european == european && id == country.id) {
      return country;
    }
  }
  throw std::runtime_error("HX-20: this machine's ROM has no such country: " + std::string(id));
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, const Country& country, bool disk_drive)
    : keys_(controller, country_rows(country)), printer_key_(keys_.key_index("Key Printer Switch")),
      switches_(static_cast<std::uint8_t>((~country.switches & kCountrySwitches) | (disk_drive ? kDiskSwitch : 0))) {}

void Keyboard::power_on() {
  printer_held_ = false;
  printer_on_ = true;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const bool held = keys_.pressed(printer_key_);
  if (held && !printer_held_) {
    printer_on_ = !printer_on_;
  }
  printer_held_ = held;
}

std::uint16_t Keyboard::read(std::uint8_t strobes) const {
  constexpr std::uint32_t kColumns = 0x3FF;
  std::uint32_t closed = 0;
  for (int line = 0; line < kLines; ++line) {
    if (((strobes >> line) & 1) != 0) {
      continue;
    }
    closed |= keys_.line(static_cast<std::size_t>(line));
    const bool switched = line < kSwitches && ((switches_ >> line) & 1) != 0;
    if (switched || (line == kPrinterLine && printer_on_)) {
      closed |= 1u << kSwitchColumn;
    }
  }
  return static_cast<std::uint16_t>(~closed & kColumns);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(american_rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("printer_held", printer_held_);
    archive.sync("printer_on", printer_on_);
  });
}

} // namespace vitrine::cores::hx20
