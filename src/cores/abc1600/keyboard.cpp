// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abckb/abc99.cpp (BSD-3-Clause, Curt Coder), for the two processors' wiring and for
// which key is where in the matrix
// Modifications: written anew as a part of Vitrine's

#include "cores/abc1600/keyboard.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::cores::abc1600 {

namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

// the keys' processor's port 1
constexpr std::uint8_t kKeysSerial = 0x01;
constexpr std::uint8_t kKeyDown = 0x02;
constexpr std::uint8_t kToMouseT1 = 0x04;
constexpr std::uint8_t kSpeaker = 0x40; // low: the cone is out
// the mouse processor's port 2
constexpr std::uint8_t kKeysHearOff = 0x10;
constexpr std::uint8_t kKeysRun = 0x20;
constexpr std::uint8_t kMouseSerial = 0x40;
constexpr std::uint8_t kToKeysT1 = 0x80;

// A character is a start bit, eight bits and a stop bit, each of sixteen clocks.
constexpr int kClocksPerBit = 16;
constexpr int kStopBit = 9;
constexpr std::uint16_t kStopMask = 1U << kStopBit;

// the cursor keys' line
constexpr std::uint32_t kUp = 0x01;
constexpr std::uint32_t kDown = 0x02;
constexpr std::uint32_t kLeft = 0x04;
constexpr std::uint32_t kRight = 0x08;
constexpr int kCursor = 16;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

// The keys as they lie: fifteen function keys over the typing keys in the Swedish layout, the editing and cursor keys
// beside them and the calculator's pad at the right. The function keys are on Alt and a digit on the PC's keyboard,
// whose own function keys are Vitrine's.
const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key PF1", "PF1", "", "", 10, 6, "Alt+1", 1.0f, kModifier},
        {"Key PF2", "PF2", "", "", 11, 6, "Alt+2", 1.0f, kModifier},
        {"Key PF3", "PF3", "", "", 15, 6, "Alt+3", 1.0f, kModifier},
        {"Key PF4", "PF4", "", "", 14, 6, "Alt+4", 1.0f, kModifier},
        {"Key PF5", "PF5", "", "", 13, 6, "Alt+5", 1.0f, kModifier},
        {"Key PF6", "PF6", "", "", 13, 1, "Alt+6", 1.0f, kModifier},
        {"Key PF7", "PF7", "", "", 14, 1, "Alt+7", 1.0f, kModifier},
        {"Key PF8", "PF8", "", "", 15, 1, "Alt+8", 1.0f, kModifier},
        {"Key PF9", "PF9", "", "", 11, 1, "Alt+9", 1.0f, kModifier},
        {"Key PF10", "PF10", "", "", 10, 1, "Alt+0", 1.0f, kModifier},
        {"Key PF11", "PF11", "", "", 7, 1, "Alt+-", 1.0f, kModifier},
        {"Key PF12", "PF12", "", "", 5, 1, "Alt+=", 1.0f, kModifier},
        {"Key PF13", "PF13", "", "", 0, 1, "Alt+[", 1.0f, kModifier},
        {"Key PF14", "PF14", "", "", 6, 1, "Alt+]", 1.0f, kModifier},
        {"Key PF15", "PF15", "", "", 4, 1, "Alt+Backspace", 1.0f, kModifier},
        gap(0.5f),
        {"Key Help", "HELP", "", "", 3, 1, "Home", 1.0f, kModifier},
        {"Key Stop", "STOP", "", "", 8, 1, "End", 1.0f, kModifier},
        {"Key Print", "PRINT", "", "", 2, 1, "PageUp", 1.0f, kModifier}}},
      {{{"Key Esc", "ESC", "", "", 10, 7, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 11, 7, "1", 1.0f, kPlain},
        {"Key 2", "2", "\"", "", 15, 7, "2", 1.0f, kPlain},
        {"Key 3", "3", "#", "", 14, 7, "3", 1.0f, kPlain},
        {"Key 4", "4", "¤", "", 13, 7, "4", 1.0f, kPlain},
        {"Key 5", "5", "%", "", 12, 2, "5", 1.0f, kPlain},
        {"Key 6", "6", "&", "", 13, 2, "6", 1.0f, kPlain},
        {"Key 7", "7", "/", "", 14, 2, "7", 1.0f, kPlain},
        {"Key 8", "8", "(", "", 15, 2, "8", 1.0f, kPlain},
        {"Key 9", "9", ")", "", 11, 2, "9", 1.0f, kPlain},
        {"Key 0", "0", "=", "", 10, 2, "0", 1.0f, kPlain},
        {"Key +", "+", "?", "", 9, 2, "-", 1.0f, kPlain},
        {"Key É", "É", "", "", 7, 2, "=", 1.0f, kPlain},
        {"Key Backspace", "BS", "", "", 5, 2, "Backspace", 1.5f, kModifier},
        gap(0.5f),
        {"Key Ins", "INS", "", "", 6, 2, "Insert", 1.0f, kModifier},
        {"Key Del", "DEL", "", "", 4, 2, "Delete", 1.0f, kModifier},
        gap(0.5f),
        {"Keypad CE", "CE", "", "", 1, 2, "Numlock", 1.0f, kModifier},
        {"Keypad 7", "7", "", "", 3, 2, "Keypad 7", 1.0f, kPlain},
        {"Keypad 8", "8", "", "", 8, 2, "Keypad 8", 1.0f, kPlain},
        {"Keypad 9", "9", "", "", 2, 2, "Keypad 9", 1.0f, kPlain}}},
      {{{"Key Tab", "→|", "", "", 0, 2, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 5, 6, "Q", 1.0f, kPlain},
        {"Key W", "W", "", "", 7, 6, "W", 1.0f, kPlain},
        {"Key E", "E", "", "", 9, 6, "E", 1.0f, kPlain},
        {"Key R", "R", "", "", 12, 3, "R", 1.0f, kPlain},
        {"Key T", "T", "", "", 13, 3, "T", 1.0f, kPlain},
        {"Key Y", "Y", "", "", 14, 3, "Y", 1.0f, kPlain},
        {"Key U", "U", "", "", 15, 3, "U", 1.0f, kPlain},
        {"Key I", "I", "", "", 11, 3, "I", 1.0f, kPlain},
        {"Key O", "O", "", "", 10, 3, "O", 1.0f, kPlain},
        {"Key P", "P", "", "", 9, 3, "P", 1.0f, kPlain},
        {"Key Å", "Å", "", "", 7, 3, "[", 1.0f, kPlain},
        {"Key Ü", "Ü", "", "", 5, 3, "]", 1.0f, kPlain},
        {"Key Return", "RETURN", "", "", 0, 3, "Return", 1.0f, kModifier},
        gap(1.0f),
        {"Key Up", "↑", "", "", kCursor, 0, "Up", 1.0f, kModifier},
        gap(1.0f),
        {"Keypad -", "-", "", "", 1, 3, "Keypad -", 1.0f, kPlain},
        {"Keypad 4", "4", "", "", 3, 3, "Keypad 4", 1.0f, kPlain},
        {"Keypad 5", "5", "", "", 8, 3, "Keypad 5", 1.0f, kPlain},
        {"Keypad 6", "6", "", "", 2, 3, "Keypad 6", 1.0f, kPlain}}},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", 6, 7, "CapsLock", 1.75f, kModifier},
        {"Key A", "A", "", "", 5, 7, "A", 1.0f, kPlain},
        {"Key S", "S", "", "", 7, 7, "S", 1.0f, kPlain},
        {"Key D", "D", "", "", 9, 7, "D", 1.0f, kPlain},
        {"Key F", "F", "", "", 12, 4, "F", 1.0f, kPlain},
        {"Key G", "G", "", "", 13, 4, "G", 1.0f, kPlain},
        {"Key H", "H", "", "", 14, 4, "H", 1.0f, kPlain},
        {"Key J", "J", "", "", 15, 4, "J", 1.0f, kPlain},
        {"Key K", "K", "", "", 11, 4, "K", 1.0f, kPlain},
        {"Key L", "L", "", "", 10, 4, "L", 1.0f, kPlain},
        {"Key Ö", "Ö", "", "", 9, 4, ";", 1.0f, kPlain},
        {"Key Ä", "Ä", "", "", 7, 4, "'", 1.0f, kPlain},
        {"Key '", "'", "*", "", 5, 4, "\\", 1.0f, kPlain},
        gap(1.25f),
        {"Key Left", "←", "", "", kCursor, 2, "Left", 1.0f, kModifier},
        gap(1.0f),
        {"Key Right", "→", "", "", kCursor, 3, "Right", 1.0f, kModifier},
        gap(1.0f),
        {"Keypad 1", "1", "", "", 3, 4, "Keypad 1", 1.0f, kPlain},
        {"Keypad 2", "2", "", "", 8, 4, "Keypad 2", 1.0f, kPlain},
        {"Keypad 3", "3", "", "", 2, 4, "Keypad 3", 1.0f, kPlain}}},
      {{{"Key Left Shift", "SHIFT", "", "", 2, 6, "Left Shift", 1.25f, kShift},
        {"Key <", "<", ">", "", 0, 6, "`", 1.0f, kPlain},
        {"Key Z", "Z", "", "", 3, 6, "Z", 1.0f, kPlain},
        {"Key X", "X", "", "", 4, 6, "X", 1.0f, kPlain},
        {"Key C", "C", "", "", 12, 5, "C", 1.0f, kPlain},
        {"Key V", "V", "", "", 13, 5, "V", 1.0f, kPlain},
        {"Key B", "B", "", "", 14, 5, "B", 1.0f, kPlain},
        {"Key N", "N", "", "", 15, 5, "N", 1.0f, kPlain},
        {"Key M", "M", "", "", 11, 5, "M", 1.0f, kPlain},
        {"Key ,", ",", ";", "", 10, 5, ",", 1.0f, kPlain},
        {"Key .", ".", ":", "", 9, 5, ".", 1.0f, kPlain},
        {"Key -", "-", "_", "", 7, 5, "/", 1.0f, kPlain},
        {"Key Right Shift", "SHIFT", "", "", 5, 5, "Right Shift", 1.5f, kShift},
        {"Key LF", "LF", "", "", 0, 5, "Keypad +", 1.0f, kModifier},
        gap(1.0f),
        {"Key Down", "↓", "", "", kCursor, 1, "Down", 1.0f, kModifier},
        gap(1.0f),
        {"Keypad Return", "RETURN", "", "", 1, 5, "Keypad Enter", 1.0f, kModifier},
        {"Keypad 0", "0", "", "", 3, 5, "Keypad 0", 2.0f, kPlain},
        {"Keypad .", ".", "", "", 2, 5, "Keypad .", 1.0f, kPlain}}},
      {{{"Key Ctrl", "CTRL", "", "", 6, 6, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        {"Key Alt", "ALT", "", "", 1, 1, "PageDown", 1.5f, kModifier},
        {"Key Space", "", "", "", 12, 7, "Space", 8.0f, kPlain},
        {"Key Back Tab", "|←", "", "", 8, 7, "Keypad /", 1.25f, kModifier},
        {"Key Forward", "→", "", "", 0, 7, "Keypad *", 1.25f, kModifier}},
       1.25f},
  };
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> keys_rom,
                   std::vector<std::uint8_t> mouse_rom, std::int64_t machine_hz)
    : keys_(controller, rows()), keys_rom_(std::move(keys_rom)), mouse_rom_(std::move(mouse_rom)),
      machine_hz_(machine_hz), keys_cpu_(KeysLink{this}, keys_rom_), mouse_cpu_(MouseLink{this}, mouse_rom_),
      mouse_left_(controller.add_button("Mouse Left", "Mouse")),
      mouse_middle_(controller.add_button("Mouse Middle", "Mouse")),
      mouse_right_(controller.add_button("Mouse Right", "Mouse")),
      mouse_x_(controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse")),
      mouse_y_(controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")) {}

void Keyboard::reset(std::int64_t clock) {
  origin_ = clock;
  cycles_ = 0;
  divider_ = 0;
  keys_wait_ = 0;
  line_ = 0;
  from_computer_ = true;
  key_down_ = false;
  speaker_ = false;
  clocks_ = 0;
  receive_clocks_ = -1;
  receive_shift_ = 0;
  first_ = 0;
  queued_ = 0;
  transmit_clocks_ = 0;
  transmit_shift_ = 0;
  keys_run_ = true;
  first_write_ = true;
  mouse_cpu_.reset(); // which puts its ports high: the keys' processor runs
  keys_cpu_.reset();
  key_down_ = false;
}

// The keys' processor's port 1. After its reset the port is all high, which is not a key held down.
void Keyboard::keys_port(std::uint8_t value) {
  from_keys_ = (value & kKeysSerial) != 0;
  to_mouse_t1_ = (value & kToMouseT1) != 0;
  speaker_ = (value & kSpeaker) == 0;
  if (!first_write_ || value != 0xFF) {
    key_down_ = (value & kKeyDown) != 0;
  }
  first_write_ = false;
}

void Keyboard::mouse_port(std::uint8_t value) {
  keys_hear_off_ = (value & kKeysHearOff) != 0;
  from_mouse_ = (value & kMouseSerial) != 0;
  to_keys_t1_ = (value & kToKeysT1) != 0;
  const bool run = (value & kKeysRun) != 0;
  if (run != keys_run_) {
    keys_run_ = run;
    if (!run) {
      keys_wait_ = 0;
      first_write_ = true;
      keys_cpu_.reset();
      key_down_ = false;
      speaker_ = false;
    }
  }
}

// The keys of the line that the processor chose, a high bit for one that is down. Each cursor key closes two contacts,
// on the lines 4 and 6: "up" one in each, "down" the other in each, "right" both of line 4 and "left" both of line 6.
std::uint8_t Keyboard::line_keys() const {
  auto keys = static_cast<std::uint8_t>(keys_.line(line_) & 0xFF);
  if (line_ == 4 || line_ == 6) {
    const std::uint32_t cursor = keys_.line(kCursorLine);
    const std::uint32_t side = line_ == 4 ? kRight : kLeft;
    std::uint8_t code = 0;
    if (cursor == kUp || cursor == (kUp | side)) {
      code = 1;
    } else if (cursor == kDown || cursor == (kDown | side)) {
      code = 2;
    } else if (cursor == side) {
      code = 3;
    }
    keys = static_cast<std::uint8_t>((keys & 0xCF) | (code << 4));
  }
  return keys;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  int up = kLeftButton | kMiddleButton | kRightButton;
  up &= input.pressed(mouse_left_) ? ~kLeftButton : ~0;
  up &= input.pressed(mouse_middle_) ? ~kMiddleButton : ~0;
  up &= input.pressed(mouse_right_) ? ~kRightButton : ~0;
  buttons_ = static_cast<std::uint8_t>(up);
  wheel_steps_[0] = std::clamp(wheel_steps_[0] + input.axis(mouse_x_), -kWheelLimit, kWheelLimit);
  wheel_steps_[1] = std::clamp(wheel_steps_[1] + input.axis(mouse_y_), -kWheelLimit, kWheelLimit);
}

// Port 1 of the mouse's processor: two contacts for left and right, two for down and up, and the buttons.
std::uint8_t Keyboard::mouse_lines() const {
  static constexpr std::array<std::uint8_t, 4> kFirst{0, 1, 1, 0}; // as a wheel turns forward
  static constexpr std::array<std::uint8_t, 4> kSecond{0, 0, 1, 1};
  const std::uint8_t across = wheel_phases_[0];
  const std::uint8_t down = wheel_phases_[1];
  return static_cast<std::uint8_t>(buttons_ | kFirst[across] | kSecond[across] << 1 | kSecond[down] << 2 |
                                   kFirst[down] << 3);
}

void Keyboard::turn_wheels() {
  for (std::size_t wheel = 0; wheel < wheel_steps_.size(); ++wheel) {
    if (wheel_steps_[wheel] != 0) {
      const int step = wheel_steps_[wheel] > 0 ? 1 : -1;
      wheel_steps_[wheel] -= step;
      wheel_phases_[wheel] = static_cast<std::uint8_t>((wheel_phases_[wheel] + step) & 3);
    }
  }
}

void Keyboard::run_to(std::int64_t clock) {
  const std::int64_t target = (clock - origin_) * kMouseCyclesHz / machine_hz_;
  while (cycles_ < target) {
    const int taken = mouse_cpu_.step();
    cycles_ += taken;
    wheel_wait_ += taken;
    if (wheel_wait_ >= kWheelCycles) {
      wheel_wait_ -= kWheelCycles;
      turn_wheels();
    }
    divider_ += taken;
    while (divider_ >= kKeysDivider) {
      divider_ -= kKeysDivider;
      if (keys_run_) {
        if (keys_wait_ <= 0) {
          keys_wait_ += keys_cpu_.step();
        }
        --keys_wait_;
      }
      serial_clock();
    }
  }
}

// One period of the clock that the DART has, a sixteenth of a bit: the computer's receiver looks at the line, and its
// transmitter moves its own.
void Keyboard::serial_clock() {
  ++clocks_;
  const bool line = from_keys_ && from_mouse_;
  if (receive_clocks_ < 0) {
    if (!line) {
      receive_clocks_ = 0;
      receive_shift_ = 0;
    }
  } else {
    ++receive_clocks_;
    if (receive_clocks_ % kClocksPerBit == kClocksPerBit / 2) {
      const int bit = receive_clocks_ / kClocksPerBit;
      if (line) {
        receive_shift_ = static_cast<std::uint16_t>(receive_shift_ | (1U << bit));
      }
      if (bit == 0 && line) {
        receive_clocks_ = -1; // no start bit after all
      } else if (bit == kStopBit) {
        receive_clocks_ = -1;
        if (line && queued_ < kQueueSize) {
          queue_[(first_ + queued_) % kQueueSize] = static_cast<std::uint8_t>((receive_shift_ >> 1) & 0xFF);
          ++queued_;
        }
      }
    }
  }

  if (transmit_shift_ != 0) {
    if (transmit_clocks_ == 0) {
      from_computer_ = (transmit_shift_ & 1) != 0;
      transmit_shift_ = static_cast<std::uint16_t>(transmit_shift_ >> 1);
    }
    transmit_clocks_ = (transmit_clocks_ + 1) % kClocksPerBit;
  }
}

std::optional<std::uint8_t> Keyboard::take() {
  if (queued_ == 0) {
    return std::nullopt;
  }
  const std::uint8_t value = queue_[first_];
  first_ = (first_ + 1) % kQueueSize;
  --queued_;
  return value;
}

int Keyboard::take_clocks() {
  const int clocks = clocks_;
  clocks_ = 0;
  return clocks;
}

void Keyboard::send(std::uint8_t character) {
  transmit_shift_ = static_cast<std::uint16_t>((character << 1) | kStopMask);
  transmit_clocks_ = 0;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("abc99", 2, [&] {
    archive.section("keys_cpu", 1, [&] { keys_cpu_.sync_state(archive); });
    archive.section("mouse_cpu", 1, [&] { mouse_cpu_.sync_state(archive); });
    archive.sync("origin", origin_);
    archive.sync("cycles", cycles_);
    archive.sync("divider", divider_);
    archive.sync("keys_wait", keys_wait_);
    archive.sync("keys_run", keys_run_);
    archive.sync("first_write", first_write_);
    archive.sync("line", line_);
    archive.sync("from_keys", from_keys_);
    archive.sync("from_mouse", from_mouse_);
    archive.sync("from_computer", from_computer_);
    archive.sync("keys_hear_off", keys_hear_off_);
    archive.sync("to_keys_t1", to_keys_t1_);
    archive.sync("to_mouse_t1", to_mouse_t1_);
    archive.sync("key_down", key_down_);
    archive.sync("speaker", speaker_);
    archive.sync("clocks", clocks_);
    archive.sync("receive_clocks", receive_clocks_);
    archive.sync("receive_shift", receive_shift_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("queued", queued_);
    archive.sync("transmit_clocks", transmit_clocks_);
    archive.sync("transmit_shift", transmit_shift_);
    if (archive.section_version() >= 2) {
      archive.sync("buttons", buttons_);
      archive.sync_array("wheel_steps", std::span(wheel_steps_));
      archive.sync_array("wheel_phases", std::span(wheel_phases_));
      archive.sync("wheel_wait", wheel_wait_);
    }
  });
}

} // namespace vitrine::cores::abc1600
