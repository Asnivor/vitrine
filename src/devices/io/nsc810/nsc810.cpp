// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/nsc810/nsc810.h"

#include <span>

namespace vitrine::devices {
namespace {

enum Register : int {
  kPort = 0x00, // three of each
  kDirection = 0x04,
  kPortMode = 0x07,
  kClearBits = 0x08,
  kSetBits = 0x0C,
  kTimer0Low = 0x10,
  kTimer0High = 0x11,
  kTimer1Low = 0x12,
  kTimer1High = 0x13,
  kTimer0Stop = 0x14,
  kTimer0Start = 0x15,
  kTimer1Stop = 0x16,
  kTimer1Start = 0x17,
  kTimer0Mode = 0x18,
  kTimer1Mode = 0x19,
};

} // namespace

int Nsc810::Timer::prescale() const {
  constexpr std::uint8_t kBy64 = 0x10; // timer 0's only: timer 1's mode never keeps the bit
  constexpr std::uint8_t kBy2 = 0x08;
  if ((mode & kBy64) != 0) {
    return 64;
  }
  return (mode & kBy2) != 0 ? 2 : 1;
}

std::uint16_t Nsc810::Timer::count() const {
  const int step = prescale();
  return static_cast<std::uint16_t>((left + step - 1) / step);
}

void Nsc810::Timer::start() {
  if (kind() == kStopped || kind() == kStoppedToo) {
    return;
  }
  if (fresh || kind() == kOneShot) {
    left = period();
    fresh = false;
  }
  running = kind() != kOneShot; // which waits for its gate
  output = false;
}

// The count stays where it is, and the next start goes on from there: only a count's end loads the modulus again
// ("Timer Modes" in National's handbook; the Hunter 2 stops timer 1 around each short sleep, and never saw its end
// otherwise). The output goes off.
void Nsc810::Timer::stop() {
  running = false;
  output = false;
}

void Nsc810::Timer::set_modulus(std::uint16_t value) {
  modulus = value;
  fresh = true;
}

bool Nsc810::Timer::finish() {
  left += period();
  const bool before = output;
  switch (kind()) {
  case kOneShot:
    running = false;
    output = true;
    break;
  case kSquareWave:
    output = !output;
    break;
  case kPulses:
    output = false; // the pulse is over before anybody looks
    return true;
  default:
    output = true;
    break;
  }
  return output && !before;
}

void Nsc810::reset() {
  latches_.fill(0);
  directions_.fill(0);
  port_mode_ = 0;
  timers_.fill({});
}

std::uint8_t Nsc810::read(int index, std::uint8_t pins) {
  switch (index & 0x1F) {
  case kPort:
  case kPort + 1:
  case kPort + 2: {
    const auto at = static_cast<std::size_t>(index & 0x1F);
    return static_cast<std::uint8_t>((latches_[at] & directions_[at]) | (pins & ~directions_[at]));
  }
  case kTimer0Low:
  case kTimer0High:
  case kTimer1Low:
  case kTimer1High: {
    Timer& timer = timers_[static_cast<std::size_t>((index >> 1) & 1)];
    if (timer.kind() == kEventCounter || timer.kind() == kStopwatch || timer.kind() == kResettingTimer) {
      timer.output = false; // it has been seen
    }
    const std::uint16_t count = timer.count();
    return static_cast<std::uint8_t>((index & 1) != 0 ? count >> 8 : count);
  }
  case kTimer0Mode: return timers_[0].mode;
  case kTimer1Mode: return timers_[1].mode;
  default: return 0xFF;
  }
}

void Nsc810::write(int index, std::uint8_t value) {
  constexpr std::uint8_t kTimer1ModeBits = 0xEF;
  const int at = index & 0x1F;
  const auto port = static_cast<std::size_t>(at & 3);
  const auto timer = static_cast<std::size_t>((at >> 1) & 1);
  switch (at) {
  case kPort:
  case kPort + 1:
  case kPort + 2:
    latches_[port] = value;
    break;
  case kDirection:
  case kDirection + 1:
  case kDirection + 2:
    directions_[port] = value;
    break;
  case kPortMode:
    port_mode_ = value;
    break;
  case kClearBits:
  case kClearBits + 1:
  case kClearBits + 2:
    latches_[port] = static_cast<std::uint8_t>(latches_[port] & ~value);
    break;
  case kSetBits:
  case kSetBits + 1:
  case kSetBits + 2:
    latches_[port] = static_cast<std::uint8_t>(latches_[port] | value);
    break;
  case kTimer0Low:
  case kTimer1Low:
    timers_[timer].set_modulus(static_cast<std::uint16_t>((timers_[timer].modulus & 0xFF00) | value));
    break;
  case kTimer0High:
  case kTimer1High:
    timers_[timer].set_modulus(static_cast<std::uint16_t>((timers_[timer].modulus & 0x00FF) | (value << 8)));
    break;
  case kTimer0Stop:
  case kTimer1Stop:
    timers_[timer].stop();
    break;
  case kTimer0Start:
  case kTimer1Start:
    timers_[timer].start();
    break;
  case kTimer0Mode:
    timers_[0].mode = value;
    break;
  case kTimer1Mode:
    timers_[1].mode = static_cast<std::uint8_t>(value & kTimer1ModeBits);
    break;
  default:
    break;
  }
}

std::uint8_t Nsc810::port(int index) const {
  const auto at = static_cast<std::size_t>(index);
  return static_cast<std::uint8_t>(latches_[at] | ~directions_[at]);
}

int Nsc810::advance(int cycles) {
  int rose = 0;
  for (int index = 0; index < kTimers; ++index) {
    Timer& timer = timers_[static_cast<std::size_t>(index)];
    if (!timer.running) {
      continue;
    }
    timer.left -= cycles;
    while (timer.running && timer.left <= 0) {
      if (timer.finish()) {
        rose |= 1 << index;
      }
    }
  }
  return rose;
}

void Nsc810::set_gate(bool level) {
  Timer& timer = timers_[0];
  if (gate_ && !level && timer.kind() == kOneShot) {
    timer.left = timer.period();
    timer.output = false;
    timer.running = true;
  }
  gate_ = level;
}

void Nsc810::sync_state(emu::StateArchive& archive, const std::string& name) {
  constexpr std::int32_t kLongest = 0x10000 * 64;
  archive.section(name, 1, [&] {
    archive.sync_array("latches", std::span(latches_));
    archive.sync_array("directions", std::span(directions_));
    archive.sync("port_mode", port_mode_);
    archive.sync("gate", gate_);
    for (auto& timer : timers_) {
      archive.sync("mode", timer.mode);
      archive.sync("modulus", timer.modulus);
      archive.sync("left", timer.left);
      archive.sync("fresh", timer.fresh);
      archive.sync("running", timer.running);
      archive.sync("output", timer.output);
    }
    for (const auto& timer : timers_) {
      if (archive.is_reading() && (timer.left < 0 || timer.left > kLongest)) {
        throw emu::StateError("state: a timer's count is out of range");
      }
    }
  });
}

} // namespace vitrine::devices
