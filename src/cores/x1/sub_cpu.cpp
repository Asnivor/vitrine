// SPDX-License-Identifier: LGPL-2.1-or-later
// copyright-holders:Angelo Salese, Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/sharp/x1.cpp (keyboard tables and sub_io_r/w)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x1/sub_cpu.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace vitrine::cores::x1 {
namespace {

// MAME check_keyboard_press. Bit 8 on the internal code pulls TEN low.
enum Key { kCtrl = 0x180, kShift, kKana, kCaps, kGraph, kRightShift };
constexpr const char* kRows = "BREAK F1 F2 F3 F4 F5 #3 GRAPH CAPS KANA\n"
                              "ESC 1 2 3 4 5 6 7 8 9 0 - ^ Yen DEL #1 KP7 KP8 KP9 KP-\n"
                              "TAB Q W E R T Y U I O P @ [ RETURN #1 KP4 KP5 KP6 KP+\n"
                              "CTRL A S D F G H J K L ; : ] #2 KP1 KP2 KP3 KP*\n"
                              "SHIFT Z X C V B N M , . / _ RSHIFT Up #1 KP0 KP. KP/ KP=\n"
                              "#3 SPACE #3 Left Down Right";

int scan_code(const std::string& label) {
  static const std::map<std::string, int> codes{{"BREAK", 3},      {"DEL", 8},
                                                {"TAB", 9},        {"RETURN", 13},
                                                {"ESC", 27},       {"Right", 28},
                                                {"Left", 29},      {"Up", 30},
                                                {"Down", 31},      {"SPACE", 32},
                                                {"Yen", 92},       {"CTRL", kCtrl},
                                                {"SHIFT", kShift}, {"RSHIFT", kRightShift},
                                                {"KANA", kKana},   {"CAPS", kCaps},
                                                {"GRAPH", kGraph}, {"KP-", 0x12D},
                                                {"KP+", 0x12B},    {"KP*", 0x12A},
                                                {"KP.", 0x12E},    {"KP/", 0x12F},
                                                {"KP=", 0x13D}};
  if (label.size() == 1) {
    return label.front();
  }
  if (label.starts_with('F')) {
    return 0x170 + label.back() - '0';
  }
  if (label.starts_with("KP") && label.back() >= '0' && label.back() <= '9') {
    return 0x120 + label.back() - '0';
  }
  return codes.at(label);
}

constexpr std::uint8_t kKanaTable[][3] = {
    {0x2c, 0xc8, 0xa4}, // , / ne / japanese comma
    {0x2d, 0xce, 0x00}, // - / ho
    {0x2e, 0xd9, 0xa1}, // . / ru / japanese period
    {0x2f, 0xd2, 0xa5}, // / / me / nakaguro
    {0x30, 0xdc, 0xa6}, // 0 / wa / wo
    {0x31, 0xc7, 0x00}, // 1 / nu
    {0x32, 0xcc, 0x00}, // 2 / fu
    {0x33, 0xb1, 0xa7}, // 3 / a / small a
    {0x34, 0xb3, 0xa9}, // 4 / u / small u
    {0x35, 0xb4, 0xaa}, // 5 / e / small e
    {0x36, 0xb5, 0xab}, // 6 / o / small o
    {0x37, 0xd4, 0xac}, // 7 / ya / small ya
    {0x38, 0xd5, 0xad}, // 8 / yu / small yu
    {0x39, 0xd6, 0xae}, // 9 / yo / small yo
    {0x3a, 0xb9, 0x00}, // : / ke
    {0x3b, 0xda, 0x00}, // ; / re
    {0x3c, 0x00, 0x00}, {0x3d, 0x00, 0x00}, {0x3e, 0x00, 0x00}, {0x3f, 0x00, 0x00}, {0x40, 0xde, 0x00}, // @ / dakuten
    {0x41, 0xc1, 0x00},                                                                                 // A / chi
    {0x42, 0xba, 0x00},                                                                                 // B / ko
    {0x43, 0xbf, 0x00},                                                                                 // C / so
    {0x44, 0xbc, 0x00},                                                                                 // D / shi
    {0x45, 0xb2, 0xa8}, // E / i / small i
    {0x46, 0xca, 0x00}, // F / ha
    {0x47, 0xb7, 0x00}, // G / ki
    {0x48, 0xb8, 0x00}, // H / ku
    {0x49, 0xc6, 0x00}, // I / ni
    {0x4a, 0xcf, 0x00}, // J / ma
    {0x4b, 0xc9, 0x00}, // K / no
    {0x4c, 0xd8, 0x00}, // L / ri
    {0x4d, 0xd3, 0x00}, // M / mo
    {0x4e, 0xd0, 0x00}, // N / mi
    {0x4f, 0xd7, 0x00}, // O / ra
    {0x50, 0xbe, 0x00}, // P / se
    {0x51, 0xc0, 0x00}, // Q / ta
    {0x52, 0xbd, 0x00}, // R / su
    {0x53, 0xc4, 0x00}, // S / to
    {0x54, 0xb6, 0x00}, // T / ka
    {0x55, 0xc5, 0x00}, // U / na
    {0x56, 0xcb, 0x00}, // V / hi
    {0x57, 0xc3, 0x00}, // W / te
    {0x58, 0xbb, 0x00}, // X / sa
    {0x59, 0xdd, 0x00}, // Y / n
    {0x5a, 0xc2, 0xaf}, // Z / tsu / small tsu
    {0x5b, 0xdf, 0xa2}, // [ / handakuten / opening quotation mark
    {0x5c, 0xb0, 0x00}, // yen symbol / long vowel mark
    {0x5d, 0xd1, 0xa3}, // ] / mu / closing quotation mark
    {0x5e, 0xcd, 0x00}, // ^ / he
    {0x5f, 0xdb, 0x00}  // _ / ro
};

enum Command {
  kTimerSet = 0xD0,
  kTimerRead = 0xD8,     // eight six-byte TV recording schedules
  kGame = 0xE3,          // three bytes of simultaneous game keys
  kVector = 0xE4,        // IM 2 vector, zero disables keyboard interrupts
  kClearTimer = 0xE5,    // acknowledge a recording timer interrupt
  kKeyboard = 0xE6,      // active-low modifiers followed by the key code
  kTvSet = 0xE7,         // TV control byte
  kTvRead = 0xE8,        // read the last TV setting
  kTransport = 0xE9,     // send one command to the cassette mechanism
  kTransportRead = 0xEA, // current mechanism command
  kTapeStatus = 0xEB,    // record enabled, tape present, before end
  kDateSet = 0xEC,       // day, month/weekday, year
  kDateRead = 0xED,      // read the three date bytes
  kTimeSet = 0xEE,       // hours, minutes, seconds
  kTimeRead = 0xEF       // read the three time bytes
};

enum Transport { kEject, kStop, kPlay, kForward, kRewind, kApssNext, kApssPrevious, kRecord = 10 };

} // namespace

SubCpu::SubCpu(emu::ControllerDefinition& controller) {
  buttons_.fill(-1);
  std::istringstream keys(kRows);
  std::string label;
  while (keys >> label) {
    if (!label.starts_with('#')) {
      buttons_[scan_code(label)] = static_cast<int>(controller.add_button("Key " + label, "Keyboard"));
    }
  }
  for (int player = 0; player < 2; ++player) {
    const auto prefix = "P" + std::to_string(player + 1);
    int index = 0;
    for (const auto* name : {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"}) {
      stick_buttons_[player][index++] = controller.add_button(prefix + " " + name, prefix);
    }
  }
}

std::vector<emu::KeyboardRow> SubCpu::layout() const {
  std::vector<emu::KeyboardRow> rows;
  std::istringstream keyboard(kRows);
  std::string line;
  while (std::getline(keyboard, line)) {
    auto& row = rows.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      auto& key = row.keys.emplace_back();
      if (label.starts_with('#')) {
        key.width = static_cast<float>(label[1] - '0');
        continue;
      }
      key.control = "Key " + label;
      key.label = label.starts_with("KP") ? label.substr(2) : label == "RSHIFT" ? "SHIFT" : label;
      key.modifier = scan_code(label) >= kCtrl;
      key.sticky = key.modifier && label != "CAPS" && label != "KANA";
      key.accent = label == "BREAK" || (label.size() > 1 && label.front() == 'F'); // F1 to F5, not the letter
      key.width = label == "SPACE"                                ? 7.0f
                  : label == "RETURN" || label.ends_with("SHIFT") ? 2.0f
                  : key.modifier || key.accent                    ? 1.5f
                                                                  : 1.0f;
      if (label.size() == 1 && label.front() >= '1' && label.front() <= '9') {
        key.alt = std::string(1, static_cast<char>(label.front() ^ 0x10));
      } else if (label == "DEL") {
        key.alt = "INS";
      } else if (label == ":") {
        key.alt = "*";
      } else if (label == ";") {
        key.alt = "+";
      }
    }
  }
  return rows;
}

std::map<std::string, std::string> SubCpu::bindings() {
  std::map<std::string, std::string> bindings{{"Key RETURN", "Return"},
                                              {"Key SPACE", "Space"},
                                              {"Key SHIFT", "Left Shift"},
                                              {"Key RSHIFT", "Right Shift"},
                                              {"Key CTRL", "Left Ctrl, Right Ctrl"},
                                              {"Key CAPS", "CapsLock"},
                                              {"Key GRAPH", "Left Alt"},
                                              {"Key ESC", "Escape"},
                                              {"Key TAB", "Tab"},
                                              {"Key BREAK", "End"},
                                              {"Key KANA", "Right Alt"},
                                              {"Key DEL", "Backspace, Delete"},
                                              {"Key :", "'"},
                                              {"Key ^", "="},
                                              {"Key @", "["},
                                              {"Key [", "]"},
                                              {"Key ]", "\\"},
                                              {"Key Yen", "`"},
                                              {"Key _", "PageUp"}};
  for (char label : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-;.,/")) {
    bindings[std::string("Key ") + label] = std::string(1, label);
  }
  for (const std::string label : {"Up", "Down", "Left", "Right", "F1", "F2", "F3", "F4", "F5"}) {
    bindings["Key " + label] = label;
  }
  for (char label : std::string("0123456789+-*/.=")) {
    bindings[std::string("Key KP") + label] = std::string("Keypad ") + label;
  }
  return bindings;
}

void SubCpu::sample(const emu::InputFrame& input) {
  const auto held = [&](int code) {
    return buttons_[code] >= 0 && input.pressed(static_cast<std::size_t>(buttons_[code]));
  };
  for (int player = 0; player < 2; ++player) {
    sticks_[player] = 0xFF;
    for (int bit = 0; bit < 6; ++bit) {
      if (input.pressed(stick_buttons_[player][bit])) {
        sticks_[player] &= static_cast<std::uint8_t>(~(1 << (bit < 4 ? bit : bit + 1)));
      }
    }
  }
  // E3 returns simultaneous contacts, independent of the encoded character.
  constexpr int kGameKeys[] = {'Q',   'W',   'E',   'A',   'D', 'Z', 'X',   'C',   0x127, 0x124, 0x121, 0x128,
                               0x122, 0x129, 0x126, 0x123, 27,  '1', 0x12D, 0x12B, 0x12A, 9,     32,    13};
  game_.fill(0);
  for (int i = 0; i < 24; ++i) {
    if (held(kGameKeys[i])) {
      game_[i / 8] |= static_cast<std::uint8_t>(0x80 >> (i % 8));
    }
  }
  int code = 0;
  for (int i = 1; i < kCtrl; ++i) {
    if (held(i)) {
      code = i;
      break;
    }
  }
  // MAME key_modifiers marks CAPS and KANA as mechanical locks.
  if (held(kCaps) && !caps_held_) {
    caps_ = !caps_;
  }
  if (held(kKana) && !kana_held_) {
    kana_ = !kana_;
  }
  caps_held_ = held(kCaps);
  kana_held_ = held(kKana);
  const bool shift = held(kShift) || held(kRightShift);
  const auto previous = key_;
  const auto flags = modifiers_;
  modifiers_ = static_cast<std::uint8_t>(~((held(kCtrl) ? 1 : 0) | (shift ? 2 : 0) | (kana_ ? 4 : 0) | (caps_ ? 8 : 0) |
                                           (held(kGraph) ? 16 : 0) | (code != 0 ? 64 : 0) | (code >= 256 ? 128 : 0)));
  if (code >= 0x171 && shift) {
    code += 5;
  } else if (kana_ && code >= 0x2C && code <= 0x5F) {
    const auto kana = kKanaTable[code - 0x2C][shift ? 2 : 1];
    if (kana != 0) {
      code = kana;
    }
  } else if (held(kCtrl) && code >= 'A' && code <= '_') {
    code -= 64;
  } else if (code >= 'A' && code <= 'Z') {
    if (shift == caps_) {
      code += 32;
    }
  } else if (shift && code >= ',' && code <= ';') {
    code ^= 0x10;
  } else if (shift && (code == '@' || (code >= '[' && code <= '_'))) {
    code += 32;
  }
  key_ = static_cast<std::uint8_t>(code | (held(kGraph) && code != 0 ? 0x80 : 0));
  if (vector_ != 0 && (previous != key_ || ((flags ^ modifiers_) & 0xC0) != 0)) {
    keyboard_reply();
    pending_ = true;
  }

  // Deterministic clock, one tick per NTSC frame, packed BCD.
  if (++ticks_ == 60) {
    ticks_ = 0;
    for (int i = 5; i >= 3; --i) {
      auto& digit = calendar_[i];
      if ((++digit & 15) == 10) {
        digit += 6;
      }
      if (digit < (i == 3 ? 0x24 : 0x60)) {
        break;
      }
      digit = 0;
      if (i == 3) {
        // ED returns BCD date and year, with binary month and weekday
        // sharing the middle byte. The two-digit clock repeats every century.
        const auto decimal = [](int bcd) { return (bcd >> 4) * 10 + (bcd & 15); };
        const auto packed = [](int n) { return static_cast<std::uint8_t>((n / 10) * 16 + n % 10); };
        constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        const int year = decimal(calendar_[2]);
        int month = std::clamp(calendar_[1] >> 4, 1, 12);
        int day = decimal(calendar_[0]) + 1;
        if (day > kDays[month - 1] + (month == 2 && year % 4 == 0 ? 1 : 0)) {
          day = 1;
          if (++month == 13) {
            month = 1;
            calendar_[2] = packed((year + 1) % 100);
          }
        }
        calendar_[0] = packed(day);
        calendar_[1] = static_cast<std::uint8_t>((month << 4) | (((calendar_[1] & 15) + 1) % 7));
      }
    }
  }
}

void SubCpu::reset() {
  vector_ = command_ = tape_ = key_ = 0;
  remaining_ = position_ = parameter_ = 0;
  pending_ = stopped_ = false;
  reply_.fill(0);
}

void SubCpu::keyboard_reply() {
  reply_[0] = modifiers_;
  reply_[1] = key_;
  remaining_ = 2;
  position_ = 0;
}

std::uint8_t SubCpu::acknowledge() {
  pending_ = false;
  return vector_;
}

bool SubCpu::tape_test() {
  // STOP pulses PB0 low for one read (MAME x1_portb_r).
  return !std::exchange(stopped_, false);
}

std::uint8_t SubCpu::read() {
  // Rally-X reads the previous two bytes even when OBF says the reply is exhausted.
  if (empty()) {
    position_ ^= 1;
    return reply_[position_ ^ 1];
  }
  const auto value = reply_[position_++];
  if (--remaining_ == 0) {
    position_ = 0;
  }
  return value;
}

void SubCpu::transport(devices::TapeDeck& deck, std::int64_t cycle) {
  if (tape_ != kForward || !deck.playing()) {
    return;
  }
  // MAME cmt_seek_cb advances the head one second per callback. Run
  // through the recorded edges so a fast wind never wraps to the start.
  constexpr int kSecond = 4'000'000;
  deck.advance(cycle, kSecond);
  if (!deck.playing()) {
    tape_ = kStop;
    stopped_ = true;
  }
}

void SubCpu::write(std::uint8_t value, devices::TapeDeck& deck) {
  if (parameter_ != 0) {
    --parameter_;
    if (command_ == kVector) {
      vector_ = value;
      pending_ = false;
    } else if (command_ == kTvSet) {
      tv_ = value;
    } else if (command_ == kTransport) {
      tape_ = value;
      switch (value) {
      case kPlay:
        deck.play();
        break;
      case kRecord:
        deck.record();
        break;
      case kRewind:
        deck.rewind();
        tape_ = kStop;
        break;
      case kForward:
        deck.play();
        break;
      case kApssNext:
      case kApssPrevious: {
        // The TAP reader splits on four seconds of silence (MAME cmt_command).
        deck.stop(false);
        const int target = deck.current_block() + (value == kApssNext ? 1 : -1);
        if (target >= 0 && target < static_cast<int>(deck.blocks().size())) {
          deck.set_current_block(target);
        } else if (target < 0) {
          deck.rewind();
        }
        tape_ = kStop;
        stopped_ = true;
        break;
      }
      case kStop:
      case kEject:
        deck.stop();
        stopped_ = true;
        break;
      }
    } else if (command_ == kDateSet || command_ == kTimeSet) {
      calendar_[(command_ == kDateSet ? 2 : 5) - parameter_] = value;
    } else {
      timers_[(command_ & 7) * 6 + 5 - parameter_] = value;
    }
    return;
  }
  command_ = value;
  remaining_ = position_ = 0;
  if (value >= kTimerSet && value < kTimerRead) {
    parameter_ = 6;
  } else if (value >= kTimerRead && value < kTimerRead + 8) {
    std::copy_n(timers_.begin() + (value & 7) * 6, 6, reply_.begin());
    remaining_ = 6;
  }
  switch (value) {
  case kGame:
    std::copy(game_.begin(), game_.end(), reply_.begin());
    remaining_ = 3;
    break;
  case kVector:
  case kTransport:
  case kTvSet:
    parameter_ = 1;
    break;
  case kClearTimer:
    break; // timed recording interrupts are not generated
  case kKeyboard:
    keyboard_reply();
    break;
  case kTvRead:
  case kTransportRead:
  case kTapeStatus:
    reply_[0] = value == kTvRead ? tv_ : value == kTransportRead ? tape_ : deck.loaded() ? 7 : 5;
    remaining_ = 1;
    break;
  case kDateSet:
  case kTimeSet:
    parameter_ = 3;
    break;
  case kDateRead:
  case kTimeRead:
    std::copy_n(calendar_.begin() + (value == kDateRead ? 0 : 3), 3, reply_.begin());
    remaining_ = 3;
    break;
  }
}

void SubCpu::sync_state(emu::StateArchive& archive) {
  archive.section("sub_cpu", 1, [&] {
    archive.sync_array("reply", std::span(reply_));
    archive.sync_array("calendar", std::span(calendar_));
    archive.sync_array("timers", std::span(timers_));
    archive.sync_array("game", std::span(game_));
    archive.sync_array("sticks", std::span(sticks_));
    archive.sync("ticks", ticks_);
    archive.sync("position", position_);
    archive.sync("remaining", remaining_);
    archive.sync("parameter", parameter_);
    archive.sync("command", command_);
    archive.sync("vector", vector_);
    archive.sync("tape", tape_);
    archive.sync("tv", tv_);
    archive.sync("key", key_);
    archive.sync("modifiers", modifiers_);
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
    archive.sync("caps_held", caps_held_);
    archive.sync("kana_held", kana_held_);
    archive.sync("pending", pending_);
    archive.sync("stopped", stopped_);
  });
}

} // namespace vitrine::cores::x1
