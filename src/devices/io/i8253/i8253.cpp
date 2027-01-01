// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8253/i8253.h"

#include <algorithm>
#include <climits>

namespace vitrine::devices {
namespace {
constexpr int kControl = 3;
constexpr int kSelectShift = 6;
constexpr int kAccessShift = 4;
constexpr int kModeShift = 1;
constexpr int kBcd = 1;
constexpr int kDecimalRange = 10000;
constexpr int kBinaryRange = 65536;

int from_packed(int packed) {
  int decimal = 0;
  for (int shift = 12; shift >= 0; shift -= 4) {
    decimal = decimal * 10 + ((packed >> shift) & 15);
  }
  return decimal;
}
} // namespace

int I8253::Counter::divisor() const {
  // Intel 8253, Programming the 8253. Zero selects the full count.
  if (mode_ == kSquare && reload_ == 1) {
    // Intel's least count for mode 3 is 2. From 1 the counter steps by two past zero, so it runs the full count: the
    // PC-98's Galaga stops the timer's interrupts that way.
    return bcd_ ? kDecimalRange : kBinaryRange;
  }
  if (!bcd_) {
    return reload_ == 0 ? kBinaryRange : reload_;
  }
  const int decimal = from_packed(reload_);
  return decimal == 0 ? kDecimalRange : decimal;
}

std::uint16_t I8253::Counter::visible() const {
  if (!bcd_) {
    return static_cast<std::uint16_t>(count_);
  }
  int packed = 0;
  int decimal = count_;
  for (int shift = 0; shift <= 12; shift += 4) {
    packed |= (decimal % 10) << shift;
    decimal /= 10;
  }
  return static_cast<std::uint16_t>(packed);
}

void I8253::Counter::latch_count() {
  // A second latch before the first is read changes nothing.
  if (!latched_) {
    latch_ = visible();
    latched_ = true;
  }
}

std::uint8_t I8253::Counter::status() const {
  return static_cast<std::uint8_t>((output_ ? 0x80 : 0) | (null_ ? 0x40 : 0) | (access_ << kAccessShift) |
                                   (mode_ << kModeShift) | (bcd_ ? 1 : 0));
}

// Intel 8254, Read-Back Command: 1 1 COUNT# STATUS# CNT2 CNT1 CNT0 0.
void I8253::read_back(std::uint8_t value) {
  for (int channel = 0; channel < 3; ++channel) {
    if (((value >> (channel + 1)) & 1) == 0) {
      continue;
    }
    auto& counter = counters_[channel];
    if ((value & 0x20) == 0) {
      counter.latch_count();
    }
    if ((value & 0x10) == 0 && !counter.status_latched_) {
      counter.status_ = counter.status();
      counter.status_latched_ = true;
    }
  }
}

void I8253::write(int port, std::uint8_t value, bool clock_high) {
  if (port == kControl) {
    const int channel = value >> kSelectShift;
    if (channel == kControl) {
      if (part_ == Part::k8254) {
        read_back(value);
      }
      return; // SC=11 is reserved on the 8253.
    }
    auto& counter = counters_[channel];
    const auto access = static_cast<Access>((value >> kAccessShift) & 3);
    if (access == kLatch) {
      counter.latch_count();
      return;
    }
    // The counter stops where it is, and that can still be read: the Tandy 1000's BIOS tests the chip so.
    const bool gate = counter.gate_;
    const int count = counter.count_;
    const int held = counter.visible();
    counter = {};
    counter.gate_ = gate;
    counter.count_ = count;
    counter.access_ = access;
    const int mode = (value >> kModeShift) & 7;
    counter.mode_ = static_cast<Mode>(mode >= 6 ? mode - 4 : mode); // x10 and x11
    counter.bcd_ = (value & kBcd) != 0;
    counter.output_ = counter.mode_ != kTerminal;
    if (part_ == Part::kKr580Vi53) {
      counter.count_ = counter.bcd_ ? from_packed(held) % kDecimalRange : held;
    }
    return;
  }

  auto& counter = counters_[port];
  if (counter.access_ == kPair && !counter.write_high_) {
    // The count register is two bytes written one by one (CRL and CRM): a periodic counter that reloads between the two
    // writes takes the new low byte with the old high one.
    counter.low_ = value;
    counter.reload_ = static_cast<std::uint16_t>((counter.reload_ & 0xFF00) | value);
    counter.write_high_ = true;
    if (counter.mode_ == kTerminal) {
      counter.running_ = false; // Intel mode 0, first byte inhibits counting.
      counter.load_ = false;
      counter.output_ = false;
    }
    return;
  }
  const int low = counter.access_ == kPair ? counter.low_ : 0;
  counter.reload_ = counter.access_ == kLow ? value : static_cast<std::uint16_t>((value << 8) | low);
  counter.write_high_ = false;
  counter.programmed_ = true;
  counter.null_ = true;
  switch (counter.mode_) {
  case kTerminal:
    counter.output_ = false;
    counter.load_ = true;
    break;
  case kSoftwareStrobe:
    counter.load_ = true;
    break;
  case kRate:
  case kSquare:
    // A new divisor waits for the next reload unless GATE retriggers.
    counter.load_ = counter.load_ || !counter.running_;
    break;
  case kOneShot:
  case kHardwareStrobe:
    break; // Only a GATE edge starts these.
  }
  if (part_ == Part::kKr580Vi53 && !counter.running_) {
    if (counter.load_) {
      counter.delay_ = 1;
    } else if (!counter.coasting_) {
      counter.coasting_ = true;
      counter.delay_ = 2;
    }
  }
  counter.load_late_ = counter.load_ && clock_high;
}

std::uint8_t I8253::read(int port) {
  if (port == kControl) {
    return 0xff;
  }
  auto& counter = counters_[port];
  if (counter.status_latched_) {
    counter.status_latched_ = false; // the status comes first, then the count if that was latched too
    return counter.status_;
  }
  const auto value = counter.latched_ ? counter.latch_ : counter.visible();
  const bool high = counter.access_ == kHigh || counter.read_high_;
  counter.read_high_ = counter.access_ == kPair && !counter.read_high_;
  if (!counter.read_high_) {
    counter.latched_ = false;
  }
  return static_cast<std::uint8_t>(high ? value >> 8 : value);
}

void I8253::gate(int channel, bool high) {
  auto& counter = counters_[channel];
  const bool periodic = counter.mode_ == kRate || counter.mode_ == kSquare;
  if (!high && periodic) {
    counter.output_ = true;
  }
  if (high && !counter.gate_ && counter.programmed_ &&
      (periodic || counter.mode_ == kOneShot || counter.mode_ == kHardwareStrobe)) {
    counter.load_ = true;
  }
  counter.gate_ = high;
}

std::int64_t I8253::output_hz(int channel, std::int64_t input_hz) const {
  const auto& counter = counters_[channel];
  if (!counter.running_) {
    return 0;
  }
  if (counter.mode_ != kRate && counter.mode_ != kSquare) {
    return 0;
  }
  return input_hz / counter.divisor();
}

void I8253::Counter::tick() {
  // Intel 8253 mode timing diagrams. The first CLK transfers CR into CE,
  // without subtracting. Hardware triggers are sampled at the same boundary.
  if (delay_ > 0) {
    --delay_;
    return;
  }
  if (load_ && load_late_) {
    load_late_ = false;
  } else if (load_) {
    load_ = false;
    coasting_ = false;
    running_ = true;
    count_ = divisor();
    null_ = false;
    output_ = mode_ != kTerminal && mode_ != kOneShot;
    return;
  }
  if (coasting_) {
    skip(1);
    return;
  }
  if (!running_) {
    return;
  }
  if (mode_ == kSoftwareStrobe || mode_ == kHardwareStrobe) {
    output_ = true; // Strobe lasts one CLK even if counting stops.
  }
  if (!gate_ && mode_ != kOneShot && mode_ != kHardwareStrobe) {
    return;
  }
  if (mode_ == kSquare) {
    // Intel mode 3, odd N. Subtract one on the first high clock and
    // three on the first low clock. All remaining clocks subtract two.
    count_ -= (count_ & 1) != 0 ? (output_ ? 1 : 3) : 2;
    if (count_ <= 0) {
      output_ = !output_;
      count_ = divisor();
      null_ = false;
    }
    return;
  }
  if (count_ == 0) {
    count_ = bcd_ ? kDecimalRange : kBinaryRange;
  }
  --count_;
  if (mode_ == kRate) {
    if (count_ == 0) {
      count_ = divisor();
      null_ = false;
    }
    output_ = count_ != 1;
  } else if (count_ == 0) {
    output_ = mode_ == kTerminal || mode_ == kOneShot;
  }
}

// The ticks from here that only count down: OUT stays as it is and nothing is loaded.
int I8253::Counter::quiet() const {
  if (load_ || delay_ > 0) {
    return 0;
  }
  if (!running_) {
    return INT_MAX;
  }
  const bool strobe = mode_ == kSoftwareStrobe || mode_ == kHardwareStrobe;
  if (strobe && !output_) {
    return 0;
  }
  if (!gate_ && mode_ != kOneShot && mode_ != kHardwareStrobe) {
    return INT_MAX;
  }
  switch (mode_) {
  case kSquare:
    return (count_ & 1) != 0 ? 0 : std::max(0, count_ / 2 - 1);
  case kRate:
    return std::max(0, count_ - 2);
  default:
    return std::max(0, count_ - 1);
  }
}

void I8253::Counter::skip(int clocks) {
  if (coasting_) {
    const int range = bcd_ ? kDecimalRange : kBinaryRange;
    count_ = (count_ + range - clocks % range) % range;
    return;
  }
  if (running_ && (gate_ || mode_ == kOneShot || mode_ == kHardwareStrobe)) {
    count_ -= mode_ == kSquare ? clocks * 2 : clocks;
  }
}

int I8253::clocks_to_change(int channel) const {
  const int quiet = counters_[channel].quiet();
  return quiet == INT_MAX ? INT_MAX : quiet + 1;
}

int I8253::clock(int channel, int edges) {
  auto& counter = counters_[channel];
  int falling = 0;
  while (edges > 0) {
    if (const int skipped = std::min(edges, counter.quiet()); skipped > 0) {
      counter.skip(skipped);
      edges -= skipped;
      continue;
    }
    --edges;
    const bool high = counter.output_;
    counter.tick();
    if (high && !counter.output_) {
      ++falling;
    }
  }
  return falling;
}

int I8253::quiet_clocks(int channel) const { return std::min(counters_[channel].quiet(), kBinaryRange); }

void I8253::skip(int channel, int clocks) { counters_[channel].skip(clocks); }

void I8253::sync_state(emu::StateArchive& archive) {
  constexpr const char* names[] = {"counter0", "counter1", "counter2"};
  for (int channel = 0; channel < 3; ++channel) {
    auto& counter = counters_[channel];
    archive.section(names[channel], 1, [&] {
      archive.sync("mode", counter.mode_);
      archive.sync("access", counter.access_);
      archive.sync("bcd", counter.bcd_);
      archive.sync("gate", counter.gate_);
      archive.sync("output", counter.output_);
      archive.sync("programmed", counter.programmed_);
      archive.sync("load", counter.load_);
      archive.sync("load_late", counter.load_late_);
      archive.sync("running", counter.running_);
      archive.sync("latched", counter.latched_);
      archive.sync("read_high", counter.read_high_);
      archive.sync("write_high", counter.write_high_);
      archive.sync("latch", counter.latch_);
      archive.sync("reload", counter.reload_);
      archive.sync("low", counter.low_);
      archive.sync("count", counter.count_);
      if (part_ == Part::k8254) {
        archive.sync("null", counter.null_);
        archive.sync("status_latched", counter.status_latched_);
        archive.sync("status", counter.status_);
      }
      if (part_ == Part::kKr580Vi53) {
        archive.sync("delay", counter.delay_);
        archive.sync("coasting", counter.coasting_);
      }
    });
  }
}

} // namespace vitrine::devices
