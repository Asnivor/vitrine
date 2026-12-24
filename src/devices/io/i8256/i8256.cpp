// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8256/i8256.h"

#include <algorithm>
#include <bit>
#include <span>

namespace vitrine::devices {

void I8256::reset() {
  commands_.fill(0);
  mode_ = 0;
  port1_control_ = 0;
  port1_latch_ = 0xFF;
  port2_latch_ = 0xFF;
  timers_.fill(0);
  received_ = 0;
  buffer_ = 0;
  shifted_ = 0;
  soft_reset();
  next_count_ = now_ + clocks_per_count();
}

// Command 3's reset bit leaves the timers, the ports and the other commands alone.
void I8256::soft_reset() {
  enabled_ = 0;
  requested_ = 0;
  in_service_ = 0;
  status_ = kBufferEmpty | kTransmitterEmpty;
  sent_ = -1;
  sent_at_ = kNever;
}

// ---- time ----

// From the CLK pin to the chip's own 1.024 MHz.
int I8256::prescaler() const {
  constexpr std::array<int, 4> kDivisors{5, 3, 2, 1};
  return kDivisors[static_cast<std::size_t>(commands_[1] >> 4 & 3)];
}

std::int64_t I8256::clocks_per_count() const {
  constexpr int k16Kilohertz = 64;
  constexpr int k1Kilohertz = 1024;
  return std::int64_t{prescaler()} * ((commands_[0] & kFastTimers) != 0 ? k1Kilohertz : k16Kilohertz);
}

std::int64_t I8256::clocks_per_bit() const {
  constexpr std::int64_t kInternalHz = 1'024'000;
  constexpr std::array<int, 16> kRates{0, 0, 0, 19200, 9600, 4800, 2400, 1200, 600, 300, 200, 150, 110, 100, 75, 50};
  const int rate = kRates[static_cast<std::size_t>(commands_[1] & 15)];
  return rate == 0 ? 0 : kInternalHz * prescaler() / rate;
}

std::int64_t I8256::clocks_per_character() const {
  // In quarters of a bit: 1, 1.5, 2 and 0.75 stop bits.
  constexpr std::array<int, 4> kStopQuarters{4, 6, 8, 3};
  constexpr int kParityEnable = 0x80;
  const int data = 8 - (commands_[0] >> 6);
  const int bits = 1 + data + ((commands_[1] & kParityEnable) != 0 ? 1 : 0);
  return clocks_per_bit() * (bits * 4 + kStopQuarters[static_cast<std::size_t>(commands_[0] >> 4 & 3)]) / 4;
}

bool I8256::counts_time(std::size_t timer) const {
  switch (timer) {
  case 1:
    return (mode_ & kCount2) == 0;
  case 2:
    return (mode_ & kCount3) == 0;
  case 3:
    return (mode_ & kCascade24) == 0;
  case 4:
    return (mode_ & kCascade35) == 0;
  default:
    return true;
  }
}

// One count down. A timer asks for an interrupt as it goes from 1 to 0, and goes on from 255. Of two that work as one
// of sixteen bits, timer 2 or 3 is the low half.
void I8256::count(std::size_t timer) {
  constexpr std::array<Level, kTimers> kLevels{kLevelTimer1, kLevelTimer2, kLevelTimer3, kLevelTimer4, kLevelTimer5};
  const bool low_half = (timer == 1 && (mode_ & kCascade24) != 0) || (timer == 2 && (mode_ & kCascade35) != 0);
  const std::uint8_t value = --timers_[timer];
  if (!low_half) {
    if (value == 0) {
      request(kLevels[timer]);
    }
    return;
  }
  const std::size_t high = timer + 2;
  if (value == 0xFF) {
    --timers_[high];
  }
  if (value == 0 && timers_[high] == 0) {
    request(timer == 1 ? kLevelTimer4 : kLevelTimer3);
  }
}

void I8256::run_to(std::int64_t now) {
  while (std::min(next_count_, sent_at_) <= now) {
    if (sent_at_ <= next_count_) {
      now_ = sent_at_;
      sent_at_ = kNever;
      sent_ = shifted_;
      status_ |= kTransmitterEmpty;
      if ((status_ & kBufferEmpty) == 0) {
        begin_sending();
      }
      continue;
    }
    now_ = next_count_;
    next_count_ += clocks_per_count();
    for (std::size_t timer = 0; timer < kTimers; ++timer) {
      if (counts_time(timer)) {
        count(timer);
      }
    }
  }
  now_ = std::max(now_, now);
}

std::int64_t I8256::next_event() const {
  constexpr std::array<std::uint8_t, kTimers> kLevelBits{1 << kLevelTimer1, 1 << kLevelTimer2, 1 << kLevelTimer3,
                                                         1 << kLevelTimer4, 1 << kLevelTimer5};
  std::int64_t next = sent_at_;
  for (std::size_t timer = 0; timer < kTimers; ++timer) {
    if ((enabled_ & kLevelBits[timer]) != 0 && counts_time(timer)) {
      const std::int64_t counts = timers_[timer] == 0 ? 256 : timers_[timer];
      next = std::min(next, next_count_ + (counts - 1) * clocks_per_count());
    }
  }
  if ((mode_ & (kCascade24 | kCascade35)) != 0) {
    next = std::min(next, next_count_); // rare enough to follow one by one
  }
  return next;
}

// ---- interrupts ----

void I8256::request(Level level) {
  if (level == kLevelTimer2 && (commands_[0] & kPinInterrupt) != 0) {
    return; // the pin has the level
  }
  requested_ = static_cast<std::uint8_t>(requested_ | (enabled_ & 1 << level));
}

int I8256::next_level() const {
  const unsigned waiting = requested_ & enabled_;
  if (waiting == 0) {
    return -1;
  }
  const int level = std::countr_zero(waiting);
  const bool held = (commands_[2] & kNested) != 0 && in_service_ != 0 &&
                    level >= std::countr_zero(static_cast<unsigned>(in_service_));
  return held ? -1 : level;
}

std::uint8_t I8256::acknowledge() {
  constexpr int kFirstVector = 0x40;
  constexpr int kRestart = 0xC7; // an 8085's instruction
  const int level = std::max(next_level(), 0);
  requested_ = static_cast<std::uint8_t>(requested_ & ~(1 << level));
  if ((commands_[2] & kNested) != 0) {
    in_service_ = static_cast<std::uint8_t>(in_service_ | 1 << level);
  }
  return static_cast<std::uint8_t>((commands_[0] & k8086) != 0 ? kFirstVector + level : kRestart | level << 3);
}

void I8256::set_external_interrupt(bool level) {
  if (level && !external_) {
    request(kLevelExternal);
  }
  external_ = level;
}

// ---- the ports ----

void I8256::set_port1_input(std::uint8_t pins) {
  const int before = port1_pins();
  port1_input_ = pins;
  const int risen = port1_pins() & ~before;
  if ((risen & 0x04) != 0 && (mode_ & kCount2) != 0) {
    count(1);
  }
  if ((risen & 0x08) != 0 && (mode_ & kCount3) != 0) {
    count(2);
  }
  if ((risen & 0x80) != 0 && (commands_[0] & kPinInterrupt) != 0) {
    requested_ = static_cast<std::uint8_t>(requested_ | (enabled_ & 1 << kLevelTimer2));
  }
}

void I8256::receive(std::uint8_t value) {
  if ((commands_[2] & kReceive) == 0) {
    return;
  }
  if ((status_ & kHasReceived) != 0) {
    status_ |= kOverrun;
  }
  received_ = value;
  status_ |= kHasReceived;
  request(kLevelReceived);
}

int I8256::take_sent() {
  const int value = sent_;
  sent_ = -1;
  return value;
}

void I8256::begin_sending() {
  if (clocks_per_bit() == 0) {
    return; // no clock on the pin
  }
  shifted_ = buffer_;
  status_ = static_cast<std::uint8_t>((status_ | kBufferEmpty) & ~kTransmitterEmpty);
  sent_at_ = now_ + clocks_per_character();
  request(kLevelTransmitted);
}

// ---- registers ----

std::uint8_t I8256::read(int index) {
  switch (index & 15) {
  case kCommand1:
  case kCommand2:
    return commands_[static_cast<std::size_t>(index & 15)];
  case kCommand3:
    return static_cast<std::uint8_t>(commands_[2] & ~(kSet | kEndOfInterrupt | kReset));
  case kMode:
    return mode_;
  case kPort1Control:
    return port1_control_;
  case kInterruptEnable:
    return enabled_;
  case kInterruptAddress: { // for a CPU that asks instead of acknowledging
    const int level = std::max(next_level(), 0);
    static_cast<void>(acknowledge());
    return static_cast<std::uint8_t>(level << 2);
  }
  case kData:
    status_ = static_cast<std::uint8_t>(status_ & ~kHasReceived);
    return received_;
  case kPort1:
    return port1_pins();
  case kPort2: {
    constexpr int kDirections = 0x07;
    const int directions = mode_ & kDirections; // the halves: 0 both in, 1 the low one out, 2 the high one, 3 both
    const int outputs = ((directions & 1) != 0 ? 0x0F : 0) | ((directions & 2) != 0 ? 0xF0 : 0);
    return static_cast<std::uint8_t>((port2_latch_ & outputs) | (port2_input_ & ~outputs));
  }
  case kStatus: {
    constexpr int kInterruptPending = 0x80;
    constexpr int kErrors = 0x07;
    const int value = status_ | (interrupt() ? kInterruptPending : 0);
    status_ = static_cast<std::uint8_t>(status_ & ~kErrors);
    return static_cast<std::uint8_t>(value);
  }
  default:
    return timers_[static_cast<std::size_t>((index & 15) - kTimer1)];
  }
}

void I8256::write(int index, std::uint8_t value) {
  switch (index & 15) {
  case kCommand1:
  case kCommand2:
    commands_[static_cast<std::size_t>(index & 15)] = value;
    next_count_ = std::min(next_count_, now_ + clocks_per_count());
    break;
  case kCommand3: {
    const int bits = value & ~(kSet | kEndOfInterrupt | kReset);
    if ((value & kSet) == 0) {
      commands_[2] = static_cast<std::uint8_t>(commands_[2] & ~bits);
      break;
    }
    commands_[2] = static_cast<std::uint8_t>(commands_[2] | bits);
    if ((value & kEndOfInterrupt) != 0) {
      in_service_ = static_cast<std::uint8_t>(in_service_ & (in_service_ - 1));
    }
    if ((value & kReset) != 0) {
      soft_reset();
    }
    break;
  }
  case kMode:
    mode_ = value;
    break;
  case kPort1Control:
    port1_control_ = value;
    break;
  case kInterruptEnable: {
    const int added = value & ~enabled_;
    enabled_ = static_cast<std::uint8_t>(enabled_ | value);
    if ((added & 1 << kLevelTransmitted) != 0 && (status_ & kBufferEmpty) != 0) {
      request(kLevelTransmitted);
    }
    break;
  }
  case kInterruptAddress:
    enabled_ = static_cast<std::uint8_t>(enabled_ & ~value);
    requested_ = static_cast<std::uint8_t>(requested_ & ~value);
    break;
  case kData:
    buffer_ = value;
    status_ = static_cast<std::uint8_t>(status_ & ~kBufferEmpty);
    if ((status_ & kTransmitterEmpty) != 0) {
      begin_sending();
    }
    break;
  case kPort1:
    port1_latch_ = value;
    break;
  case kPort2:
    port2_latch_ = value;
    break;
  case kStatus:
    break; // when a received bit is sampled: nothing that could be seen here
  default:
    timers_[static_cast<std::size_t>((index & 15) - kTimer1)] = value;
    break;
  }
}

void I8256::sync_state(emu::StateArchive& archive) {
  archive.section("i8256", 1, [&] {
    archive.sync_array("commands", std::span(commands_));
    archive.sync("mode", mode_);
    archive.sync("port1_control", port1_control_);
    archive.sync("port1_latch", port1_latch_);
    archive.sync("port1_input", port1_input_);
    archive.sync("port2_latch", port2_latch_);
    archive.sync("port2_input", port2_input_);
    archive.sync_array("timers", std::span(timers_));
    archive.sync("enabled", enabled_);
    archive.sync("requested", requested_);
    archive.sync("in_service", in_service_);
    archive.sync("external", external_);
    archive.sync("status", status_);
    archive.sync("received", received_);
    archive.sync("buffer", buffer_);
    archive.sync("shifted", shifted_);
    archive.sync("sent", sent_);
    archive.sync("now", now_);
    archive.sync("next_count", next_count_);
    archive.sync("sent_at", sent_at_);
  });
}

} // namespace vitrine::devices
