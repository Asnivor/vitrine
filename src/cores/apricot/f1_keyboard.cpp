// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apricot/f1_keyboard.h"

#include "cores/apricot/keyboard.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::apricot {
namespace {

constexpr int kColumns = 8;
constexpr int kRows = 12;
constexpr int kNoKey = 0x61;

// The matrix, with the keys numbered from 1 as the Apricot PC's keyboard sends them.
constexpr std::array<std::uint8_t, kColumns * kRows> kPlaces = {
    0x08, 0x56, 0x54, 0x52, 0x59, 0x5B, 0x5D, 0x4F, 0x4D, 0x4B, 0x49, 0x47, //
    0x04, 0x55, 0x53, 0x09, 0x60, 0x5E, 0x50, 0x4E, 0x4C, 0x4A, 0x48, 0x57, //
    0x03, 0x44, 0x42, 0x61, 0x3E, 0x5F, 0x40, 0x3C, 0x3A, 0x38, 0x36, 0x34, //
    0x01, 0x20, 0x1E, 0x61, 0x61, 0x1A, 0x1C, 0x18, 0x16, 0x14, 0x12, 0x10, //
    0x05, 0x21, 0x1F, 0x1D, 0x19, 0x61, 0x1B, 0x17, 0x15, 0x13, 0x11, 0x0F, //
    0x06, 0x33, 0x31, 0x2F, 0x61, 0x2D, 0x61, 0x2B, 0x29, 0x27, 0x25, 0x23, //
    0x02, 0x32, 0x30, 0x61, 0x2C, 0x61, 0x2E, 0x2A, 0x28, 0x26, 0x24, 0x22, //
    0x07, 0x45, 0x43, 0x41, 0x5C, 0x3F, 0x5A, 0x3D, 0x3B, 0x39, 0x37, 0x35};

constexpr int kShiftLeft = 0x46;
constexpr int kShiftRight = 0x51;
constexpr int kControl = 0x58;

// How each number of four bits is sent.
constexpr std::array<std::uint8_t, 16> kNibbles = {0x80, 0x07, 0x19, 0x9E, 0x2A, 0xAD, 0xB3, 0x34,
                                                   0xCB, 0x4C, 0x52, 0xD5, 0x61, 0xE6, 0xF8, 0x7F};

// In frames. The manual gives the two rates, 125 and 55 ms, but not how long the first repeat takes.
constexpr std::uint16_t kFirstRepeat = 25;
constexpr std::uint16_t kSlowRepeat = 6;
constexpr std::uint16_t kFastRepeat = 3;

int place_of(int key) {
  const auto found = std::ranges::find(kPlaces, static_cast<std::uint8_t>(key));
  if (key == kNoKey || found == kPlaces.end()) {
    return -1;
  }
  const auto index = static_cast<int>(found - kPlaces.begin());
  return (index / kRows) << 4 | index % kRows;
}

bool is_shift(int key) { return key == kShiftLeft || key == kShiftRight || key == kControl; }

// The PC's keys, less those that this keyboard hasn't got. The clock's keys and the one for
// the speed of the repeat have the places of three of them.
std::vector<MatrixRow> rows() {
  constexpr int kFunction2 = 0x0A;
  std::vector<MatrixRow> rows = keyboard_rows();
  for (MatrixRow& row : rows) {
    for (MatrixKey& key : row.keys) {
      const int code = key.line * 8 + key.bit;
      if (key.line >= 0 && !is_shift(code) && place_of(code) < 0) {
        const float width = key.width;
        key = MatrixKey{};
        key.width = width;
        if (code == kFunction2) {
          key = {"Key Time", "TIME DATE", "", "", -1, 0, "Right Alt + 8", width, MatrixKey::kAccent};
        } else if (code == kFunction2 + 1) {
          key = {"Key Set Time", "SET TIME", "", "", -1, 0, "Right Alt + 9", width, MatrixKey::kAccent};
        } else if (code == kFunction2 + 2) {
          key = {"Key Repeat Rate", "RPT RATE", "", "", -1, 0, "Right Alt + -", width, MatrixKey::kAccent};
        }
      }
    }
  }
  return rows;
}

} // namespace

F1Keyboard::F1Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), time_(matrix_.key_index("Key Time")),
      set_time_(matrix_.key_index("Key Set Time")), repeat_rate_(matrix_.key_index("Key Repeat Rate")) {}

std::map<std::string, std::string> F1Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

void F1Keyboard::power_on() {
  static_cast<void>(clock_.start("1985-01-02 09:00:00"));
  down_.fill(0);
  count_ = 0;
  held_ = 0;
  wait_ = 0;
  time_down_ = false;
  set_time_down_ = false;
  repeat_rate_down_ = false;
  fast_ = false;
  setting_ = false;
  digit_count_ = 0;
}

void F1Keyboard::sample(const emu::InputFrame& input) {
  constexpr int kShifted = 1;
  constexpr int kControlled = 2;
  constexpr int kRepeated = 4;
  matrix_.sample(input);
  const auto held = [this](int key) { return (matrix_.line(static_cast<std::size_t>(key / 8)) >> key % 8 & 1) != 0; };
  const int shifts = (held(kShiftLeft) || held(kShiftRight) ? kShifted : 0) | (held(kControl) ? kControlled : 0);

  for (std::size_t line = 0; line < kLines; ++line) {
    const auto now = static_cast<std::uint8_t>(matrix_.line(line));
    const int pressed = now & ~down_[line];
    down_[line] = now;
    for (int bit = 0; bit < 8; ++bit) {
      const int key = static_cast<int>(line) * 8 + bit;
      const int place = place_of(key);
      if ((pressed >> bit & 1) != 0 && place >= 0) {
        press(key, shifts);
        held_ = static_cast<std::uint8_t>(key);
        wait_ = kFirstRepeat;
      }
    }
  }
  if (held_ != 0 && !held(held_)) {
    held_ = 0;
  }
  if (held_ != 0) {
    --wait_;
    if (wait_ == 0) {
      send(shifts | kRepeated, place_of(held_));
      wait_ = fast_ ? kFastRepeat : kSlowRepeat;
    }
  }

  const bool time = matrix_.pressed(time_);
  if (time && !time_down_) {
    send_time();
  }
  time_down_ = time;

  const bool setting = matrix_.pressed(set_time_);
  if (setting && !set_time_down_) {
    constexpr int kSetTime = 0x1C;
    send(shifts, kSetTime);
    setting_ = true;
    digit_count_ = 0;
  }
  set_time_down_ = setting;

  const bool rate = matrix_.pressed(repeat_rate_);
  if (rate && !repeat_rate_down_) {
    fast_ = !fast_;
  }
  repeat_rate_down_ = rate;
}

void F1Keyboard::press(int key, int shifts) {
  if (setting_) {
    set_time(key);
  }
  send(shifts, place_of(key));
}

// The keypad's ten digits, then any key to start the clock from them. Any other key before that leaves it as it was.
void F1Keyboard::set_time(int key) {
  constexpr std::array<int, 10> kKeypad = {0x5E, 0x54, 0x55, 0x56, 0x43, 0x44, 0x45, 0x31, 0x32, 0x33};
  const auto digit = std::ranges::find(kKeypad, key);
  if (digit_count_ < digits_.size() && digit != kKeypad.end()) {
    digits_[digit_count_] = static_cast<std::uint8_t>(digit - kKeypad.begin());
    ++digit_count_;
    return;
  }
  setting_ = false;
  if (digit_count_ < digits_.size()) {
    return;
  }
  constexpr std::array<std::uint8_t, 10> kRegisters = {5, 4, 3, 2, 8, 7, 10, 9, 12, 11}; // tens before units
  constexpr std::uint8_t kSeconds = 0;
  constexpr std::uint8_t kTensOfSeconds = 1;
  constexpr std::uint8_t kTensOfHours = 5;
  constexpr std::uint8_t kTensOfDays = 8;
  constexpr int kCounts24 = 8;
  const int year = digits_[8] * 10 + digits_[9];
  const int leap_years = (4 - year % 4) % 4 << 2; // which the clock is told beside the tens of days
  for (std::size_t index = 0; index < digits_.size(); ++index) {
    const std::uint8_t reg = kRegisters[index];
    const int flags = reg == kTensOfHours ? kCounts24 : reg == kTensOfDays ? leap_years : 0;
    clock_.write_address(reg);
    clock_.write(static_cast<std::uint8_t>(digits_[index] | flags));
  }
  for (const std::uint8_t reg : {kSeconds, kTensOfSeconds}) {
    clock_.write_address(reg);
    clock_.write(0);
  }
}

// Fifteen numbers after a header, each with its place: a zero, hours, minutes, seconds, day, month, year and two more.
void F1Keyboard::send_time() {
  constexpr int kHeader = 0x13;
  constexpr int kTimeDigit = 4;
  constexpr int kTensOfHours = 5;
  constexpr int kTensOfDays = 8;
  constexpr std::array<int, 12> kDigits = {5, 4, 3, 2, 1, 0, 8, 7, 10, 9, 12, 11}; // the clock's registers
  send(0, kHeader);
  for (int place = 1; place <= 15; ++place) {
    int digit = 0;
    if (place >= 2 && place <= 13) {
      const int reg = kDigits[static_cast<std::size_t>(place - 2)];
      clock_.write_address(static_cast<std::uint8_t>(reg));
      digit = clock_.read();
      if (reg == kTensOfHours || reg == kTensOfDays) {
        digit &= 3; // the rest says that it counts 24, and which years are leap ones
      }
    }
    send(kTimeDigit, digit << 4 | place);
  }
}

void F1Keyboard::send(int shifts, int code) {
  if (count_ + 3 > static_cast<int>(kQueue)) {
    return;
  }
  for (const int number : {shifts, code & 15, code >> 4 & 15}) {
    queue_[(first_ + std::size_t{count_}) % kQueue] = kNibbles[static_cast<std::size_t>(number)];
    ++count_;
  }
}

std::uint8_t F1Keyboard::take() {
  const std::uint8_t value = queue_[first_];
  first_ = static_cast<std::uint8_t>((first_ + 1) % kQueue);
  --count_;
  return value;
}

void F1Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("count", count_);
    archive.sync("held", held_);
    archive.sync("wait", wait_);
    archive.sync("time_down", time_down_);
    archive.sync("set_time_down", set_time_down_);
    archive.sync("repeat_rate_down", repeat_rate_down_);
    archive.sync("fast", fast_);
    archive.sync("setting", setting_);
    archive.sync("digit_count", digit_count_);
    archive.sync_array("digits", std::span(digits_));
    clock_.sync_state(archive);
  });
}

} // namespace vitrine::cores::apricot
