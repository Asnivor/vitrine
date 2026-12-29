// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) PSI, kasami, partlyhuman and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/core/sh2/peripherals/sh2_timers.cpp (what was measured of the timers: when
// they begin and when their flags show, what the registers' unused bits give)
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh1/sh7021_units.h"

#include "devices/cpu/sh2/sh2_units.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kWrap = 0x10000;

} // namespace

// ---- the timers ----

void Sh7021Timers::reset() { *this = {}; }

// The nearest count at which something happens
std::uint32_t Sh7021Timers::Timer::target() const {
  std::uint32_t nearest = kWrap;
  for (const std::uint16_t value : match) {
    if (value > count) {
      nearest = std::min<std::uint32_t>(nearest, value);
    }
  }
  return nearest;
}

std::int64_t Sh7021Timers::Timer::due() const {
  return runs ? from + (std::int64_t{target() - count} << shift()) : kSh2Never;
}

std::uint16_t Sh7021Timers::Timer::now(std::int64_t time) const {
  if (!runs) {
    return count;
  }
  return time < from ? held : static_cast<std::uint16_t>(count + ((time - from) >> shift()));
}

// Counts from here on.
void Sh7021Timers::Timer::settle(std::int64_t time) {
  if (runs && time >= from) {
    count = held = now(time);
    from = time;
  }
}

void Sh7021Timers::Timer::run_to(std::int64_t time) {
  while (runs && due() <= time) {
    const std::int64_t at = due();
    const std::uint32_t reached = target();
    count = held = static_cast<std::uint16_t>(reached);
    from = at;
    if (reached == kWrap) {
      flags |= 4;
    }
    bool clears = false;
    for (std::size_t index = 0; index < match.size(); ++index) {
      if (count == match[index]) {
        flags |= static_cast<std::uint8_t>(1U << index);
        clears = clears || (control >> 5 & 3) == static_cast<int>(index) + 1;
      }
    }
    if (clears && count != 0) { // with the next count
      count = 0;
      from = at + (std::int64_t{1} << shift());
    }
  }
}

void Sh7021Timers::run_to(std::int64_t time) {
  for (Timer& timer : timers_) {
    timer.run_to(time);
  }
}

std::int64_t Sh7021Timers::due() const {
  std::int64_t nearest = kSh2Never;
  for (const Timer& timer : timers_) {
    nearest = std::min(nearest, timer.due());
  }
  return nearest;
}

int Sh7021Timers::request(std::size_t timer) const {
  const unsigned asked = timers_[timer].flags & timers_[timer].enabled & 7U;
  return (asked & 1) != 0 ? 0 : (asked & 2) != 0 ? 1 : asked != 0 ? 2 : -1;
}

Sh7021Timers::Place Sh7021Timers::find(std::uint32_t offset) {
  constexpr std::uint32_t kFirst = 0x04, kEach = 0x0A, kFourth = 0x22, kFourthEnd = 0x30, kFifth = 0x32;
  if (offset >= kFifth) {
    return {4, offset - kFifth};
  }
  if (offset >= kFourthEnd) {
    return {-1, offset};
  }
  if (offset >= kFourth) {
    return {3, offset - kFourth};
  }
  if (offset >= kFirst) {
    return {static_cast<int>((offset - kFirst) / kEach), (offset - kFirst) % kEach};
  }
  return {-1, offset};
}

std::uint8_t Sh7021Timers::read(std::uint32_t offset, std::int64_t time) {
  const Place place = find(offset);
  if (place.timer < 0) {
    switch (place.reg) {
    case 0:
      return running_ | 0x60;
    case 1:
      return together_ | 0x60;
    case 2:
      return mode_;
    case 3:
      return outputs_ | 0x40;
    default:
      return 0;
    }
  }
  Timer& timer = timers_[static_cast<std::size_t>(place.timer)];
  // A flag shows from the clock after its match.
  timer.run_to(place.reg == 3 ? time - 1 : time);
  switch (place.reg) {
  case 0:
    return timer.control;
  case 1:
    return timer.outputs | 0x08;
  case 2:
    return timer.enabled | 0x78;
  case 3:
    timer.seen |= timer.flags;
    return timer.flags | 0x78;
  case 4:
    return static_cast<std::uint8_t>(timer.now(time) >> 8);
  case 5:
    return static_cast<std::uint8_t>(timer.now(time));
  case 6:
  case 8:
    return static_cast<std::uint8_t>(timer.match[(place.reg - 6) / 2] >> 8);
  case 7:
  case 9:
    return static_cast<std::uint8_t>(timer.match[(place.reg - 6) / 2]);
  default:
    return 0;
  }
}

std::uint16_t Sh7021Timers::read_word(std::uint32_t offset, std::int64_t time) {
  const Place place = find(offset);
  const auto upper = static_cast<unsigned>(read(offset, time) << 8);
  const bool whole = place.timer >= 0 && place.reg >= 4;
  return static_cast<std::uint16_t>(upper | (whole ? read(offset + 1, time) : last_written_));
}

void Sh7021Timers::write(std::uint32_t offset, std::uint8_t value, std::int64_t time) {
  constexpr int kStart = 2; // clocks until a timer that has been started counts
  last_written_ = value;
  run_to(time);
  const Place place = find(offset);
  if (place.timer < 0) {
    switch (place.reg) {
    case 0:
      running_ = value & 0x1F;
      for (std::size_t index = 0; index < kTimers; ++index) {
        Timer& timer = timers_[index];
        const bool runs = (value >> index & 1) != 0;
        if (runs != timer.runs) {
          timer.settle(time);
          timer.held = timer.count;
          timer.from = time + kStart;
          timer.runs = runs;
        }
      }
      break;
    case 1:
      together_ = value & 0x9F;
      break;
    case 2:
      mode_ = value;
      break;
    case 3:
      outputs_ = value & 0xBF;
      break;
    default:
      break;
    }
    return;
  }
  Timer& timer = timers_[static_cast<std::size_t>(place.timer)];
  timer.settle(time);
  const auto change = [&](std::uint16_t& word, bool upper) {
    word = static_cast<std::uint16_t>(upper ? (word & 0x00FF) | value << 8 : (word & 0xFF00) | value);
  };
  switch (place.reg) {
  case 0:
    timer.control = value;
    break;
  case 1:
    timer.outputs = value & 0xF7;
    break;
  case 2:
    timer.enabled = value & 0x87;
    break;
  case 3: {
    const auto cleared = static_cast<std::uint8_t>(timer.seen & ~value);
    timer.flags &= static_cast<std::uint8_t>(~cleared);
    timer.seen &= static_cast<std::uint8_t>(~cleared);
    break;
  }
  case 4:
  case 5:
    change(timer.count, place.reg == 4);
    timer.held = timer.count;
    break;
  case 6:
  case 7:
  case 8:
  case 9:
    change(timer.match[(place.reg - 6) / 2], (place.reg & 1) == 0);
    break;
  default:
    break;
  }
}

void Sh7021Timers::write_word(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  const Place place = find(offset);
  if (place.timer < 0 || place.reg < 4) {
    write(offset, static_cast<std::uint8_t>(value >> 8), time);
    write(offset + 1, static_cast<std::uint8_t>(value), time);
    return;
  }
  Timer& timer = timers_[static_cast<std::size_t>(place.timer)];
  timer.run_to(time);
  timer.settle(time);
  if (place.reg < 6) {
    timer.count = timer.held = value;
  } else {
    timer.match[(place.reg - 6) / 2 & 1] = value;
  }
}

void Sh7021Timers::sync_state(emu::StateArchive& archive) {
  archive.section("timers", 1, [&] {
    for (Timer& timer : timers_) {
      archive.sync("from", timer.from);
      archive.sync("count", timer.count);
      archive.sync("held", timer.held);
      archive.sync_array("match", std::span(timer.match));
      archive.sync("runs", timer.runs);
      archive.sync("control", timer.control);
      archive.sync("outputs", timer.outputs);
      archive.sync("enabled", timer.enabled);
      archive.sync("flags", timer.flags);
      archive.sync("seen", timer.seen);
    }
    archive.sync("running", running_);
    archive.sync("together", together_);
    archive.sync("mode", mode_);
    archive.sync("outputs", outputs_);
    archive.sync("last_written", last_written_);
  });
}

// ---- the refresh ----

void Sh7021Refresh::reset(std::int64_t time) {
  *this = {};
  from_ = shown_ = time;
}

void Sh7021Refresh::settle() {
  constexpr std::array<int, 8> kDivisors = {0, 2, 8, 32, 128, 512, 2048, 4096};
  period_ = std::int64_t{std::max<int>(match_, 1)} * kDivisors[control_ >> 3 & 7];
}

void Sh7021Refresh::run_to(std::int64_t time) {
  if (period_ != 0 && time - shown_ >= period_) {
    control_ |= 0x80;
    shown_ = last(time);
  }
}

std::int64_t Sh7021Refresh::due() const {
  return period_ != 0 && (control_ & 0xC0) == 0x40 ? shown_ + period_ : kSh2Never;
}

std::uint16_t Sh7021Refresh::read(std::uint32_t offset, std::int64_t time) {
  run_to(time);
  switch (offset & 6) {
  case 0:
    return refresh_;
  case 2:
    seen_ = seen_ || (control_ & 0x80) != 0;
    return control_;
  case 4:
    return period_ == 0 ? count_
                        : static_cast<std::uint16_t>((time - last(time)) / (period_ / std::max<int>(match_, 1)));
  default:
    return match_;
  }
}

// By words, whose upper byte is a key
void Sh7021Refresh::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  constexpr std::array<unsigned, 4> kKeys = {0x5A, 0xA5, 0x69, 0x96};
  const auto low = static_cast<std::uint8_t>(value);
  if (value >> 8 != kKeys[offset >> 1 & 3]) {
    return;
  }
  run_to(time);
  switch (offset & 6) {
  case 0:
    refresh_ = low & 0xF0;
    return;
  case 2: {
    const bool kept = (control_ & 0x80) != 0 && !(seen_ && (low & 0x80) == 0);
    control_ = static_cast<std::uint8_t>((low & 0x78) | (kept ? 0x80 : 0));
    seen_ = seen_ && kept;
    break;
  }
  case 4:
    count_ = low;
    break;
  default:
    match_ = low;
    break;
  }
  settle();
  if ((offset & 6) == 4 || period_ == 0 || shown_ > time || time - shown_ >= period_) {
    from_ = shown_ = time;
  }
}

void Sh7021Refresh::sync_state(emu::StateArchive& archive) {
  archive.section("refresh", 1, [&] {
    archive.sync("refresh", refresh_);
    archive.sync("control", control_);
    archive.sync("count", count_);
    archive.sync("match", match_);
    archive.sync("seen", seen_);
    archive.sync("from", from_);
    archive.sync("shown", shown_);
    if (archive.is_reading()) {
      settle();
    }
  });
}

} // namespace vitrine::devices
