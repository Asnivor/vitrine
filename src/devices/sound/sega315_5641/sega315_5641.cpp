// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/sound/315-5641.cpp, copyright-holders Emmanuel Vadot

#include "devices/sound/sega315_5641/sega315_5641.h"

#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kEmpty = 0x80;
constexpr std::uint8_t kStart = 0x40;
constexpr std::uint8_t kRun = 0x08;
constexpr std::uint8_t kHalf = 0x20;

} // namespace

// Twice the clock is the same as half the time.
void Sega315_5641::set_clock(int ticks_per_second) { chip_.set_clock(ticks_per_second / 2); }

void Sega315_5641::reset() {
  chip_.reset();
  read_ = kMask;
  write_ = 0;
  control_ = 0;
  asks_ = false;
}

void Sega315_5641::run_to(int time, StereoSynth& synth) {
  while (time_ < time) {
    const int wait = chip_.ticks_to_event();
    time_ = wait > time - time_ ? time : time_ + wait;
    chip_.run_to(time_, synth);
    if (chip_.take_request()) {
      feed();
    }
    if (time_ == time) {
      break;
    }
  }
}

void Sega315_5641::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  chip_.end_frame(time, synth);
  time_ = 0;
}

// With nothing in the queue the chip reads the last byte again.
void Sega315_5641::feed() {
  const auto next = static_cast<std::uint8_t>((read_ + 1) & kMask);
  if (next == write_) {
    return;
  }
  chip_.write(queue_[next]);
  read_ = next;
  asks_ = asks_ || space() >= kHalf;
}

void Sega315_5641::write_data(std::uint8_t value) {
  queue_[write_] = value;
  write_ = static_cast<std::uint8_t>((write_ + 1) & kMask);
}

void Sega315_5641::write_control(std::uint8_t value) {
  const auto risen = static_cast<std::uint8_t>(value & ~control_);
  const auto fallen = static_cast<std::uint8_t>(control_ & ~value);
  control_ = value;
  if ((risen & kEmpty) != 0) {
    read_ = kMask;
    write_ = 0;
    asks_ = false;
  }
  if ((fallen & kRun) != 0) {
    chip_.reset();
  }
  if ((risen & kStart) != 0 && (value & kRun) != 0) {
    // What a uPD7759 reads before a message's sound: the last message's number, a byte that isn't used, an address.
    for (const std::uint8_t each : {std::uint8_t{0xFF}, std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{0}}) {
      write_data(each);
    }
    chip_.set_slave(false);
    chip_.set_slave(true);
  }
}

void Sega315_5641::sync_state(emu::StateArchive& archive) {
  archive.section("sega315_5641", 1, [&] {
    chip_.sync_state(archive);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("read", read_);
    archive.sync("write", write_);
    archive.sync("control", control_);
    archive.sync("asks", asks_);
    archive.sync("time", time_);
  });
}

} // namespace vitrine::devices
