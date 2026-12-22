// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/lambda8300.h"

#include <string>
#include <utility>

namespace vitrine::cores::zx81 {
namespace {

struct Cap {
  const char* control;
  const char* main;
  const char* above;     // printed on the green panel behind the key: what SHIFT gives
  const char* top_right; // on the key: SHIFT's symbol
  float width = 1.0f;
};

// From a photograph of the machine (Wikimedia Commons, "Front of Lambda 8300 background removed.png"), checked
// against the ROM's two key tables at &03E7 and &040E.
constexpr Cap kNumbers[] = {
    {"Key 1", "1", "", ""},     {"Key 2", "2", "", ""},  {"Key 3", "3", "", ""},   {"Key 4", "4", "", "$"},
    {"Key 5", "5", "", "\""},   {"Key 6", "6", "", ";"}, {"Key 7", "7", "", ","},  {"Key 8", "8", "", "("},
    {"Key 9", "9", "", ")"},    {"Key 0", "0", "", "="}, {"Reset", "RESET", "", ""},
};
constexpr Cap kTop[] = {
    {"Key Q", "Q", "SIN", ""}, {"Key W", "W", "COS", ""}, {"Key E", "E", "TAN", ""}, {"Key R", "R", "LOG", ""},
    {"Key T", "T", "SGN", ""}, {"Key Y", "Y", "SQR", ""}, {"Key U", "U", "RND", ""}, {"Key I", "I", "\xCF\x80", ""},
    {"Key O", "O", "", "<"},   {"Key P", "P", "", ">"},
};
constexpr Cap kMiddle[] = {
    {"Key A", "A", "ASN", ""}, {"Key S", "S", "ACS", ""}, {"Key D", "D", "ATN", ""}, {"Key F", "F", "EXP", ""},
    {"Key G", "G", "ABS", ""}, {"Key H", "H", "", "/"},   {"Key J", "J", "", "*"},   {"Key K", "K", "", "-"},
    {"Key L", "L", "", "+"},   {"Key NewLine", "ENTER", "GRAPHICS", ""},
};
constexpr Cap kBottom[] = {
    {"Key Shift", "SHIFT", "", "", 1.5f},
    {"Key Z", "Z", "PRINT", ""},
    {"Key X", "X", "LINE NO.", ""},
    {"Key C", "C", "UP", ""},
    {"Key V", "V", "DOWN", ""},
    {"Key B", "B", "LEFT", ""},
    {"Key N", "N", "RIGHT", ""},
    {"Key M", "M", "EDIT", ""},
    {"Key Period", ".", "DELETE", ""},
    {"Key Space", "SPACE", "BREAK", ""},
    {"Key Shift", "SHIFT", "", "", 1.5f},
};

template <std::size_t N> emu::KeyboardRow row(const Cap (&caps)[N]) {
  using Place = emu::KeyLegend::Place;
  emu::KeyboardRow result;
  for (const auto& cap : caps) {
    emu::KeyCap key;
    key.control = cap.control;
    key.label = cap.main;
    key.width = cap.width;
    key.sticky = key.control == "Key Shift";
    key.legends.push_back({Place::Main, cap.main});
    if (*cap.above != '\0') {
      key.legends.push_back({Place::Top, cap.above});
    }
    if (*cap.top_right != '\0') {
      key.legends.push_back({Place::TopRight, cap.top_right});
    }
    result.keys.push_back(std::move(key));
  }
  return result;
}

} // namespace

std::vector<emu::KeyboardRow> lambda_keyboard_rows() {
  return {row(kNumbers), row(kTop), row(kMiddle), row(kBottom)};
}

} // namespace vitrine::cores::zx81
