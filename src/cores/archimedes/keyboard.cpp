// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/keyboard.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::archimedes {
namespace {
// A3000 TRM, Keyswitch mapping. The index is the row and column pair
// in hexadecimal. The extra position at &4D is absent on the UK keyboard.
constexpr std::string_view kKeys[] = {
    "Escape",      "F1",         "F2",       "F3",        "F4",         "F5",        "F6",          "F7",
    "F8",          "F9",         "F10",      "F11",       "F12",        "Print",     "Scroll Lock", "Break",
    "`",           "1",          "2",        "3",         "4",          "5",         "6",           "7",
    "8",           "9",          "0",        "-",         "=",          "Pound",     "Backspace",   "Insert",
    "Home",        "Page Up",    "Num Lock", "KP /",      "KP *",       "KP #",      "Tab",         "Q",
    "W",           "E",          "R",        "T",         "Y",          "U",         "I",           "O",
    "P",           "[",          "]",        "\\",        "Delete",     "Copy",      "Page Down",   "KP 7",
    "KP 8",        "KP 9",       "KP -",     "Left Ctrl", "A",          "S",         "D",           "F",
    "G",           "H",          "J",        "K",         "L",          ";",         "'",           "Return",
    "KP 4",        "KP 5",       "KP 6",     "KP +",      "Left Shift", "",          "Z",           "X",
    "C",           "V",          "B",        "N",         "M",          ",",         ".",           "/",
    "Right Shift", "Up",         "KP 1",     "KP 2",      "KP 3",       "Caps Lock", "Left Alt",    "Space",
    "Right Alt",   "Right Ctrl", "Left",     "Down",      "Right",      "KP 0",      "KP .",        "KP Enter"};
constexpr unsigned kMissing = 0x4d;
constexpr int kReset = 0xff;
constexpr int kResetAck1 = 0xfe;
constexpr int kResetAck2 = 0xfd;
constexpr int kByteAck = 0x3f;
constexpr int kRequestId = 0x20;
constexpr int kMouseRequest = 0x22;
constexpr int kDown = 0xc0;
constexpr int kUp = 0xd0;

// What Shift gives, by the legends printed on the UK keyboard.
constexpr std::pair<std::string_view, std::string_view> kShifted[] = {
    {"`", "~"}, {"1", "!"},  {"2", "@"}, {"3", "#"}, {"4", "$"}, {"5", "%"},           {"6", "^"}, {"7", "&"},
    {"8", "*"}, {"9", "("},  {"0", ")"}, {"-", "_"}, {"=", "+"}, {"[", "{"},           {"]", "}"}, {"\\", "|"},
    {";", ":"}, {"'", "\""}, {",", "<"}, {".", ">"}, {"/", "?"}, {"Pound", "\xC2\xA4"}};

std::string control(unsigned code) { return "Key " + std::string(kKeys[code]); }
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  for (unsigned code = 0; code < std::size(kKeys); ++code) {
    if (code != kMissing) {
      buttons_[code] = controller.add_button(control(code), "Keyboard");
    }
  }
  unsigned code = kMouse;
  for (const auto* name : {"Mouse Left", "Mouse Middle", "Mouse Right"}) {
    buttons_[code++] = controller.add_button(name, "Mouse");
  }
  horizontal_ = controller.add_axis("Mouse X", {-64, 63, 0}, "Mouse");
  vertical_ = controller.add_axis("Mouse Y", {-64, 63, 0}, "Mouse");
}

void Keyboard::update(const emu::InputFrame& input) {
  for (unsigned code = 0; code < buttons_.size(); ++code) {
    if ((code < std::size(kKeys) && code != kMissing) || code >= kMouse) {
      down_[code] = static_cast<std::uint8_t>(input.pressed(buttons_[code]));
      if (down_[code] != 0 && reported_[code] == 0) {
        tapped_[code] = 1;
      }
    }
  }
  x_ = std::clamp(x_ + input.axis(horizontal_), -64, 63);
  y_ = std::clamp(y_ - input.axis(vertical_), -64, 63);
  changed_ = true;
}

void Keyboard::send(int value) {
  pending_ = value;
  delay_ = 11 * 256; // 8N2 at 31250 baud, in 8 MHz clocks
}

void Keyboard::mouse() {
  send(x_ & 127);
  second_ = y_ & 127;
  x_ = 0;
  y_ = 0;
  waiting_ = true;
}

void Keyboard::command(int value) {
  if (value == kReset) {
    mode_ = 0;
    reported_.fill(0);
    tapped_.fill(0);
    waiting_ = false;
    second_ = -1;
    send(kReset);
  } else if (value == kResetAck1 || value == kResetAck2) {
    send(value);
  } else if (value == kByteAck && second_ >= 0) {
    send(second_);
    second_ = -1;
  } else if (value >= 0x30 && value <= 0x33) { // NACK, SACK, MACK, SMAK
    mode_ = static_cast<unsigned>(value) & 3;
    waiting_ = false;
    changed_ = true;
  } else if (value == kRequestId) {
    send(0x81); // UK keyboard
  } else if (value == kMouseRequest) {
    mouse();
  } else if ((value & 0xf0) == 0x40) {
    send(0xe0 | (value & 15)); // RQPD echoes the low nibble
  } else if (value < 8) {
    leds_ = static_cast<unsigned>(value);
  }
}

void Keyboard::scan() {
  if ((mode_ & 1) != 0) {
    for (unsigned code = 0; code < down_.size(); ++code) {
      const auto now = static_cast<std::uint8_t>(down_[code] | tapped_[code]);
      if (now != reported_[code]) {
        reported_[code] = now;
        tapped_[code] = 0;
        const int prefix = now != 0 ? kDown : kUp;
        send(prefix | static_cast<int>(code >> 4));
        second_ = prefix | static_cast<int>(code & 15);
        waiting_ = true;
        return;
      }
    }
  }
  if ((mode_ & 2) != 0 && (x_ != 0 || y_ != 0)) {
    mouse();
  }
  changed_ = false;
}

void Keyboard::advance(Ioc& ioc, unsigned clocks) {
  const int value = ioc.transmitted();
  if (value >= 0) {
    command(value);
  }
  if (pending_ >= 0) {
    if (delay_ > clocks) {
      delay_ -= clocks;
    } else if ((ioc.read(Ioc::StatusB) & Ioc::RxFull) == 0) {
      ioc.receive(static_cast<std::uint8_t>(pending_));
      pending_ = -1;
    }
  } else if (!waiting_ && changed_ && mode_ != 0) {
    scan();
  }
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows;
  constexpr unsigned kRows[] = {0, 0x10, 0x26, 0x3b, 0x4c, 0x5d, 0x68};
  for (unsigned row = 0; row < 6; ++row) {
    auto& keys = rows.emplace_back().keys;
    for (unsigned code = kRows[row]; code < kRows[row + 1]; ++code) {
      if (code == kMissing) {
        continue;
      }
      float gap = 0;
      switch (code) {
      case 1:
        gap = 1;
        break;
      case 5:
      case 9:
      case 13:
      case 0x1f:
      case 0x22:
      case 0x34:
      case 0x37:
      case 0x62:
      case 0x65:
        gap = 0.5f;
        break;
      case 0x48:
        gap = 4;
        break;
      case 0x59:
      case 0x5a:
        gap = 1.5f;
        break;
      }
      if (gap != 0) {
        keys.push_back({"", "", "", gap});
      }
      const auto name = kKeys[code];
      float width = 1;
      switch (code) {
      case 0x1e:
      case 0x65:
        width = 2;
        break;
      case 0x26:
      case 0x3b:
      case 0x5d:
      case 0x5e:
      case 0x60:
      case 0x61:
        width = 1.5f;
        break;
      case 0x47:
      case 0x4c:
        width = 2.25f;
        break;
      case 0x58:
        width = 2.75f;
        break;
      case 0x5f:
        width = 7;
        break;
      }
      const bool modifier = name.starts_with("Left ") || name.starts_with("Right ");
      auto label = modifier ? name.substr(name.find(' ') + 1) : name.starts_with("KP ") ? name.substr(3) : name;
      if (name == "Pound") {
        label = "\xC2\xA3";
      }
      const auto* shifted = std::ranges::find(kShifted, name, [](const auto& key) { return key.first; });
      keys.push_back({control(code),
                      std::string(label),
                      std::string(shifted != std::end(kShifted) ? shifted->second : ""),
                      width,
                      modifier,
                      {},
                      modifier || (name.size() > 1 && name != "Pound"),
                      code >= 1 && code <= 12});
    }
  }
  return rows;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> result;
  constexpr unsigned kLamps[] = {0x5d, 0x22, 0x0e};
  for (unsigned i = 0; i < 3; ++i) {
    if ((leds_ & (1u << i)) != 0) {
      result.push_back(control(kLamps[i]));
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (unsigned i = 0; i < std::size(kKeys); ++i) {
    if (i != kMissing) {
      const auto name = kKeys[i];
      result[control(i)] = name.starts_with("KP ") ? "Keypad " + std::string(name.substr(3)) : std::string(name);
    }
  }
  result["Key Pound"] = "#";
  result["Key Copy"] = "End";
  result["Key Print"] = "PrintScreen";
  result["Key Break"] = "Pause";
  result["Key Num Lock"] = "Numlock";
  for (const auto* name : {"Mouse Left", "Mouse Middle", "Mouse Right"}) {
    result[name] = name;
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.sync_array("Down", std::span(down_));
  archive.sync_array("Reported", std::span(reported_));
  if (archive.section_version() >= 2) {
    archive.sync_array("Tapped", std::span(tapped_));
  }
  archive.sync("X", x_);
  archive.sync("Y", y_);
  archive.sync("Leds", leds_);
  archive.sync("Mode", mode_);
  archive.sync("Delay", delay_);
  archive.sync("Pending", pending_);
  archive.sync("Second", second_);
  archive.sync("Waiting", waiting_);
  archive.sync("Changed", changed_);
}
} // namespace vitrine::cores::archimedes
