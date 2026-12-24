// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places of the keys and their symbols are those of the JR-200U's manual, page 10; the codes were checked by typing
// on the ROM, and the graphic symbols' against the character set. The JR-200's kana lie as on the Japanese standard's
// keyboard.

#include "cores/jr200/keyboard.h"

#include <array>
#include <string_view>

namespace vitrine::cores::jr200 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShiftLook = MatrixKey::kShift;
constexpr std::string_view kKanaKey = "Key Kana";

std::vector<MatrixRow> japanese_rows() {
  return {
      {{{"Key 1", "1", "!", "♠", 0, 0, "1"},
        {"Key 2", "2", "\"", "♥", 0, 1, "2"},
        {"Key 3", "3", "#", "♦", 0, 2, "3"},
        {"Key 4", "4", "$", "♣", 0, 3, "4"},
        {"Key 5", "5", "%", "", 0, 4, "5"},
        {"Key 6", "6", "&", "←", 0, 5, "6"},
        {"Key 7", "7", "'", "↓", 0, 6, "7"},
        {"Key 8", "8", "(", "↑", 0, 7, "8"},
        {"Key 9", "9", ")", "→", 1, 0, "9"},
        {"Key 0", "0", "", "", 1, 1, "0"},
        {"Key -", "-", "=", "", 1, 2, "-"},
        {"Key ^", "^", "~", "", 1, 3, "="},
        {"Key Yen", "¥", "|", "", 1, 7, "\\"},
        {"Key Rub Out", "RUB OUT", "", "", 1, 4, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.3f},
        {"Key Break", "BREAK", "", "", -1, 0, "PageUp", 1.0f, kAccent}},
       0.3f},
      {{{"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 2, 5, "Y"},
        {"Key U", "U", "", "", 2, 6, "U"},
        {"Key I", "I", "", "", 2, 7, "I"},
        {"Key O", "O", "", "", 3, 0, "O"},
        {"Key P", "P", "", "○", 3, 1, "P"},
        {"Key @", "@", "`", "", 3, 2, "["},
        {"Key [", "[", "{", "", 3, 3, "]"},
        {"Key Return", "RETURN", "", "", 3, 4, "Return", 1.3f, kModifier},
        {"Key Ins", "INS", "", "", 1, 6, "Insert", 1.0f, kModifier},
        {"Key Del", "DEL", "", "", 1, 5, "Delete", 1.0f, kModifier}},
       0.8f},
      {{{"Key Ctrl", "CTRL", "", "", 7, 4, "Left Ctrl", 1.0f, kShiftLook},
        {"Key A", "A", "", "", 3, 5, "A"},
        {"Key S", "S", "", "", 3, 6, "S"},
        {"Key D", "D", "", "", 3, 7, "D"},
        {"Key F", "F", "", "", 4, 0, "F"},
        {"Key G", "G", "", "", 4, 1, "G"},
        {"Key H", "H", "", "", 4, 2, "H"},
        {"Key J", "J", "", "", 4, 3, "J"},
        {"Key K", "K", "", "", 4, 4, "K"},
        {"Key L", "L", "", "", 4, 5, "L"},
        {"Key ;", ";", "+", "", 4, 6, ";"},
        {"Key :", ":", "*", "", 4, 7, "'"},
        {"Key ]", "]", "}", "", 5, 0, "`"},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Up", "↑", "", "", 6, 4, "Up", 1.0f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 7, 5, "Left Shift, Right Shift", 1.5f, kShiftLook},
        {"Key Z", "Z", "", "", 5, 1, "Z"},
        {"Key X", "X", "", "", 5, 2, "X"},
        {"Key C", "C", "", "", 5, 3, "C"},
        {"Key V", "V", "", "", 5, 4, "V"},
        {"Key B", "B", "", "", 5, 5, "B"},
        {"Key N", "N", "", "", 5, 6, "N"},
        {"Key M", "M", "", "", 5, 7, "M"},
        {"Key ,", ",", "<", "", 6, 0, ","},
        {"Key .", ".", ">", "", 6, 1, "."},
        {"Key /", "/", "?", "", 6, 2, "/"},
        {"Key _", "_", "", "", 7, 0, "End"},
        {"Key Shift", "SHIFT", "", "", 7, 5, "", 1.5f, kShiftLook},
        {"Key Left", "←", "", "", 6, 5, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 6, 7, "Right", 1.0f, kModifier}},
       0.0f},
      {{{"Key Graph Off", "GRAPH OFF", "", "", 7, 1, "Left Alt", 1.0f, kModifier},
        {"Key Graph On", "GRAPH ON", "", "", 7, 2, "Right Alt", 1.0f, kModifier},
        {"Key Kana", "カナ", "", "", 7, 3, "Right Ctrl", 1.0f, kModifier},
        {"Key Space", "SPACE", "", "", 6, 3, "Space", 6.5f},
        {"", "", "", "", -1, 0, "", 2.6f},
        {"Key Down", "↓", "", "", 6, 6, "Down", 1.0f, kModifier}},
       1.5f},
  };
}

std::vector<MatrixRow> export_rows() {
  auto rows = japanese_rows();
  std::erase_if(rows.back().keys, [](const MatrixKey& key) { return key.control == kKanaKey; });
  return rows;
}

// Plain, with SHIFT, in the graphic mode without and with it, in the kana mode without and with it, and with CTRL.
constexpr std::array<std::array<KeyCodes, kKeysPerLine>, kKeyLines> kCodes = {{
    {{
        {0x31, 0x21, 0x81, 0x81, 0xC7, 0xC7, "\x0C"}, // 1 ヌ
        {0x32, 0x22, 0x82, 0x82, 0xCC, 0xCC, "\x0B"}, // 2 フ
        {0x33, 0x23, 0x83, 0x83, 0xB1, 0xA7, "SAVE "}, // 3 ア
        {0x34, 0x24, 0x84, 0x84, 0xB3, 0xA9, "LOAD "}, // 4 ウ
        {0x35, 0x25, 0x85, 0x85, 0xB4, 0xAA, "VERIFY "}, // 5 エ
        {0x36, 0x26, 0x86, 0x86, 0xB5, 0xAB, "OPEN "}, // 6 オ
        {0x37, 0x27, 0x87, 0x87, 0xD4, 0xAC, "CLOSE "}, // 7 ヤ
        {0x38, 0x28, 0x88, 0x88, 0xD5, 0xAD, "PLAY "}, // 8 ユ
    }},
    {{
        {0x39, 0x29, 0x89, 0x89, 0xD6, 0xAE, "TEMPO "}, // 9 ヨ
        {0x30, 0x30, 0x30, 0x30, 0xDC, 0xA6, "BEEP "}, // 0 ワ
        {0x2D, 0x3D, 0xED, 0xED, 0xCE, 0xCE, "COLOR "}, // - ホ
        {0x5E, 0x7E, 0x8C, 0x8C, 0xCD, 0xCD, "CLEAR "}, // ^ ヘ
        {0x08, 0x08, 0x08, 0x08, 0x08, 0x08, ""}, // RUB OUT
        {0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, ""}, // DEL
        {0x13, 0x13, 0x13, 0x13, 0x13, 0x13, ""}, // INS
        {0x5C, 0x7C, 0x8E, 0x8E, 0xB0, 0xB0, "DELETE "}, // ¥ ー
    }},
    {{
        {0x71, 0x51, 0x98, 0x9E, 0xC0, 0xC0, "GOSUB "}, // Q タ
        {0x77, 0x57, 0x9B, 0xFF, 0xC3, 0xC3, "RETURN "}, // W テ
        {0x65, 0x45, 0x99, 0x9F, 0xB2, 0xA8, "END "}, // E イ
        {0x72, 0x52, 0xEC, 0x9C, 0xBD, 0xBD, "RUN "}, // R ス
        {0x74, 0x54, 0xEB, 0x8F, 0xB6, 0xB6, "THEN "}, // T カ
        {0x79, 0x59, 0x9A, 0x9A, 0xDD, 0xDD, "LOCATE "}, // Y ン
        {0x75, 0x55, 0xE9, 0xE9, 0xC5, 0xC5, "IF "}, // U ナ
        {0x69, 0x49, 0x90, 0xFE, 0xC6, 0xC6, "INPUT "}, // I ニ
    }},
    {{
        {0x6F, 0x4F, 0x8D, 0x9D, 0xD7, 0xD7, "PLOT "}, // O ラ
        {0x70, 0x50, 0xE0, 0xFC, 0xBE, 0xBE, "PRINT "}, // P セ
        {0x40, 0x60, 0xEA, 0xEA, 0xDE, 0xDE, "RNDM "}, // @ ゛
        {0x5B, 0x7B, 0x5B, 0x5B, 0xDF, 0xA2, "FIND "}, // [ ゜
        {0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, ""}, // RETURN
        {0x61, 0x41, 0x91, 0xF1, 0xC1, 0xC1, "AUTO "}, // A チ
        {0x73, 0x53, 0x92, 0xF7, 0xC4, 0xC4, "STOP "}, // S ト
        {0x64, 0x44, 0x93, 0xE5, 0xBC, 0xBC, "DIM "}, // D シ
    }},
    {{
        {0x66, 0x46, 0x94, 0xF2, 0xCA, 0xCA, "FOR "}, // F ハ
        {0x67, 0x47, 0x95, 0xF4, 0xB7, 0xB7, "GOTO "}, // G キ
        {0x68, 0x48, 0x96, 0xF9, 0xB8, 0xB8, "POKE "}, // H ク
        {0x6A, 0x4A, 0x97, 0xF5, 0xCF, 0xCF, "RND("}, // J マ
        {0x6B, 0x4B, 0xEF, 0xFB, 0xC9, 0xC9, "READ "}, // K ノ
        {0x6C, 0x4C, 0xF0, 0xFD, 0xD8, 0xD8, "LIST "}, // L リ
        {0x3B, 0x2B, 0x3B, 0x3B, 0xDA, 0xDA, "CHR$("}, // ; レ
        {0x3A, 0x2A, 0x3A, 0x3A, 0xB9, 0xB9, "REM "}, // : ケ
    }},
    {{
        {0x5D, 0x7D, 0x5D, 0x5D, 0xD1, 0xA3, "CONT "}, // ] ム
        {0x7A, 0x5A, 0xFA, 0xE1, 0xC2, 0xAF, "\x1A"}, // Z ツ
        {0x78, 0x58, 0xF8, 0xF3, 0xBB, 0xBB, "\x18"}, // X サ
        {0x63, 0x43, 0xE3, 0xE4, 0xBF, 0xBF, "\x03"}, // C ソ
        {0x76, 0x56, 0xF6, 0xE6, 0xCB, 0xCB, "\x16"}, // V ヒ
        {0x62, 0x42, 0xE2, 0xE7, 0xBA, 0xBA, "RESTORE "}, // B コ
        {0x6E, 0x4E, 0xEE, 0xE8, 0xD0, 0xD0, "NEXT "}, // N ミ
        {0x6D, 0x4D, 0x8A, 0x8B, 0xD3, 0xD3, "MON "}, // M モ
    }},
    {{
        {0x2C, 0x3C, 0x2C, 0x2C, 0xC8, 0xA4, "DATA "}, // , ネ
        {0x2E, 0x3E, 0x2E, 0x2E, 0xD9, 0xA1, "PEEK("}, // . ル
        {0x2F, 0x3F, 0x2F, 0x2F, 0xD2, 0xA5, "HEX$("}, // / メ
        {0x20, 0x20, 0x20, 0x20, 0x20, 0x20, ""}, // SPACE
        {0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, ""}, // UP
        {0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, ""}, // LEFT
        {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, ""}, // DOWN
        {0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, ""}, // RIGHT
    }},
    {{
        {0x5F, 0x5F, 0x5F, 0x5F, 0xDB, 0xDB, "PICK "}, // _ ロ
        {0x14, 0x14, 0x14, 0x14, 0x14, 0x14, ""}, // GRAPH OFF
        {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, ""}, // GRAPH ON
        {0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, ""}, // the kana key
    }},
}};

} // namespace

const std::vector<MatrixRow>& keyboard_rows(bool export_model) {
  static const std::vector<MatrixRow> kJapanese = japanese_rows();
  static const std::vector<MatrixRow> kExport = export_rows();
  return export_model ? kExport : kJapanese;
}

const KeyCodes& key_codes(std::size_t line, std::size_t bit) { return kCodes[line][bit]; }

} // namespace vitrine::cores::jr200
