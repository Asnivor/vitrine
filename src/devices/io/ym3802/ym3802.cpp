// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ym3802/ym3802.h"

#include <algorithm>
#include <bit>
#include <span>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr std::int64_t kClkm = 1'000'000;
constexpr std::int64_t kClkf = 614'400;
// A receiver takes 300 ms of silence for a broken cable, so the active sensing message has to come sooner.
constexpr std::int64_t kIdlePerSecond = 4;
constexpr std::size_t kSentRoom = 4096;
constexpr int kCounterLimit = 0x7FFF;

// The real-time messages, F8 + n.
constexpr int kClockMessage = 0;
constexpr int kStart = 2;
constexpr int kContinue = 3;
constexpr int kStop = 4;

} // namespace

template <std::size_t Size>
std::uint8_t Ym3802::Fifo<Size>::pop() {
  const std::uint8_t first = bytes[0];
  if (count > 0) {
    std::copy(bytes.begin() + 1, bytes.end(), bytes.begin());
    --count;
  }
  return first;
}

Ym3802::Ym3802(std::int64_t clock_hz) : clock_hz_(clock_hz) { sent_.reserve(kSentRoom); }

void Ym3802::reset(std::int64_t clock) {
  auto sent = std::move(sent_);
  *this = Ym3802(clock_hz_);
  sent_ = std::move(sent);
  clock_ = clock;
}

std::int64_t Ym3802::timer_unit() const { return clock_hz_ * (full_rate_clkm_ ? 8 : 4) / kClkm; }

std::int64_t Ym3802::next_step() const {
  return clock_period_ == 0 ? INT64_MAX : clock_start_ + clock_period_ * (clock_step_ + 1) / clock_steps_;
}

std::int64_t Ym3802::next_event() const { return least(byte_end_, idle_at_, general_at_, next_step()); }

void Ym3802::run_to(std::int64_t clock) {
  while (next_event() <= clock) {
    clock_ = next_event();
    if (byte_end_ <= clock_) {
      finish_byte();
    }
    if (idle_at_ <= clock_) {
      idle_ = true;
      idle_at_ = INT64_MAX;
      if ((real_time_ & 0x20) != 0) {
        transmit_real_time_.push(0xFE);
        start_byte();
      }
    }
    if (general_at_ <= clock_) {
      raise(kGeneral);
      general_at_ = general_load_ == 0 ? INT64_MAX : clock_ + general_load_ * timer_unit();
    }
    if (next_step() <= clock_) {
      clock_timer_step();
    }
  }
  clock_ = std::max(clock_, clock);
}

// ---- the transmitter ----

std::int64_t Ym3802::byte_length() const {
  const int parity = (mode_ & 0x10) == 0 ? 0 : (mode_ & 0x08) != 0 ? 4 : 1;
  const int bits = 1 + ((mode_ & 0x20) != 0 ? 7 : 8) + parity + ((mode_ & 0x02) != 0 ? 2 : 1);
  switch (rate_ >> 3 & 3) {
  case 0:
    return clock_hz_ * bits * 16 / kClkm;
  case 1:
    return clock_hz_ * bits * 32 / kClkm;
  case 2:
    return clock_hz_ * bits * 32 / kClkf;
  default:
    return clock_hz_ * bits * (std::int64_t{64} << (rate_ & 7)) / kClkf;
  }
}

void Ym3802::start_byte() {
  if (busy_ || !transmitting_) {
    return;
  }
  if (transmit_real_time_.count > 0) {
    shifting_ = transmit_real_time_.pop();
  } else if (transmit_.count > 0) {
    shifting_ = transmit_.pop();
    if (transmit_.count == 0) {
      raise(kTransmitted);
    }
  } else {
    return;
  }
  busy_ = true;
  idle_at_ = INT64_MAX;
  byte_end_ = clock_ + byte_length();
}

void Ym3802::finish_byte() {
  if (sent_.size() < kSentRoom) {
    sent_.push_back({clock_, shifting_});
  }
  busy_ = false;
  byte_end_ = INT64_MAX;
  idle_at_ = clock_ + clock_hz_ / kIdlePerSecond;
  start_byte();
}

// ---- the timers and counters ----

void Ym3802::load_clock_timer() {
  clock_start_ = clock_;
  clock_period_ = clock_load_ * timer_unit();
  clock_steps_ = interpolation_;
  clock_step_ = 0;
}

void Ym3802::clock_timer_step() {
  // The timer's clocks go into the FIFO for received messages, and from there to the counters unless the program is to
  // send them their clock itself.
  const bool timer_clocks = (real_time_ & 3) == 3;
  const bool to_counters = timer_clocks && (real_time_ & 4) == 0;
  if (to_counters) {
    count(1);
  }
  if (++clock_step_ < clock_steps_) {
    return;
  }
  load_clock_timer();
  if (timer_clocks) {
    receive_real_time_.push(0xF8);
    raise(kRealTime);
  }
  if (to_counters) {
    distribute_clock();
  }
}

// A MIDI clock, from the message distributor.
void Ym3802::distribute_clock() {
  if ((interrupt_mode_ & 8) != 0) {
    raise(kClick);
  }
  if (click_running_ && click_ > 0 && --click_ == 0) {
    click_ = click_load_;
    if ((interrupt_mode_ & 8) == 0) {
      raise(kClick);
    }
  }
  if ((real_time_ & 0x10) != 0) {
    transmit_real_time_.push(0xF8);
    start_byte();
  }
}

// Interpolated clocks, for the playback and recording counters.
void Ym3802::count(int clocks) {
  if (playback_running_) {
    playback_ = std::max(playback_ - clocks, -kCounterLimit);
    if (playback_ <= 0) {
      raise(kPlayback);
    }
  }
  if (recording_running_) {
    const int next = recording_ + clocks;
    recording_ = static_cast<std::uint8_t>(next);
    if (next > 0xFF) {
      raise(kRecording);
    }
  }
}

// A real-time message from the program: bits 7 to 3 say to what, bits 2 to 0 which.
void Ym3802::message(std::uint8_t value) {
  const int which = value & 7;
  if (which > 5) {
    return;
  }
  if ((value & 0x80) != 0) {
    transmit_real_time_.push(static_cast<std::uint8_t>(0xF8 + which));
    start_byte();
  }
  if (which == kClockMessage) {
    count(interpolation_);
    distribute_clock();
    return;
  }
  if (which < kStart || which > kStop) {
    return;
  }
  const bool running = which != kStop;
  if ((value & 0x20) != 0) {
    click_running_ = running;
    click_ = which == kStart ? click_load_ : click_;
  }
  if ((value & 0x10) != 0) {
    playback_running_ = running;
  }
  if ((value & 0x08) != 0) {
    recording_running_ = running;
    recording_ = which == kStart ? std::uint8_t{0} : recording_;
  }
}

// ---- the registers ----

std::uint8_t Ym3802::vector() const {
  // The lowest of the interrupts waiting goes first; 8 when there is none.
  const int source = pending_ == 0 ? 8 : std::countr_zero(pending_);
  return static_cast<std::uint8_t>(vector_base_ | source << 1);
}

std::uint8_t Ym3802::read(int reg, std::int64_t clock) {
  run_to(clock);
  if (reg == 0) {
    return vector();
  }
  if (reg == 2) {
    return pending_;
  }
  if (reg < 4) {
    return last_written_;
  }
  switch (group_ * 10 + reg) {
  case 16:
    return receive_real_time_.count > 0 ? receive_real_time_.bytes[0] : std::uint8_t{0};
  case 34: // the receiver's status: nothing there
  case 36:
  case 64:
    return 0;
  case 54:
    return static_cast<std::uint8_t>((transmit_.count == 0 ? 0x80 : 0) | (!transmit_.full() ? 0x40 : 0) |
                                     (idle_ ? 0x04 : 0) | (busy_ ? 0x01 : 0));
  case 74:
    return recording_;
  case 96:
    return 0xFF;
  default:
    return last_written_;
  }
}

void Ym3802::write(int reg, std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  if (reg == 1) {
    if ((value & 0x80) != 0) {
      reset(clock_);
    }
    held_in_reset_ = (value & 0x80) != 0;
    group_ = value & 15;
  } else if (!held_in_reset_) {
    if (reg == 3) {
      pending_ &= static_cast<std::uint8_t>(~value);
    } else if (reg >= 4) {
      write_group(group_ * 10 + reg, value);
    }
  }
  last_written_ = value;
}

void Ym3802::write_group(int reg, std::uint8_t value) {
  switch (reg) {
  case 4:
    vector_base_ = value & 0xE0;
    break;
  case 5:
    interrupt_mode_ = value;
    break;
  case 6:
    enabled_ = value;
    break;
  case 14:
    real_time_ = value;
    break;
  case 15:
    message(value);
    break;
  case 17:
    if ((value & 1) != 0) {
      (void)receive_real_time_.pop();
    }
    break;
  case 44:
    rate_ = value;
    break;
  case 45:
    mode_ = value;
    break;
  case 55:
    if ((value & 0x80) != 0) {
      transmit_.count = 0;
      transmit_real_time_.count = 0;
    }
    if ((value & 0x04) != 0) {
      idle_ = false;
    }
    transmitting_ = (value & 1) != 0;
    start_byte();
    break;
  case 56:
    transmit_.push(value);
    pending_ &= static_cast<std::uint8_t>(~kTransmitted);
    start_byte();
    break;
  case 66:
    full_rate_clkm_ = (value & 2) != 0;
    break;
  case 67:
    click_load_ = value & 0x7F;
    if ((value & 0x80) != 0) {
      click_ = click_load_;
    }
    break;
  case 75:
    interpolation_ = std::max(value & 15, 1);
    if ((value & 0x10) != 0) {
      playback_ = 0;
    }
    if ((value & 0x20) != 0) {
      playback_ = std::min(playback_ + playback_add_, kCounterLimit);
    }
    break;
  case 76:
    playback_add_ = (playback_add_ & 0x7F00) | value;
    break;
  case 77:
    playback_add_ = (playback_add_ & 0x00FF) | (value & 0x7F) << 8;
    break;
  case 84:
    general_load_ = (general_load_ & 0x3F00) | value;
    break;
  case 85:
    general_load_ = (general_load_ & 0x00FF) | (value & 0x3F) << 8;
    if ((value & 0x80) != 0 || general_at_ == INT64_MAX) {
      general_at_ = general_load_ == 0 ? INT64_MAX : clock_ + general_load_ * timer_unit();
    }
    break;
  case 86:
    clock_load_ = (clock_load_ & 0x3F00) | value;
    break;
  case 87:
    clock_load_ = (clock_load_ & 0x00FF) | (value & 0x3F) << 8;
    if ((value & 0x80) != 0 || clock_period_ == 0) {
      load_clock_timer();
    }
    break;
  default:
    break;
  }
}

void Ym3802::sync_state(emu::StateArchive& archive) {
  archive.section("YM3802", 1, [&] {
    const auto fifo = [&](auto& bytes) {
      archive.sync_array("fifo", std::span(bytes.bytes));
      archive.sync("fifo_count", bytes.count);
    };
    archive.sync("clock", clock_);
    archive.sync("group", group_);
    archive.sync("held_in_reset", held_in_reset_);
    archive.sync("last_written", last_written_);
    archive.sync("pending", pending_);
    archive.sync("enabled", enabled_);
    archive.sync("vector_base", vector_base_);
    archive.sync("interrupt_mode", interrupt_mode_);
    archive.sync("real_time", real_time_);
    fifo(transmit_);
    fifo(transmit_real_time_);
    fifo(receive_real_time_);
    archive.sync("rate", rate_);
    archive.sync("mode", mode_);
    archive.sync("transmitting", transmitting_);
    archive.sync("busy", busy_);
    archive.sync("idle", idle_);
    archive.sync("shifting", shifting_);
    archive.sync("byte_end", byte_end_);
    archive.sync("idle_at", idle_at_);
    archive.sync("full_rate_clkm", full_rate_clkm_);
    archive.sync("general_load", general_load_);
    archive.sync("general_at", general_at_);
    archive.sync("clock_load", clock_load_);
    archive.sync("clock_start", clock_start_);
    archive.sync("clock_period", clock_period_);
    archive.sync("clock_steps", clock_steps_);
    archive.sync("clock_step", clock_step_);
    archive.sync("interpolation", interpolation_);
    archive.sync("click_load", click_load_);
    archive.sync("click", click_);
    archive.sync("click_running", click_running_);
    archive.sync("playback_add", playback_add_);
    archive.sync("playback", playback_);
    archive.sync("playback_running", playback_running_);
    archive.sync("recording", recording_);
    archive.sync("recording_running", recording_running_);
  });
}

} // namespace vitrine::devices
