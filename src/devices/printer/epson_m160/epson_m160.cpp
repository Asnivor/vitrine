// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/epson_m160.cpp and epson_m160.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/printer/epson_m160/epson_m160.h"

namespace vitrine::devices {
namespace {

constexpr int kStepsPerLine = 252;
constexpr int kFeedStep = 200;

// Microseconds.
constexpr int kStepTime = 600;
constexpr int kEndDelay = 100;
constexpr int kEndWidth = 300;

constexpr std::int64_t kMicroseconds = 1'000'000;
constexpr std::size_t kRowsRoom = 64;

} // namespace

EpsonM160::EpsonM160(int clock_hz)
    : step_period_(std::int64_t{kStepTime} * clock_hz), end_delay_(std::int64_t{kEndDelay} * clock_hz),
      end_width_(std::int64_t{kEndWidth} * clock_hz) {
  rows_.reserve(kRowsRoom * kRowBytes);
}

void EpsonM160::power_on() {
  to_step_ = 0;
  to_end_ = 0;
  motor_ = false;
  brake_ = false;
  running_ = false;
  timing_ = false;
  line_end_ = false;
  heads_ = 0;
  step_ = 0;
  row_.fill(0);
  rows_.clear();
}

void EpsonM160::advance(int cycles) {
  const std::int64_t passed = cycles * kMicroseconds;
  if (to_end_ > 0) {
    to_end_ -= passed;
    if (to_end_ <= 0) {
      line_end_ = !line_end_;
      to_end_ = line_end_ ? to_end_ + end_width_ : 0;
    }
  }
  if (!running_) {
    return;
  }
  to_step_ -= passed;
  while (to_step_ <= 0) {
    to_step_ += step_period_;
    step();
  }
}

void EpsonM160::step() {
  step_ = (step_ + 1) % kStepsPerLine;
  if (step_ == kFeedStep) {
    feed();
  }
  if (step_ == kStepsPerLine - 1) {
    to_end_ = end_delay_;
  }
  timing_ = !timing_;
}

void EpsonM160::feed() {
  if (rows_.size() < kRowsRoom * kRowBytes) {
    rows_.insert(rows_.end(), row_.begin(), row_.end());
  }
  row_.fill(0);
}

void EpsonM160::set_motor(bool on) {
  motor_ = on;
  run_motor();
}

void EpsonM160::set_brake(bool on) {
  brake_ = on;
  run_motor();
}

void EpsonM160::run_motor() {
  const bool running = motor_ && !brake_;
  if (running && !running_) {
    to_step_ = step_period_;
  }
  running_ = running;
}

void EpsonM160::set_heads(std::uint8_t heads) {
  const int struck = heads & ~heads_;
  heads_ = heads;
  if (!running_) {
    return;
  }
  // The solenoids fire one after another, a step apart.
  for (int head = 0; head < kHeads; ++head) {
    const int dot = (step_ - head) / kHeads;
    if (((struck >> head) & 1) == 0 || step_ < head || dot >= kDotsPerHead) {
      continue;
    }
    const int column = head * kDotsPerHead + dot;
    auto& byte = row_[static_cast<std::size_t>(column / 8)];
    byte = static_cast<std::uint8_t>(byte | (0x80 >> (column % 8)));
  }
}

void EpsonM160::sync_state(emu::StateArchive& archive) {
  archive.section("epson_m160", 1, [&] {
    archive.sync("to_step", to_step_);
    archive.sync("to_end", to_end_);
    archive.sync("motor", motor_);
    archive.sync("brake", brake_);
    archive.sync("running", running_);
    archive.sync("timing", timing_);
    archive.sync("line_end", line_end_);
    archive.sync("heads", heads_);
    archive.sync("step", step_);
    archive.sync_array("row", std::span(row_));
  });
}

} // namespace vitrine::devices
