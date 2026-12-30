// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/timers.h"

#include <algorithm>

namespace vitrine::cores::psx {
namespace {

constexpr unsigned kGate = 1, kResetAtTarget = 8, kCompareIrq = 16, kOverflowIrq = 32;
constexpr unsigned kRepeat = 64, kToggle = 128, kExternal = 256, kPrescale = 512;
constexpr unsigned kInactive = 0x400, kEqual = 0x800, kOverflow = 0x1000;
constexpr unsigned kMaximum = 0xffff;

} // namespace

void Interrupts::line(Source source, bool asserted) {
  const auto bit = 1u << source;
  if (asserted) {
    status_ |= bit & ~levels_;
    levels_ |= bit;
  } else {
    levels_ &= ~bit;
  }
}

void Interrupts::pulse(Source source) {
  status_ |= 1u << source;
}

unsigned Timers::read(unsigned index, Port port) {
  auto& counter = counters_[index];
  if (port == kMode) {
    const auto mode = counter.mode;
    counter.mode &= ~(kEqual | kOverflow); // EQUF and OVFF clear together on a MODE read.
    return mode;
  }
  return port == kCount ? counter.count : counter.target;
}

void Timers::write(unsigned index, Port port, unsigned value) {
  auto& counter = counters_[index];
  if (port == kTarget) {
    counter.target = value & kMaximum;
    return;
  }
  if (port == kMode) {
    counter.mode = (value & 0x3ff) | kInactive;
    counter.fired = false;
    counter.started = false;
    counter.count = 0;
  } else {
    counter.count = value & kMaximum;
  }
  // COUNT and MODE writes both inhibit the next increment (psx-spx Reset and Wrap).
  counter.hold = true;
}

void Timers::gate(unsigned index, bool blank) {
  auto& counter = counters_[index];
  counter.blank = blank;
  if (blank && (counter.mode & kGate) != 0) {
    const auto mode = (counter.mode >> 1) & 3;
    counter.started = true;
    if (mode == 1 || mode == 2) {
      counter.count = 0;
    }
  }
}

bool Timers::running(unsigned index) const {
  const auto& counter = counters_[index];
  if ((counter.mode & kGate) == 0) {
    return true;
  }
  const auto mode = (counter.mode >> 1) & 3;
  if (index == 2) {
    return mode == 1 || mode == 2; // Timer 2 has no blanking input.
  }
  switch (mode) {
  case 0:
    return !counter.blank;
  case 1:
    return true;
  case 2:
    return counter.blank;
  default:
    return counter.started;
  }
}

void Timers::request(unsigned index, Interrupts& interrupts) {
  auto& counter = counters_[index];
  if (counter.fired && (counter.mode & kRepeat) == 0) {
    return;
  }
  counter.fired = true;
  if ((counter.mode & kToggle) != 0) {
    counter.mode ^= kInactive;
    if ((counter.mode & kInactive) != 0) {
      return; // Only the active edge reaches I_STAT.
    }
  }
  interrupts.pulse(static_cast<Interrupts::Source>(Interrupts::kTimer0 + index));
}

void Timers::tick(unsigned index, unsigned clocks, Interrupts& interrupts) {
  if (clocks == 0 || !running(index)) {
    return;
  }
  auto& counter = counters_[index];
  while (clocks != 0) {
    if (counter.hold) {
      counter.hold = false;
      --clocks;
      continue;
    }
    const bool reset = (counter.mode & kResetAtTarget) != 0;
    if (reset && counter.count == counter.target) {
      // A target reset spends two ticks at zero. Natural wrap spends one.
      counter.count = 0;
      counter.hold = true;
      --clocks;
      if (counter.target != 0) {
        continue;
      }
    } else {
      // A COUNT write beyond COMP must first pass FFFFh. Stop at zero on
      // wrap as well, since it may itself be the comparison value.
      const unsigned next = counter.count == kMaximum ? 0x10000 :
                            counter.count < counter.target ? counter.target : kMaximum;
      const auto step = std::min(clocks, next - counter.count);
      counter.count = (counter.count + step) & kMaximum;
      clocks -= step;
    }
    bool irq = false;
    if (counter.count == counter.target) {
      counter.mode |= kEqual;
      irq = (counter.mode & kCompareIrq) != 0;
    }
    if (counter.count == kMaximum) {
      counter.mode |= kOverflow;
      irq |= (counter.mode & kOverflowIrq) != 0;
    }
    if (irq) {
      request(index, interrupts);
    }
  }
}

unsigned Timers::quiet() const {
  unsigned clocks = ~0u;
  for (unsigned i = 0; i < counters_.size(); ++i) {
    const auto& counter = counters_[i];
    const bool lines = i == 1 && (counter.mode & kExternal) != 0;
    if ((counter.mode & (kCompareIrq | kOverflowIrq)) == 0 || (counter.fired && (counter.mode & kRepeat) == 0) || lines) {
      continue;
    }
    const unsigned ticks = counter.count < counter.target     ? counter.target - counter.count
                           : counter.count == kMaximum ||
                                   counter.count == counter.target ? 1
                                                              : kMaximum - counter.count;
    // The first tick may be due at once. A dot takes four video clocks at least, more than two of the CPU's.
    const unsigned each = i == 0 && (counter.mode & kExternal) != 0 ? 2 : i == 2 && (counter.mode & kPrescale) != 0 ? 8 : 1;
    clocks = std::min(clocks, (ticks - 1) * each + 1);
  }
  return clocks;
}

void Timers::advance(unsigned clocks, unsigned dots, Interrupts& interrupts) {
  tick(0, (counters_[0].mode & kExternal) != 0 ? dots : clocks, interrupts);
  if ((counters_[1].mode & kExternal) == 0) {
    tick(1, clocks, interrupts);
  }
  const auto divided = (divider_ + clocks) >> 3;
  divider_ = (divider_ + clocks) & 7;
  tick(2, (counters_[2].mode & kPrescale) != 0 ? divided : clocks, interrupts);
}

void Timers::hblank(bool blank, Interrupts& interrupts) {
  if (counters_[0].blank != blank) {
    gate(0, blank);
    if (blank && (counters_[1].mode & kExternal) != 0) {
      tick(1, 1, interrupts);
    }
  }
}

void Timers::vblank(bool blank, Interrupts& interrupts) {
  if (counters_[1].blank != blank) {
    gate(1, blank);
    interrupts.line(Interrupts::kVblank, blank);
  }
}

void Timers::sync_state(emu::StateArchive& archive) {
  archive.section("Timers", 1, [&] {
    archive.sync("divider", divider_);
    for (auto& timer : counters_) {
      archive.sync("count", timer.count);
      archive.sync("mode", timer.mode);
      archive.sync("target", timer.target);
      archive.sync("blank", timer.blank);
      archive.sync("fired", timer.fired);
      archive.sync("hold", timer.hold);
      archive.sync("started", timer.started);
    }
  });
}

void Interrupts::sync_state(emu::StateArchive& archive) {
  archive.sync("levels", levels_);
  archive.sync("status", status_);
  archive.sync("mask", mask_);
}

} // namespace vitrine::cores::psx
