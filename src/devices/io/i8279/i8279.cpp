// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8279/i8279.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The commands, by their three high bits.
constexpr int kSetMode = 0;
constexpr int kSetDivider = 1;
constexpr int kReadKeyboard = 2;
constexpr int kReadDisplay = 3;
constexpr int kWriteDisplay = 4;
constexpr int kBlank = 5;
constexpr int kClear = 6;
constexpr int kEndInterrupt = 7;

constexpr std::uint8_t kStep = 0x10; // the address goes on by itself
constexpr std::uint8_t kModeAfterReset = 0x08;
constexpr int kLargestDivider = 31;

// At the 100 kHz that the divider is meant to leave, a scan of eight rows takes 5.1 ms.
constexpr int kClocksPerRow = 64;
constexpr std::uint8_t kSettled = 2; // scans

// The status.
constexpr std::uint8_t kFull = 0x08;
constexpr std::uint8_t kUnderrun = 0x10;
constexpr std::uint8_t kOverrun = 0x20;
constexpr std::uint8_t kSensorOrError = 0x40;

} // namespace

void I8279::reset() {
  mode_ = kModeAfterReset;
  divider_ = kLargestDivider;
  row_ = 0;
  reads_ = Reads::kKeyboard;
  display_address_ = 0;
  display_steps_ = false;
  sensor_steps_ = false;
  error_mode_ = false;
  blanking_ = 0;
  held_.fill(0);
  reported_ = kNoKey;
  clear_keys();
}

void I8279::clear_keys() {
  count_ = 0;
  overrun_ = false;
  underrun_ = false;
  error_ = false;
  sensor_change_ = false;
  sensor_address_ = 0;
}

void I8279::set_keys(std::span<const std::uint8_t, kRows> rows, bool shift, bool control) {
  std::ranges::copy(rows, rows_.begin());
  shift_ = shift;
  control_ = control;
}

void I8279::run_to(std::int64_t clock) {
  const std::int64_t row_time = std::int64_t{std::max(divider_, 2)} * kClocksPerRow;
  while (next_row_time_ <= clock) {
    scan_row();
    next_row_time_ += row_time;
  }
}

void I8279::scan_row() {
  if (sensors()) {
    if (fifo_[row_] != rows_[row_]) {
      fifo_[row_] = rows_[row_];
      sensor_change_ = true;
    }
  } else {
    for (std::size_t column = 0; column < 8; ++column) {
      auto& held = held_[row_ * 8 + column];
      const bool down = ((rows_[row_] >> column) & 1) != 0;
      held = down ? static_cast<std::uint8_t>(std::min(held + 1, kSettled + 1)) : std::uint8_t{0};
      if (many_keys() && held == kSettled) {
        enter(row_ * 8 + column);
      }
    }
  }
  row_ = (row_ + 1) % rows_scanned();
  if (row_ == 0 && !sensors() && !many_keys()) {
    end_scan();
  }
}

// One key at a time: another counts only once it is the only one down.
void I8279::end_scan() {
  const auto down = static_cast<std::size_t>(std::ranges::count_if(held_, [](std::uint8_t held) { return held > 0; }));
  if (reported_ != kNoKey && held_[static_cast<std::size_t>(reported_)] == 0) {
    reported_ = kNoKey;
  }
  if (down != 1 || reported_ != kNoKey) {
    return;
  }
  const auto key = std::ranges::find_if(held_, [](std::uint8_t held) { return held >= kSettled; });
  if (key != held_.end()) {
    reported_ = static_cast<int>(key - held_.begin());
    enter(static_cast<std::size_t>(reported_));
  }
}

void I8279::enter(std::size_t key) {
  if (many_keys() && error_mode_ &&
      std::ranges::count_if(held_, [](std::uint8_t held) { return held > 0 && held <= kSettled; }) > 1) {
    error_ = true;
  }
  if (count_ == static_cast<int>(kRows)) {
    overrun_ = true;
    return;
  }
  constexpr int kControl = 0x80;
  constexpr int kShift = 0x40;
  fifo_[static_cast<std::size_t>(count_++)] =
      static_cast<std::uint8_t>(key | (control_ ? kControl : 0u) | (shift_ ? kShift : 0u));
}

std::uint8_t I8279::read_data() {
  if (reads_ == Reads::kDisplay) {
    const std::uint8_t value = display_[display_address_];
    if (display_steps_) {
      display_address_ = (display_address_ + 1) % kDisplaySize;
    }
    return value;
  }
  if (sensors()) {
    const std::uint8_t value = fifo_[sensor_address_];
    if (sensor_steps_) {
      sensor_address_ = (sensor_address_ + 1) % kRows;
    } else {
      sensor_change_ = false;
    }
    return value;
  }
  const std::uint8_t value = fifo_[0];
  if (count_ == 0) {
    underrun_ = true;
    return value;
  }
  std::shift_left(fifo_.begin(), fifo_.end(), 1);
  --count_;
  return value;
}

std::uint8_t I8279::read_status() const {
  int status = (overrun_ ? kOverrun : 0) | (underrun_ ? kUnderrun : 0);
  if (sensors()) {
    const bool closed = std::ranges::any_of(fifo_, [](std::uint8_t row) { return row != 0; });
    return static_cast<std::uint8_t>(status | (closed ? kSensorOrError : 0));
  }
  status |= error_ ? kSensorOrError : 0;
  return static_cast<std::uint8_t>(status | (count_ == static_cast<int>(kRows) ? kFull : count_));
}

void I8279::write_data(std::uint8_t value) {
  // Each half has a line that keeps it as it was.
  constexpr std::uint8_t kKeepHigh = 0x08;
  constexpr std::uint8_t kKeepLow = 0x04;
  const int kept = ((blanking_ & kKeepHigh) != 0 ? 0xF0 : 0) | ((blanking_ & kKeepLow) != 0 ? 0x0F : 0);
  auto& digit = display_[display_address_];
  digit = static_cast<std::uint8_t>((digit & kept) | (value & ~kept));
  if (display_steps_) {
    display_address_ = (display_address_ + 1) % kDisplaySize;
  }
}

void I8279::write_command(std::uint8_t value) {
  switch (value >> 5) {
  case kSetMode:
    mode_ = value & 0x1F;
    row_ = 0;
    held_.fill(0);
    reported_ = kNoKey;
    break;
  case kSetDivider:
    divider_ = value & 0x1F;
    break;
  case kReadKeyboard:
    reads_ = Reads::kKeyboard;
    sensor_address_ = value & 0x07;
    sensor_steps_ = (value & kStep) != 0;
    break;
  case kReadDisplay:
    reads_ = Reads::kDisplay;
    [[fallthrough]];
  case kWriteDisplay:
    display_address_ = value & 0x0F;
    display_steps_ = (value & kStep) != 0;
    break;
  case kBlank:
    blanking_ = value & 0x0F;
    break;
  case kClear: {
    constexpr std::uint8_t kEverything = 0x01;
    constexpr std::uint8_t kKeyboard = 0x02;
    constexpr std::uint8_t kDisplay = 0x10;
    if ((value & (kDisplay | kEverything)) != 0) {
      const int code = (value >> 2) & 3;
      display_.fill(static_cast<std::uint8_t>(code < 2 ? 0x00 : code == 2 ? 0x20 : 0xFF));
    }
    if ((value & (kKeyboard | kEverything)) != 0) {
      clear_keys();
    }
    break;
  }
  case kEndInterrupt:
    sensor_change_ = false;
    error_ = false;
    error_mode_ = (value & kStep) != 0;
    break;
  default:
    break;
  }
}

std::uint8_t I8279::display(std::size_t digit) const {
  constexpr std::uint8_t kBlankHigh = 0x02;
  constexpr std::uint8_t kBlankLow = 0x01;
  const int hidden = ((blanking_ & kBlankHigh) != 0 ? 0xF0 : 0) | ((blanking_ & kBlankLow) != 0 ? 0x0F : 0);
  return static_cast<std::uint8_t>(display_[digit] & ~hidden);
}

void I8279::sync_state(emu::StateArchive& archive) {
  archive.section("i8279", 1, [&] {
    archive.sync_array("rows", std::span(rows_));
    archive.sync("shift", shift_);
    archive.sync("control", control_);
    archive.sync("mode", mode_);
    archive.sync("divider", divider_);
    archive.sync("next_row_time", next_row_time_);
    archive.sync("row", row_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("count", count_);
    archive.sync("overrun", overrun_);
    archive.sync("underrun", underrun_);
    archive.sync("error_mode", error_mode_);
    archive.sync("error", error_);
    archive.sync("sensor_change", sensor_change_);
    archive.sync("sensor_address", sensor_address_);
    archive.sync("sensor_steps", sensor_steps_);
    archive.sync_array("held", std::span(held_));
    archive.sync("reported", reported_);
    archive.sync("reads", reads_);
    archive.sync_array("display", std::span(display_));
    archive.sync("display_address", display_address_);
    archive.sync("display_steps", display_steps_);
    archive.sync("blanking", blanking_);
  });
}

} // namespace vitrine::devices
