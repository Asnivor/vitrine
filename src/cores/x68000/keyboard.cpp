// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/keyboard.h"

#include "cores/x68000/video.h"

#include <algorithm>
#include <map>
#include <string>

namespace vitrine::cores::x68000 {
namespace {

constexpr std::int64_t kMillisecond = kTicksPerSecond / 1000;
// A start bit, eight of data, a parity bit's worth of stop and a stop bit.
constexpr std::int64_t kKeyboardByte = kTicksPerSecond * 11 / 2400;
constexpr std::int64_t kMouseByte = kTicksPerSecond * 11 / 4800;

// Scan codes (Inside X68000 p. 358). A code of 0 is a gap; the shift keys share one.
struct Key {
  int code;
  int row;
  const char* name;
  const char* host;
  float width;
};

constexpr Key kKeys[] = {
    {0x61, 0, "BREAK", "Pause", 1.25F},
    {0x62, 0, "COPY", "PrintScreen", 1.25F},
    {0, 0, "", "", 0.25F},
    {0x63, 0, "F1", "F1", 1},
    {0x64, 0, "F2", "F2", 1},
    {0x65, 0, "F3", "F3", 1},
    {0x66, 0, "F4", "F4", 1},
    {0x67, 0, "F5", "F5", 1},
    {0, 0, "", "", 0.25F},
    {0x68, 0, "F6", "F6", 1},
    {0x69, 0, "F7", "F7", 1},
    {0x6A, 0, "F8", "F8", 1},
    {0x6B, 0, "F9", "F9", 1},
    {0x6C, 0, "F10", "F10", 1},
    {0, 0, "", "", 0.25F},
    {0x5A, 0, "KANA", "Right Ctrl+K", 1},
    {0x5B, 0, "ROMAJI", "Right Ctrl+R", 1},
    {0x5C, 0, "CODE", "Right Ctrl+C", 1},
    {0x5D, 0, "CAPS", "Caps Lock", 1},
    {0, 0, "", "", 0.25F},
    {0x52, 0, "SYMBOL", "Right Ctrl+S", 1},
    {0x53, 0, "REGIST", "Right Ctrl+T", 1},
    {0x54, 0, "HELP", "F12", 1},
    {0x01, 1, "ESC", "Esc", 1},
    {0x02, 1, "1", "1", 1},
    {0x03, 1, "2", "2", 1},
    {0x04, 1, "3", "3", 1},
    {0x05, 1, "4", "4", 1},
    {0x06, 1, "5", "5", 1},
    {0x07, 1, "6", "6", 1},
    {0x08, 1, "7", "7", 1},
    {0x09, 1, "8", "8", 1},
    {0x0A, 1, "9", "9", 1},
    {0x0B, 1, "0", "0", 1},
    {0x0C, 1, "-", "-", 1},
    {0x0D, 1, "^", "=", 1},
    {0x0E, 1, "Yen", "\\", 1},
    {0x0F, 1, "BS", "Backspace", 1},
    {0, 1, "", "", 0.5F},
    {0x36, 1, "HOME", "Home", 1},
    {0x5E, 1, "INS", "Insert", 1},
    {0x37, 1, "DEL", "Delete", 1},
    {0, 1, "", "", 0.5F},
    {0x3F, 1, "Keypad CLR", "Numlock", 1},
    {0x40, 1, "Keypad /", "Keypad /", 1},
    {0x41, 1, "Keypad *", "Keypad *", 1},
    {0x42, 1, "Keypad -", "Keypad -", 1},
    {0x10, 2, "TAB", "Tab", 1.5F},
    {0x11, 2, "Q", "Q", 1},
    {0x12, 2, "W", "W", 1},
    {0x13, 2, "E", "E", 1},
    {0x14, 2, "R", "R", 1},
    {0x15, 2, "T", "T", 1},
    {0x16, 2, "Y", "Y", 1},
    {0x17, 2, "U", "U", 1},
    {0x18, 2, "I", "I", 1},
    {0x19, 2, "O", "O", 1},
    {0x1A, 2, "P", "P", 1},
    {0x1B, 2, "@", "[", 1},
    {0x1C, 2, "[", "]", 1},
    {0x1D, 2, "RETURN", "Return", 1.5F},
    {0, 2, "", "", 0.5F},
    {0x39, 2, "ROLL DOWN", "PageUp", 1},
    {0x38, 2, "ROLL UP", "PageDown", 1},
    {0x3A, 2, "UNDO", "End", 1},
    {0, 2, "", "", 0.5F},
    {0x43, 2, "Keypad 7", "Keypad 7", 1},
    {0x44, 2, "Keypad 8", "Keypad 8", 1},
    {0x45, 2, "Keypad 9", "Keypad 9", 1},
    {0x46, 2, "Keypad +", "Keypad +", 1},
    {0x71, 3, "CTRL", "Left Ctrl", 1.75F},
    {0x1E, 3, "A", "A", 1},
    {0x1F, 3, "S", "S", 1},
    {0x20, 3, "D", "D", 1},
    {0x21, 3, "F", "F", 1},
    {0x22, 3, "G", "G", 1},
    {0x23, 3, "H", "H", 1},
    {0x24, 3, "J", "J", 1},
    {0x25, 3, "K", "K", 1},
    {0x26, 3, "L", "L", 1},
    {0x27, 3, ";", ";", 1},
    {0x28, 3, ":", "'", 1},
    {0x29, 3, "]", "`", 1},
    {0, 3, "", "", 1.75F},
    {0x3B, 3, "Left", "Left", 1},
    {0x3C, 3, "Up", "Up", 1},
    {0x3D, 3, "Right", "Right", 1},
    {0, 3, "", "", 0.5F},
    {0x47, 3, "Keypad 4", "Keypad 4", 1},
    {0x48, 3, "Keypad 5", "Keypad 5", 1},
    {0x49, 3, "Keypad 6", "Keypad 6", 1},
    {0x4A, 3, "Keypad =", "Application", 1},
    {0x70, 4, "SHIFT", "Left Shift", 2.25F},
    {0x2A, 4, "Z", "Z", 1},
    {0x2B, 4, "X", "X", 1},
    {0x2C, 4, "C", "C", 1},
    {0x2D, 4, "V", "V", 1},
    {0x2E, 4, "B", "B", 1},
    {0x2F, 4, "N", "N", 1},
    {0x30, 4, "M", "M", 1},
    {0x31, 4, ",", ",", 1},
    {0x32, 4, ".", ".", 1},
    {0x33, 4, "/", "/", 1},
    {0x34, 4, "_", "#", 1},
    {0x70, 4, "SHIFT", "Left Shift", 1.75F},
    {0, 4, "", "", 1.5F},
    {0x3E, 4, "Down", "Down", 1},
    {0, 4, "", "", 1.5F},
    {0x4B, 4, "Keypad 1", "Keypad 1", 1},
    {0x4C, 4, "Keypad 2", "Keypad 2", 1},
    {0x4D, 4, "Keypad 3", "Keypad 3", 1},
    {0x4E, 4, "Keypad ENTER", "Keypad Enter", 1},
    {0, 5, "", "", 1},
    {0x5F, 5, "HIRAGANA", "Right Ctrl+H", 1},
    {0x55, 5, "XF1", "Right Ctrl+1", 1.25F},
    {0x56, 5, "XF2", "Right Ctrl+2", 1.25F},
    {0x35, 5, "SPACE", "Space", 5},
    {0x57, 5, "XF3", "Right Ctrl+3", 1.25F},
    {0x58, 5, "XF4", "Right Ctrl+4", 1.25F},
    {0x59, 5, "XF5", "Right Ctrl+5", 1.25F},
    {0x60, 5, "ZENKAKU", "Right Ctrl+Z", 1},
    {0, 5, "", "", 1.25F},
    {0x72, 5, "OPT.1", "Left Alt", 1.5F},
    {0x73, 5, "OPT.2", "Right Alt", 1.5F},
    {0, 5, "", "", 0.5F},
    {0x4F, 5, "Keypad 0", "Keypad 0", 1},
    {0x50, 5, "Keypad ,", "ScrollLock", 1},
    {0x51, 5, "Keypad .", "Keypad .", 1},
};

// The lamps from bit 0 up.
constexpr int kLampKeys[] = {0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60};

std::string control_name(const Key& key) { return std::string("Key ") + key.name; }

// What the on-screen key says. A name too long for its cap has a space where it can go on to a second line.
std::string legend(const std::string& name) {
  static const std::map<std::string, std::string> kLegends{{"Yen", "\u00A5"},          {"ROMAJI", "ROMA JI"},
                                                           {"SYMBOL", "SYM BOL"},      {"REGIST", "REG IST"},
                                                           {"HIRAGANA", "HIRA GANA"}, {"ZENKAKU", "ZEN KAKU"}};
  if (const auto found = kLegends.find(name); found != kLegends.end()) {
    return found->second;
  }
  return name.starts_with("Keypad ") ? name.substr(7) : name;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  for (const Key& key : kKeys) {
    std::size_t& button = buttons_[static_cast<std::size_t>(key.code)];
    if (key.code != 0 && button == 0) {
      // One more than its number, so that 0 is a code without a key.
      button = controller.add_button(control_name(key), "Keyboard") + 1;
    }
  }
}

void Keyboard::reset(std::int64_t time) {
  down_.fill(false);
  queue_count_ = 0;
  queue_head_ = 0;
  repeating_ = -1;
  repeat_delay_ms_ = 500;
  repeat_period_ms_ = 110;
  lamps_ = 0x7F;
  enabled_ = true;
  mouse_control_ = true;
  next_event_ = time;
}

void Keyboard::push(std::uint8_t code) {
  if (queue_count_ < kQueueSize) {
    queue_[static_cast<std::size_t>((queue_head_ + queue_count_) % kQueueSize)] = code;
    ++queue_count_;
  }
}

void Keyboard::update(const emu::InputFrame& input) {
  for (std::size_t code = 1; code < buttons_.size(); ++code) {
    if (buttons_[code] == 0) {
      continue;
    }
    const bool down = input.pressed(buttons_[code] - 1);
    if (down != down_[code]) {
      down_[code] = down;
      push(static_cast<std::uint8_t>(code | (down ? 0 : 0x80)));
    }
  }
}

int Keyboard::send(std::int64_t time, bool allowed) {
  if (time < next_event_) {
    return -1;
  }
  int code = -1;
  if (allowed && enabled_) {
    if (queue_count_ != 0) {
      code = queue_[static_cast<std::size_t>(queue_head_)];
      queue_head_ = (queue_head_ + 1) % kQueueSize;
      --queue_count_;
      const int key = code & 0x7F;
      // The shift keys and the keys with a lamp don't repeat.
      const bool repeats = key < 0x5A || (key > 0x60 && key < 0x70);
      if (code == key) {
        repeating_ = repeats ? key : -1;
        repeat_time_ = time + repeat_delay_ms_ * kMillisecond;
      } else if (key == repeating_) {
        repeating_ = -1;
      }
    } else if (repeating_ >= 0 && time >= repeat_time_) {
      code = repeating_;
      repeat_time_ = time + repeat_period_ms_ * kMillisecond;
    }
  }
  // A code takes its time on the line; otherwise the keyboard looks again within a scan.
  next_event_ = time + (code >= 0 ? kKeyboardByte : kMillisecond);
  return code;
}

void Keyboard::command(std::uint8_t value, std::int64_t time) {
  if ((value & 0x80) != 0) {
    lamps_ = value & 0x7F;
  } else if ((value & 0xF8) == 0x40) {
    mouse_control_ = (value & 1) != 0;
  } else if ((value & 0xF8) == 0x48) {
    enabled_ = (value & 1) != 0;
  } else if ((value & 0xF0) == 0x60) {
    repeat_delay_ms_ = 200 + 100 * (value & 15);
  } else if ((value & 0xF0) == 0x70) {
    repeat_period_ms_ = 30 + 5 * (value & 15) * (value & 15);
  }
  next_event_ = std::max(next_event_, time);
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result{{"Mouse Left", "Mouse Left"}, {"Mouse Right", "Mouse Right"}};
  for (const Key& key : kKeys) {
    if (key.host[0] != 0) {
      result[control_name(key)] = key.host;
    }
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows(6);
  for (const Key& key : kKeys) {
    emu::KeyCap cap;
    cap.width = key.width;
    if (key.code != 0) {
      const std::string name = key.name;
      cap.control = control_name(key);
      cap.label = legend(name);
      cap.sticky = key.code == 0x70 || key.code == 0x71;
      cap.modifier = key.row == 0 || key.code >= 0x36 || name == "ESC" || name == "BS" || name == "TAB" ||
                     name == "RETURN";
    }
    rows[static_cast<std::size_t>(key.row)].keys.push_back(std::move(cap));
  }
  return rows;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> result;
  for (std::size_t lamp = 0; lamp < std::size(kLampKeys); ++lamp) {
    if ((lamps_ >> lamp & 1) != 0) {
      continue;
    }
    for (const Key& key : kKeys) {
      if (key.code == kLampKeys[lamp]) {
        result.push_back(control_name(key));
      }
    }
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_count", queue_count_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("next_event", next_event_);
    archive.sync("repeat_delay", repeat_delay_ms_);
    archive.sync("repeat_period", repeat_period_ms_);
    archive.sync("lamps", lamps_);
    archive.sync("enabled", enabled_);
    archive.sync("mouse_control", mouse_control_);
  });
}

// ---- the mouse ----

Mouse::Mouse(emu::ControllerDefinition& controller)
    : buttons_{controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Right", "Mouse")},
      axes_{controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
            controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")} {}

void Mouse::reset() {
  packet_left_ = 0;
  x_ = 0;
  y_ = 0;
  control_ = true;
  next_event_ = INT64_MAX;
}

void Mouse::update(const emu::InputFrame& input) {
  pressed_ = static_cast<std::uint8_t>((input.pressed(buttons_[0]) ? 1 : 0) | (input.pressed(buttons_[1]) ? 2 : 0));
  x_ = std::clamp(x_ + input.axis(axes_[0]), -1024, 1024);
  y_ = std::clamp(y_ + input.axis(axes_[1]), -1024, 1024);
}

void Mouse::set_control(bool high, std::int64_t time) {
  const bool falling = control_ && !high;
  control_ = high;
  if (!falling || packet_left_ != 0) {
    return;
  }
  std::uint8_t status = pressed_;
  const auto axis = [&](int& moved, int overflow, int underflow) {
    if (moved > 127) {
      status |= static_cast<std::uint8_t>(overflow);
    } else if (moved < -128) {
      status |= static_cast<std::uint8_t>(underflow);
    }
    const int sent = std::clamp(moved, -128, 127);
    moved = 0;
    return static_cast<std::uint8_t>(sent);
  };
  packet_[1] = axis(x_, 0x10, 0x20);
  packet_[2] = axis(y_, 0x40, 0x80);
  packet_[0] = status;
  packet_left_ = 3;
  next_event_ = time + kMouseByte;
}

int Mouse::send(std::int64_t time) {
  if (packet_left_ == 0 || time < next_event_) {
    return -1;
  }
  const int value = packet_[static_cast<std::size_t>(3 - packet_left_)];
  --packet_left_;
  next_event_ = packet_left_ != 0 ? next_event_ + kMouseByte : INT64_MAX;
  return value;
}

void Mouse::sync_state(emu::StateArchive& archive) {
  archive.section("mouse", 1, [&] {
    archive.sync_array("packet", std::span(packet_));
    archive.sync("packet_left", packet_left_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("pressed", pressed_);
    archive.sync("control", control_);
    archive.sync("next_event", next_event_);
  });
}

} // namespace vitrine::cores::x68000
