// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <string_view>

namespace vitrine::cores::pet {

using Row = std::array<std::string_view, 8>;
// PA0–PA3 select the row. The columns below are in PB0–PB7 order.
inline constexpr std::array<Row, 10> kGraphicsMatrix{{
    {"!", "#", "%", "&", "(", "Left Arrow", "Home Clr", "Cursor Right Left"},
    {"\"", "$", "'", "\\", ")", "", "Cursor Down Up", "Inst Del"},
    {"Q", "E", "T", "U", "O", "Up Arrow", "7", "9"},
    {"W", "R", "Y", "I", "P", "", "8", "/"},
    {"A", "D", "G", "J", "L", "", "4", "6"},
    {"S", "F", "H", "K", ":", "", "5", "*"},
    {"Z", "C", "B", "M", ";", "Return", "1", "3"},
    {"X", "V", "N", ",", "?", "", "2", "+"},
    {"Left Shift", "@", "]", "", ">", "Right Shift", "0", "-"},
    {"Rvs Off", "[", "Space", "<", "Run Stop", "", ".", "="},
}};

inline constexpr std::array<Row, 10> kBusinessMatrix{{
    {"2", "5", "8", "-", "KP 8", "Cursor Right Left", "", ""},
    {"1", "4", "7", "KP 0", "KP 7", "Up Arrow", "", "KP 9"},
    {"Esc", "S", "F", "H", "]", "K", ";", "KP 5"},
    {"A", "D", "G", "J", "Return", "L", "@", "KP 6"},
    {"Tab", "W", "R", "Y", "\\", "I", "P", "Inst Del"},
    {"Q", "E", "T", "U", "Cursor Down Up", "O", "[", "KP 4"},
    {"Left Shift", "C", "B", ".", "KP .", "", "Right Shift", "KP 3"},
    {"Z", "V", "N", ",", "0", "", "Repeat", "KP 2"},
    {"Rvs Off", "X", "Space", "M", "Home Clr", "", "/", "KP 1"},
    {"Left Arrow", "3", "6", "9", "Run Stop", ":", "", ""},
}};

inline constexpr std::array kGraphicsRows{
    R"(!|"|#|$|%|'|&|\|(|)|Left Arrow|Home Clr|Cursor Right Left||7|8|9|/)",
    "Q|W|E|R|T|Y|U|I|O|P|Up Arrow|Cursor Down Up|Inst Del||4|5|6|*",
    "A|S|D|F|G|H|J|K|L|:|;|Return||1|2|3|+",
    "Left Shift|Z|X|C|V|B|N|M|,|<|>|?|Right Shift||0|.|=|-",
    "Rvs Off|@|[|]|Space|Shift Lock|Run Stop",
};

inline constexpr std::array kBusinessRows{
    "Esc|1|2|3|4|5|6|7|8|9|0|-|Left Arrow|Up Arrow|Home Clr|Inst Del||KP 7|KP 8|KP 9",
    R"(Tab|Q|W|E|R|T|Y|U|I|O|P|[|\|]|Cursor Down Up|Cursor Right Left||KP 4|KP 5|KP 6)",
    "Rvs Off|A|S|D|F|G|H|J|K|L|;|:|@|Return||KP 1|KP 2|KP 3",
    "Left Shift|Z|X|C|V|B|N|M|,|.|/|Right Shift|Repeat||KP 0|KP .",
    "Shift Lock|Space|Run Stop",
};

} // namespace vitrine::cores::pet
