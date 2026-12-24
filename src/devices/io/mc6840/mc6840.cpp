// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6840/mc6840.h"

#include <initializer_list>
#include <utility>

namespace vitrine::devices {

void Mc6840::reset() {
  for (Timer& timer : timers_) {
    timer.control = 0;
    timer.latch = 0xFFFF;
    timer.flag = false;
    start(timer);
  }
  timers_[0].control = 1; // held until a program lets them go
  seen_ = 0;
  prescaler_ = 0;
}

void Mc6840::start(Timer& timer) {
  timer.count = timer.latch;
  timer.finished = false;
  if (timer.level) {
    timer.level = false;
    ++timer.changes;
  }
}

bool Mc6840::output(int timer) const {
  const Timer& unit = at(timer);
  return unit.level && (unit.control & kOutput) != 0;
}

int Mc6840::take_changes(int timer) { return static_cast<int>(std::exchange(at(timer).changes, 0U)); }

std::uint8_t Mc6840::status() const {
  int value = 0;
  bool any = false;
  for (int timer = 0; timer < kTimers; ++timer) {
    const Timer& unit = at(timer);
    if (unit.flag) {
      value |= 1 << timer;
      any = any || (unit.control & kInterrupt) != 0;
    }
  }
  return static_cast<std::uint8_t>(value | (any ? 0x80 : 0));
}

bool Mc6840::interrupt() const { return (status() & 0x80) != 0; }

void Mc6840::advance(int cycles) {
  if (held()) {
    return;
  }
  constexpr int kPrescale = 8;
  // The second goes first, for it may clock the first.
  for (const int timer : {1, 0, 2}) {
    const Timer& unit = at(timer);
    if ((unit.control & kInternalClock) == 0) {
      continue;
    }
    std::int64_t clocks = cycles;
    if (timer == 2 && (unit.control & 1) != 0) {
      prescaler_ += cycles;
      clocks = prescaler_ / kPrescale;
      prescaler_ %= kPrescale;
    }
    count(timer, clocks);
  }
}

void Mc6840::clock_input(int timer) {
  constexpr int kPrescale = 8;
  const Timer& unit = at(timer);
  if (held() || (unit.control & kInternalClock) != 0) {
    return;
  }
  if (timer == 2 && (unit.control & 1) != 0) {
    ++prescaler_;
    if (prescaler_ < kPrescale) {
      return;
    }
    prescaler_ = 0;
  }
  count(timer, 1);
}

void Mc6840::count(int timer, std::int64_t clocks) {
  Timer& unit = at(timer);
  if (unit.gate || clocks == 0) {
    return;
  }
  if ((unit.control & kEightBits) != 0) {
    // The low byte counts within the high one's steps; the output is high for the last of them.
    for (; clocks > 0; --clocks) {
      if ((unit.count & 0xFF) != 0) {
        --unit.count;
      } else if (unit.count != 0) {
        unit.count = static_cast<std::uint16_t>((unit.count - 0x100) | (unit.latch & 0xFF));
        if (unit.count < 0x100 && !unit.finished) {
          set_level(timer, true);
        }
      } else {
        run_out(timer);
        set_level(timer, false);
      }
    }
    return;
  }
  if ((unit.control & kSingleShot) != 0 && !unit.finished) {
    set_level(timer, true);
  }
  while (clocks > unit.count) {
    clocks -= std::int64_t{unit.count} + 1;
    run_out(timer);
    if ((unit.control & kSingleShot) != 0) {
      set_level(timer, false);
    } else {
      set_level(timer, !unit.level);
    }
  }
  unit.count = static_cast<std::uint16_t>(unit.count - clocks);
}

void Mc6840::run_out(int timer) {
  Timer& unit = at(timer);
  unit.count = unit.latch;
  unit.flag = true;
  if ((unit.control & kSingleShot) != 0) {
    unit.finished = true;
  }
}

void Mc6840::set_level(int timer, bool level) {
  Timer& unit = at(timer);
  if (unit.level == level) {
    return;
  }
  unit.level = level;
  ++unit.changes;
  const bool wired = chained_ && timer == 1 && (unit.control & kOutput) != 0;
  if (wired && !level && (timers_[0].control & kInternalClock) == 0) {
    count(0, 1); // a timer counts its clock's falling edges
  }
}

std::uint8_t Mc6840::peek(int reg) const {
  switch (reg & 7) {
  case 0:
    return 0;
  case 1:
    return status();
  case 2:
  case 4:
  case 6:
    return static_cast<std::uint8_t>(at((reg & 7) / 2 - 1).count >> 8);
  default:
    return low_;
  }
}

std::uint8_t Mc6840::read(int reg) {
  const std::uint8_t value = peek(reg);
  reg &= 7;
  if (reg == 1) {
    seen_ = value;
  } else if (reg >= 2 && reg % 2 == 0) {
    Timer& unit = at(reg / 2 - 1);
    low_ = static_cast<std::uint8_t>(unit.count & 0xFF);
    if ((seen_ >> (reg / 2 - 1) & 1) != 0) {
      unit.flag = false;
      seen_ = static_cast<std::uint8_t>(seen_ & ~(1 << (reg / 2 - 1)));
    }
  }
  return value;
}

void Mc6840::write(int reg, std::uint8_t value) {
  reg &= 7;
  if (reg == 0) {
    // The second's lowest bit chooses between the first and the third.
    const bool first = (timers_[1].control & 1) != 0;
    const bool was_held = held();
    timers_[first ? 0 : 2].control = value;
    if (held()) {
      for (Timer& timer : timers_) {
        start(timer);
        timer.flag = false;
      }
    } else if (was_held) {
      prescaler_ = 0;
    }
  } else if (reg == 1) {
    timers_[1].control = value;
  } else if (reg % 2 == 0) {
    high_ = value;
  } else {
    Timer& unit = at((reg - 3) / 2);
    unit.latch = static_cast<std::uint16_t>(high_ << 8 | value);
    unit.flag = false;
    if ((unit.control & (kNoStartOnWrite | kMeasure)) == 0 || held()) {
      start(unit);
    }
  }
}

void Mc6840::sync_state(emu::StateArchive& archive) {
  archive.section("mc6840", 1, [&] {
    for (Timer& timer : timers_) {
      archive.section("timer", 1, [&] {
        archive.sync("control", timer.control);
        archive.sync("latch", timer.latch);
        archive.sync("count", timer.count);
        archive.sync("level", timer.level);
        archive.sync("flag", timer.flag);
        archive.sync("gate", timer.gate);
        archive.sync("finished", timer.finished);
        archive.sync("changes", timer.changes);
      });
    }
    archive.sync("high", high_);
    archive.sync("low", low_);
    archive.sync("seen", seen_);
    archive.sync("prescaler", prescaler_);
  });
}

} // namespace vitrine::devices
