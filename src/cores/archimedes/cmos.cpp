// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/cmos.h"

#include <span>

namespace vitrine::cores::archimedes {
namespace {
constexpr unsigned kClocksPerHundredth = 8000000 / 100;

unsigned decimal(unsigned packed) { return 10 * (packed >> 4) + (packed & 15); }

std::uint8_t bcd(unsigned value) { return static_cast<std::uint8_t>((value / 10) * 16 + value % 10); }
} // namespace

void Cmos::initialise_calendar() {
  // The split CMOS images leave the clock at zero. Arthur's desktop startup
  // rejects month zero at BASIC line 22780. Use Friday 1 January 1988, with
  // the leap-year counter at zero, independently of the host clock.
  if ((bytes_[Month] & 0x1f) == 0) {
    bytes_[Date] = 1;
    bytes_[Month] = (5 << 5) | 1;
  }
}

void Cmos::advance(unsigned clocks) {
  if ((bytes_[Control] & 0x80) != 0) { // STOP
    return;
  }
  fraction_ += clocks;
  while (fraction_ >= kClocksPerHundredth) {
    fraction_ -= kClocksPerHundredth;
    tick();
  }
}

void Cmos::tick() {
  // PCF8583 clock registers 1-6. The two high bits of the date count
  // years modulo four and the top three month bits count weekdays.
  constexpr unsigned kLimits[] = {100, 60, 60, 24};
  for (unsigned index = Hundredths; index <= Hours; ++index) {
    const auto value = decimal(bytes_[index]) + 1;
    if (value < kLimits[index - Hundredths]) {
      bytes_[index] = bcd(value);
      return;
    }
    bytes_[index] = 0;
  }
  constexpr unsigned kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  auto year = static_cast<unsigned>(bytes_[Date] >> 6);
  auto day = decimal(bytes_[Date] & 0x3f) + 1;
  auto month = decimal(bytes_[Month] & 0x1f);
  const auto weekday = ((bytes_[Month] >> 5) + 1) % 7;
  if (month == 0 || month > 12) {
    month = 1;
  }
  if (day > kDays[month - 1] + (month == 2 && year == 0 ? 1u : 0u)) {
    day = 1;
    ++month;
    if (month > 12) {
      month = 1;
      year = (year + 1) & 3;
    }
  }
  bytes_[Date] = static_cast<std::uint8_t>((year << 6) | bcd(day));
  bytes_[Month] = static_cast<std::uint8_t>((weekday << 5) | bcd(month));
}

void Cmos::drive(unsigned pins) {
  const bool clock = (pins & 2) != 0;
  const bool line = (pins & 1) != 0;
  if (clock && clock_ && line != line_ && released_) {
    phase_ = line ? Idle : Address;
    bits_ = 0;
    data_ = 0;
  } else if (phase_ != Idle && clock && !clock_) {
    if (bits_ < 8) {
      data_ = static_cast<std::uint8_t>((data_ << 1) | (line ? 1 : 0));
    } else if (phase_ == Read) {
      next_ = line ? Idle : Read;
      ++index_;
    }
    ++bits_;
  } else if (phase_ != Idle && !clock && clock_) {
    released_ = true;
    if (bits_ == 8) {
      switch (phase_) {
      case Address:
        next_ = (data_ & 0xfe) != 0xa0 ? Idle : (data_ & 1) != 0 ? Read : Pointer;
        break;
      case Pointer:
        index_ = data_;
        next_ = Write;
        break;
      case Write:
        bytes_[index_++] = data_;
        next_ = Write;
        break;
      }
      released_ = phase_ == Read || next_ == Idle;
    } else if (bits_ == 9) {
      phase_ = next_;
      bits_ = 0;
      data_ = 0;
    }
    if (phase_ == Read && bits_ < 8) {
      released_ = (bytes_[index_] & (128 >> bits_)) != 0;
    }
  }
  line_ = line;
  clock_ = clock;
}

void Cmos::sync_state(emu::StateArchive& archive) {
  archive.sync_array("Bytes", std::span(bytes_));
  archive.sync("Fraction", fraction_);
  archive.sync("Phase", phase_);
  archive.sync("Next", next_);
  archive.sync("Bits", bits_);
  archive.sync("Data", data_);
  archive.sync("Index", index_);
  archive.sync("Released", released_);
  archive.sync("Clock", clock_);
  archive.sync("Line", line_);
}

} // namespace vitrine::cores::archimedes
