// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The conversation is documented by the SMC-70/777 system I/O map (2021-09-23, Japanese, by its users), the matrix by
// MAME's SMC-777 keyboard (src/mame/sony/smc777_kbd.cpp, BSD-3-Clause, Angelo Salese), and the characters by both and
// the keycaps in photographs of an SMC-777C.

#include "cores/smc777/keyboard.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::smc777 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr const char* kShiftKey = "Key Shift";
constexpr const char* kCtrlKey = "Key Ctrl";
constexpr const char* kCapsKey = "Key Cap Lock";
constexpr const char* kKanaKey = "Key Kana Lock";

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows() {
  return {{{{"Key F1", "F1", "", "", 9, 3, "F1", 1.45f, kAccent},
            {"Key F2", "F2", "", "", 9, 4, "F2", 1.45f, kAccent},
            {"Key F3", "F3", "", "", 9, 5, "F3", 1.45f, kAccent},
            {"Key F4", "F4", "", "", 9, 6, "F4", 1.45f, kAccent},
            {"Key F5", "F5", "", "", 9, 7, "F5", 1.45f, kAccent}},
           5.8f},
          {{{"Key Esc", "ESC", "", "", 0, 7, "`", 1.0f, kModifier},
            {"Key 1", "1", "!", "ア", 7, 7, "1"},
            {"Key 2", "2", "@", "イ", 8, 7, "2"},
            {"Key 3", "3", "#", "ウ", 7, 6, "3"},
            {"Key 4", "4", "$", "エ", 8, 6, "4"},
            {"Key 5", "5", "%", "オ", 7, 5, "5"},
            {"Key 6", "6", "^", "ナ", 8, 5, "6"},
            {"Key 7", "7", "&", "ニ", 7, 4, "7"},
            {"Key 8", "8", "*", "ヌ", 8, 4, "8"},
            {"Key 9", "9", "(", "ネ", 7, 3, "9"},
            {"Key 0", "0", ")", "ノ", 8, 3, "0"},
            {"Key -", "-", "_", "ラ", 8, 2, "-"},
            {"Key =", "=", "+", "リ", 7, 1, "="},
            {"Key Rub Out", "RUB OUT", "", "ル", 6, 1, "PageDown", 1.0f, kModifier},
            {"Key BS", "BS", "", "", 5, 0, "Backspace", 1.25f, kModifier},
            gap(0.5f),
            {"Key Clr", "CLR", "", "", 9, 1, "End", 1.0f, kModifier}}},
          {{{kCtrlKey, "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.25f, kShift},
            {"Key Q", "Q", "", "カ", 5, 7, "Q"},
            {"Key W", "W", "", "キ", 6, 6, "W"},
            {"Key E", "E", "", "ク", 0, 6, "E"},
            {"Key R", "R", "", "ケ", 6, 5, "R"},
            {"Key T", "T", "", "コ", 5, 5, "T"},
            {"Key Y", "Y", "", "ハ", 6, 4, "Y"},
            {"Key U", "U", "", "ヒ", 5, 4, "U"},
            {"Key I", "I", "", "フ", 6, 3, "I"},
            {"Key O", "O", "", "ヘ", 5, 3, "O"},
            {"Key P", "P", "", "ホ", 6, 2, "P"},
            {"Key [", "[", "{", "レ", 5, 2, "["},
            {"Key ]", "]", "}", "ロ", 5, 1, "]"},
            {"Key LF", "LF", "", "", 1, 0, "PageUp", 1.0f, kModifier},
            {"Key Return", "RETURN", "", "", 0, 2, "Return", 1.0f, kModifier},
            gap(0.5f),
            {"Key Del", "DEL", "", "", 8, 0, "Delete", 1.0f, kModifier},
            gap(1.5f),
            {"Key Up", "∧", "", "", 3, 0, "Up", 1.0f, kAccent}}},
          {{{kCapsKey, "CAP LOCK", "", "", -1, 0, "CapsLock", 1.5f, kModifier},
            {"Key A", "A", "", "サ", 4, 7, "A"},
            {"Key S", "S", "", "シ", 3, 7, "S"},
            {"Key D", "D", "", "ス", 4, 6, "D"},
            {"Key F", "F", "", "セ", 3, 6, "F"},
            {"Key G", "G", "", "ソ", 4, 5, "G"},
            {"Key H", "H", "", "マ", 3, 5, "H"},
            {"Key J", "J", "", "ミ", 4, 4, "J"},
            {"Key K", "K", "", "ム", 3, 4, "K"},
            {"Key L", "L", "", "メ", 4, 3, "L"},
            {"Key ;", ";", ":", "モ", 3, 3, ";"},
            {"Key '", "'", "\"", "゛", 4, 2, "'"},
            {"Key `", "`", "~", "゜", 4, 1, "\\"},
            {"Key Return", "", "", "", 0, 2, "", 1.75f, kModifier},
            gap(0.5f),
            {"Key Ins", "INS", "", "", 9, 0, "Insert", 1.0f, kModifier},
            gap(0.5f),
            {"Key Left", "<", "", "", 3, 1, "Left", 1.0f, kAccent},
            gap(1.0f),
            {"Key Right", ">", "", "", 4, 0, "Right", 1.0f, kAccent}}},
          {{{kShiftKey, "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.0f, kShift},
            {"Key Z", "Z", "", "タ", 2, 7, "Z"},
            {"Key X", "X", "", "チ", 1, 7, "X"},
            {"Key C", "C", "", "ツ", 2, 6, "C"},
            {"Key V", "V", "", "テ", 1, 6, "V"},
            {"Key B", "B", "", "ト", 2, 5, "B"},
            {"Key N", "N", "", "ヤ", 1, 5, "N"},
            {"Key M", "M", "", "ユ", 2, 4, "M"},
            {"Key ,", ",", "<", "ヨ", 1, 4, ","},
            {"Key .", ".", ">", "ワ", 0, 3, "."},
            {"Key /", "/", "?", "ヲ", 1, 3, "/"},
            {"Key Yen", "¥", "¦", "ン", 2, 2, "Keypad -"},
            {kShiftKey, "SHIFT", "", "", -1, 0, "", 2.25f, kShift},
            gap(0.5f),
            {"Key Home", "HOME", "", "", 7, 0, "Home", 1.0f, kModifier},
            gap(1.5f),
            {"Key Down", "∨", "", "", 2, 0, "Down", 1.0f, kAccent}}},
          {{{"Key Tab", "TAB", "", "", 6, 7, "Tab", 1.0f, kModifier},
            {"Key Space", "", "", "", 0, 5, "Space", 7.5f},
            {kKanaKey, "カナ LOCK", "", "", -1, 0, "Right Alt", 1.0f, kModifier},
            {"Key H Menu", "H", "", "", 2, 1, "F6", 1.0f, kModifier}},
           2.5f}};
}

// What a key gives, by its place in the matrix: the line times eight and the contact. None is 0xFF.
struct Codes {
  std::uint8_t alone, shift, ctrl, kana, kana_shift;
};
constexpr Codes same(std::uint8_t code) { return {code, code, code, code, code}; }
constexpr Codes letter(char upper, std::uint8_t kana, std::uint8_t small_kana = 0) {
  const auto code = static_cast<std::uint8_t>(upper);
  return {static_cast<std::uint8_t>(code | 0x20), code, static_cast<std::uint8_t>(code & 0x1F), kana,
          small_kana != 0 ? small_kana : kana};
}
constexpr Codes digit(char alone, char shifted, std::uint8_t kana, std::uint8_t small_kana = 0) {
  return {static_cast<std::uint8_t>(alone), static_cast<std::uint8_t>(shifted), 0, kana,
          small_kana != 0 ? small_kana : kana};
}
constexpr Codes kNone = same(0xFF);
constexpr std::array<Codes, 80> kCodes = {
    // line 0: -, -, RETURN, ., -, SPACE, E, ESC
    kNone,
    kNone,
    same(0x0D),
    {'.', '>', 0x1E, 0xDC, 0xA4},
    kNone,
    same(' '),
    letter('E', 0xB8),
    same(0x1B),
    // line 1: LF, -, -, /, comma, N, V, X
    same(0x0A),
    kNone,
    kNone,
    {'/', '?', 0x1F, 0xA6, 0xA1},
    digit(',', '<', 0xD6, 0xAE),
    letter('N', 0xD4, 0xAC),
    letter('V', 0xC3),
    letter('X', 0xC1),
    // line 2: down, H, yen, -, M, B, C, Z
    same(0x1C),
    kNone,
    {'\\', '|', 0x1C, 0xDD, 0xA5},
    kNone,
    letter('M', 0xD5, 0xAD),
    letter('B', 0xC4),
    letter('C', 0xC2, 0xAF),
    letter('Z', 0xC0),
    // line 3: up, left, -, ;, K, H, F, S
    same(0x17),
    same(0x16),
    kNone,
    digit(';', ':', 0xD3),
    letter('K', 0xD1),
    letter('H', 0xCF),
    letter('F', 0xBE),
    letter('S', 0xBC),
    // line 4: right, `, ', L, J, G, D, A
    same(0x19),
    digit('`', '~', 0xDF, 0xA3),
    digit('\'', '"', 0xDE, 0xA2),
    letter('L', 0xD2),
    letter('J', 0xD0),
    letter('G', 0xBF),
    letter('D', 0xBD),
    letter('A', 0xBB),
    // line 5: BS, ], [, O, U, T, -, Q
    same(0x08),
    {']', '}', 0x1D, 0xDB, 0xB0},
    {'[', '{', 0x1B, 0xDA, 0xDA},
    letter('O', 0xCD),
    letter('U', 0xCB),
    letter('T', 0xBA),
    kNone,
    letter('Q', 0xB6),
    // line 6: -, RUB OUT, P, I, Y, R, W, TAB
    kNone,
    {0x7F, 0x7F, 0x7F, 0xD9, 0xD9},
    letter('P', 0xCE),
    letter('I', 0xCC),
    letter('Y', 0xCA),
    letter('R', 0xB9),
    letter('W', 0xB7),
    same(0x09),
    // line 7: HOME, =, -, 9, 7, 5, 3, 1
    same(0x14),
    digit('=', '+', 0xD8),
    kNone,
    digit('9', '(', 0xC8),
    digit('7', '&', 0xC6),
    digit('5', '%', 0xB5, 0xAB),
    digit('3', '#', 0xB3, 0xA9),
    digit('1', '!', 0xB1, 0xA7),
    // line 8: DEL, -, -, 0, 8, 6, 4, 2 (the third is the minus sign)
    same(0x11),
    kNone,
    digit('-', '_', 0xD7),
    digit('0', ')', 0xC9),
    digit('8', '*', 0xC7),
    digit('6', '^', 0xC5),
    digit('4', '$', 0xB4, 0xAA),
    digit('2', '@', 0xB2, 0xA8),
    // line 9: INS, CLR, -, F1 to F5
    same(0x0F),
    same(0x0E),
    kNone,
    kNone,
    kNone,
    kNone,
    kNone,
    kNone};

constexpr int kMenuKey = 2 * 8 + 1; // H
constexpr int kFirstFunctionKey = 9 * 8 + 3;
constexpr std::uint8_t kMenuFunction = 5;

constexpr int kLineScan = 1; // milliseconds
constexpr int kReadyMicroseconds = 80;
constexpr int kCommandMicroseconds = 250; // as MAME has it; the ROM only waits for the end

// In scan mode: the control port, and the status.
constexpr std::uint8_t kClearInterrupt = 0x80;
constexpr std::uint8_t kEnterSetting = 0x10;
constexpr std::uint8_t kEnableInterrupt = 0x01;
constexpr std::uint8_t kCtrlDown = 0x80;
constexpr std::uint8_t kShiftDown = 0x40;
constexpr std::uint8_t kKeyDown = 0x04;
constexpr std::uint8_t kKeyReady = 0x01;
// In setting mode. Bit 1 tells that a byte written waits to be taken; they are taken at once.
constexpr std::uint8_t kNotBusy = 0x04;
constexpr std::uint8_t kDataReady = 0x01;
constexpr std::uint8_t kInterval = 0x20;
constexpr std::uint8_t kSetFunction = 0x20;

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::int64_t clock_hz)
    : clock_hz_(clock_hz), matrix_(controller, rows()), shift_(matrix_.key_index(kShiftKey)),
      ctrl_(matrix_.key_index(kCtrlKey)), caps_key_(matrix_.key_index(kCapsKey)),
      kana_key_(matrix_.key_index(kKanaKey)) {
  default_settings();
}

void Keyboard::default_settings() {
  constexpr std::array<std::array<std::uint8_t, kLevels>, kFunctionKeys> kDefaults = {{{0x01, 0x15, 0x1A},
                                                                                       {0x02, 0x18, 0x10},
                                                                                       {0x04, 0x12, 0x13},
                                                                                       {0x06, 0x05, 0x07},
                                                                                       {0x0B, 0x03, 0x0C},
                                                                                       {0x1D, 0x1D, 0x1D}}};
  functions_ = kDefaults;
  repeat_start_ = 1000;
  repeat_interval_ = 100;
  mode_ = Mode::kScan;
  interrupts_ = false;
  key_ready_ = false;
  ready_ends_ = kNever;
}

void Keyboard::power_on() {
  default_settings();
  seen_.fill(0);
  key_ = kNoKey;
  code_ = 0;
  repeats_at_ = kNever;
  busy_until_ = 0;
  caps_ = false;
  kana_ = false;
}

std::uint8_t Keyboard::code_of(int key) const {
  const std::size_t level = ctrl() ? 2 : shift() ? 1 : 0;
  if (key == kMenuKey) {
    return functions_[kMenuFunction][level];
  }
  if (key >= kFirstFunctionKey) {
    return functions_[static_cast<std::size_t>(key - kFirstFunctionKey)][level];
  }
  const Codes& codes = kCodes[static_cast<std::size_t>(key)];
  if (ctrl()) {
    return codes.ctrl;
  }
  if (kana_) {
    return shift() ? codes.kana_shift : codes.kana;
  }
  const bool is_letter = codes.shift >= 'A' && codes.shift <= 'Z';
  return shift() != (caps_ && is_letter) ? codes.shift : codes.alone;
}

void Keyboard::press(int key) {
  const std::uint8_t code = code_of(key);
  if (code == kNone.alone) {
    return;
  }
  key_ = key;
  code_ = code;
  key_ready_ = true;
  ready_ends_ = kNever;
  repeats_at_ = next_scan_ + milliseconds(repeat_start_);
}

void Keyboard::scan_locks() {
  const bool caps_down = matrix_.pressed(caps_key_);
  const bool kana_down = matrix_.pressed(kana_key_);
  caps_ = caps_ != (caps_down && !caps_held_);
  kana_ = kana_ != (kana_down && !kana_held_);
  caps_held_ = caps_down;
  kana_held_ = kana_down;
}

void Keyboard::scan_line() {
  const auto down = static_cast<std::uint8_t>(matrix_.line(line_));
  std::uint8_t& seen = seen_[line_];
  const auto pressed = static_cast<std::uint8_t>(down & ~seen);
  seen = down;
  if (pressed != 0) {
    press(line_ * kKeysPerLine + std::countr_zero(pressed));
  }
  if (key_ != kNoKey && key_ / kKeysPerLine == line_ && ((down >> (key_ % kKeysPerLine)) & 1) == 0) {
    // the key was let go: another that is still down takes its place
    key_ = kNoKey;
    repeats_at_ = kNever;
    for (std::size_t line = 0; line < kLines && key_ == kNoKey; ++line) {
      if (seen_[line] != 0) {
        press(static_cast<int>(line) * kKeysPerLine + std::countr_zero(seen_[line]));
      }
    }
  }
  if (++line_ == kLines) {
    line_ = 0;
    scan_locks();
  }
}

void Keyboard::catch_up(std::int64_t now) {
  while (next_scan_ <= now) {
    if (mode_ == Mode::kScan) {
      scan_line();
      if (next_scan_ >= repeats_at_) {
        key_ready_ = true;
        ready_ends_ = kNever;
        repeats_at_ = next_scan_ + milliseconds(repeat_interval_);
      }
    }
    next_scan_ += milliseconds(kLineScan);
  }
  if (now >= ready_ends_) {
    key_ready_ = false;
    ready_ends_ = kNever;
  }
}

std::uint8_t Keyboard::read_data(std::int64_t now) {
  catch_up(now);
  switch (mode_) {
  case Mode::kScan:
    if (key_ready_ && ready_ends_ == kNever) {
      ready_ends_ = now + clock_hz_ * kReadyMicroseconds / 1'000'000;
    }
    return code_;
  case Mode::kReadFunction: {
    const std::uint8_t code = function_ < kFunctionKeys ? functions_[function_][level_] : 0;
    if (++level_ == kLevels) {
      mode_ = Mode::kCommand;
    }
    return code;
  }
  default:
    return 0;
  }
}

std::uint8_t Keyboard::read_status(std::int64_t now) {
  catch_up(now);
  if (mode_ != Mode::kScan) {
    return static_cast<std::uint8_t>((now >= busy_until_ ? kNotBusy : 0) |
                                     (mode_ == Mode::kReadFunction ? kDataReady : 0));
  }
  std::uint8_t status = key_ready_ ? kKeyReady : 0;
  if (key_ != kNoKey) {
    status |= kKeyDown;
    status |= ctrl() ? kCtrlDown : shift() ? kShiftDown : 0;
  }
  return status;
}

void Keyboard::scan_mode_control(std::uint8_t value) {
  if ((value & kClearInterrupt) != 0) {
    key_ready_ = false;
    ready_ends_ = kNever;
  }
  interrupts_ = (value & kEnableInterrupt) != 0;
  if ((value & kEnterSetting) != 0) {
    mode_ = Mode::kCommand;
  }
}

void Keyboard::write_data(std::uint8_t value, std::int64_t now) {
  catch_up(now);
  if (mode_ == Mode::kScan) {
    scan_mode_control(value); // the ROM enters the setting mode through this port
    return;
  }
  if (mode_ == Mode::kWriteFunction) {
    if (function_ < kFunctionKeys) {
      functions_[function_][level_] = value;
    }
    if (++level_ == kLevels) {
      mode_ = Mode::kCommand;
    }
  }
}

void Keyboard::write_control(std::uint8_t value, std::int64_t now) {
  catch_up(now);
  if (mode_ == Mode::kScan) {
    scan_mode_control(value);
    return;
  }
  busy_until_ = now + clock_hz_ * kCommandMicroseconds / 1'000'000;
  const int number = value & 0x0F;
  switch (value >> 6) {
  case 0:
    mode_ = Mode::kScan;
    break;
  case 1:
    if ((value & kInterval) != 0) {
      repeat_interval_ = 20 + 20 * number;
    } else {
      repeat_start_ = 500 + 100 * number;
    }
    mode_ = Mode::kCommand;
    break;
  case 2:
    function_ = static_cast<std::uint8_t>(number - 1); // 1 is F1; 0 becomes a key there isn't
    level_ = 0;
    mode_ = (value & kSetFunction) != 0 ? Mode::kWriteFunction : Mode::kReadFunction;
    break;
  default:
    default_settings();
    break;
  }
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> lit;
  if (caps_) {
    lit.emplace_back(kCapsKey);
  }
  if (kana_) {
    lit.emplace_back(kKanaKey);
  }
  return lit;
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync("next_scan", next_scan_);
    archive.sync("line", line_);
    archive.sync_array("seen", std::span(seen_));
    archive.sync("key", key_);
    archive.sync("code", code_);
    archive.sync("key_ready", key_ready_);
    archive.sync("ready_ends", ready_ends_);
    archive.sync("repeats_at", repeats_at_);
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
    archive.sync("caps_held", caps_held_);
    archive.sync("kana_held", kana_held_);
    archive.sync("interrupts", interrupts_);
    archive.sync("mode", mode_);
    archive.sync("busy_until", busy_until_);
    archive.sync("function", function_);
    archive.sync("level", level_);
    archive.sync("repeat_start", repeat_start_);
    archive.sync("repeat_interval", repeat_interval_);
    for (auto& levels : functions_) {
      archive.sync_array("codes", std::span(levels));
    }
  });
}

} // namespace vitrine::cores::smc777
