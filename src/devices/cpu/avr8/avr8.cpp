// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/avr8/avr8.h"
namespace vitrine::devices {
namespace {
constexpr int kControl[] = {0x44, 0x80, 0xb0};
constexpr int kCounter[] = {0x46, 0x84, 0xb2};
constexpr int kCompare[] = {0x47, 0x88, 0xb3};
constexpr int kScale[] = {0, 1, 8, 64, 256, 1024, 0, 0};
constexpr int kScale2[] = {0, 1, 8, 32, 64, 128, 256, 1024};
constexpr int kVector[] = {32, 26, 18};
constexpr int kCtc = 2, kFast = 3;
bool timer_register(int port) {
  return (port >= 0x44 && port <= 0x48) || (port >= 0x80 && port <= 0x8b) || (port >= 0xb0 && port <= 0xb4) ||
         (port >= 0x35 && port <= 0x37) || (port >= 0x6e && port <= 0x70);
}
} // namespace
void AvrChip::reset() {
  std::fill_n(data_.begin(), 256, std::uint8_t{0});
  set_pair(kSp, 0x10ff);
  pc_ = 0;
  time_ = last_timer_ = 0;
  timer_event_ = spi_event_ = watchdog_ = kNever;
  master_until_ = -1;
  vector_ = 0;
  sleeping_ = entered_ = defer_ = spi_read_ = false;
  latch_ = transmit_ = 0;
  seed_ = 1;
  page_.fill(255);
}

void AvrChip::timers() {
  timer_event_ = kNever;
  for (int i = 0; i < 3; ++i) {
    const int control = kControl[i], select = data_[control + 1] & 7;
    const int divider = i == 2 ? kScale2[select] : kScale[select];
    if (divider == 0) {
      continue;
    }
    const int mode = (data_[control] & 3) | ((data_[control + 1] >> 1) & (i == 1 ? 12 : 4));
    const int maximum = i == 1 ? 65535 : 255;
    const int count = i == 1 ? pair(kCounter[i]) : data_[kCounter[i]];
    const int compare_a = i == 1 ? pair(kCompare[i]) : data_[kCompare[i]];
    const int compare_b = i == 1 ? pair(kCompare[i] + 2) : data_[kCompare[i] + 1];
    const bool clear = mode == (i == 1 ? 4 : kCtc);
    const int top = clear || mode == (i == 1 ? 15 : 7) ? compare_a : maximum;
    const auto ticks = time_ / divider - last_timer_ / divider;
    auto& flags = data_[kTifr0 + i];
    // Compare is sampled before increment. Lowering TOP below TCNT misses the match
    // until wraparound. Once a flag sticks it needs no further events until cleared.
    const int limit = count > top ? maximum : top;
    auto event = [&](int target, int mask) {
      if ((flags & mask) != 0 || target > limit || (target < count && target > top)) {
        return;
      }
      const int distance = target >= count ? target - count + 1 : limit - count + 2 + target;
      if (ticks >= distance) {
        flags |= static_cast<std::uint8_t>(mask);
      } else {
        timer_event_ = std::min(timer_event_, (last_timer_ / divider + distance) * divider);
      }
    };
    event(compare_a, 2);
    event(compare_b, 4);
    event(i == 2 && mode == kFast ? 254 : maximum, 1);
    int result = static_cast<int>(ticks <= limit - count ? count + ticks : (ticks - (limit - count + 1)) % (top + 1));
    if (i == 1) {
      set_pair(kTcnt1, result);
    } else {
      data_[kCounter[i]] = static_cast<std::uint8_t>(result);
    }
  }
  last_timer_ = time_;
  pending();
}

void AvrChip::pending() {
  vector_ = 0;
  if ((data_[kWdtcsr] & 0xc0) == 0xc0) {
    vector_ = 16;
    return;
  }
  for (int i = 2; i >= 0; --i) {
    const int flags = data_[kTifr0 + i] & data_[kTimsk0 + i] & 7;
    if (flags != 0) {
      vector_ = kVector[i] + ((flags & 2) != 0 ? 0 : (flags & 4) != 0 ? 2 : 4);
      return;
    }
  }
  if ((data_[kSpcr] & data_[kSpsr] & 128) != 0) {
    vector_ = 38;
  } else if ((data_[kEecr] & 8) != 0) {
    vector_ = 50;
  }
}

void AvrChip::watchdog_reset() {
  // uzem uses 457142 clocks and a free-running RC phase. Keep that phase reproducible.
  seed_ = seed_ * 1664525u + 1013904223u;
  const int select = (data_[kWdtcsr] & 7) | ((data_[kWdtcsr] >> 2) & 8);
  watchdog_ = (data_[kWdtcsr] & 0x48) != 0 ? time_ + (457142LL << std::min(select, 9)) - (seed_ >> 22) : kNever;
}
std::uint8_t AvrChip::io_read(int port) {
  if (timer_register(port)) {
    timers();
  }
  if (port == kTcnt1) {
    latch_ = data_[kTcnt1 + 1];
  }
  if (port == kTcnt1 + 1) {
    return latch_;
  }
  if (port == kEecr && time_ > master_until_) {
    data_[port] &= 0xfb;
  }
  if (port == kSpsr) {
    spi_read_ = (data_[port] & 128) != 0;
  }
  if (port == kSpdr && spi_read_) {
    data_[kSpsr] &= 0x3f;
    spi_read_ = false;
    pending();
  }
  return data_[port];
}
void AvrChip::io_write(int port, std::uint8_t value) {
  if (timer_register(port)) {
    timers();
    if (port >= kTifr0 && port <= kTifr0 + 2) {
      data_[port] &= static_cast<std::uint8_t>(~value);
    } else if (port == kTcnt1 + 1) {
      latch_ = value;
    } else {
      if (port == kTcnt1) {
        data_[port + 1] = latch_;
      }
      data_[port] = value;
    }
    timers();
    return;
  }
  switch (port) {
  case kSreg:
    defer_ = (value & 128) != 0 && (data_[port] & 128) == 0;
    break;
  case kEecr: {
    auto& cell = eeprom_[pair(kEear) & 2047];
    // Like uzem, complete the transaction with four extra clocks, including on write.
    if ((value & 2) != 0 && time_ <= master_until_) {
      if ((value & 0x30) == 0x10) {
        cell = 255;
      } else if ((value & 0x30) == 0x20) {
        cell &= data_[kEedr];
      } else {
        cell = data_[kEedr];
      }
      master_until_ = -1;
      value &= 0xf8;
      time_ += 4;
    } else if ((value & 1) != 0) {
      data_[kEedr] = cell;
      time_ += 4;
    } else if ((value & 4) != 0) {
      master_until_ = time_ + 4;
    }
    value &= 0xfc;
    break;
  }
  case kSpdr: {
    constexpr int kDivider[] = {4, 16, 64, 128};
    if ((data_[kSpcr] & 64) != 0) {
      if (spi_event_ != kNever) {
        data_[kSpsr] |= 64;
        return;
      }
      transmit_ = value;
      data_[kSpsr] &= 0x3f;
      spi_read_ = false;
      spi_event_ = time_ + 8 * kDivider[data_[kSpcr] & 3] / (1 + (data_[kSpsr] & 1));
      pending();
      return;
    }
    break;
  }
  case kSpsr:
    value = static_cast<std::uint8_t>((value & 1) | (data_[port] & 0xc0));
    break;
  case kWdtcsr:
    value &= 0x7f;
    break;
  default:
    break;
  }
  data_[port] = value;
  if (port == kWdtcsr) {
    watchdog_reset();
  }
  if (port == kWdtcsr || port == kSpcr || port == kEecr) {
    pending();
  }
}

void AvrChip::program() {
  const int address = pair(30) & 0xfffe;
  const int base = address & 0xff00;
  switch (data_[kSpmcsr] & 7) {
  case 1:
    page_[address & 255] = data_[0];
    page_[(address & 255) + 1] = data_[1];
    break;
  case 3:
    std::fill_n(flash_.begin() + base, 256, 255);
    break;
  case 5:
    for (int i = 0; i < 256; ++i) {
      flash_[base + i] &= page_[i];
    }
    page_.fill(255);
    break;
  default:
    break;
  }
  data_[kSpmcsr] &= 0xc0;
}
void AvrChip::sync_state(emu::StateArchive& archive) {
  archive.section("avr8", 1, [&] {
    archive.sync_array("flash", std::span(flash_));
    archive.sync_array("data", std::span(data_));
    archive.sync_array("eeprom", std::span(eeprom_));
    archive.sync_array("page", std::span(page_));
    archive.sync("pc", pc_);
    archive.sync("time", time_);
    archive.sync("sleeping", sleeping_);
    archive.sync("entered", entered_);
    archive.sync("defer", defer_);
    archive.sync("spi_read", spi_read_);
    archive.sync("timer_event", timer_event_);
    archive.sync("spi_event", spi_event_);
    archive.sync("watchdog", watchdog_);
    archive.sync("master_until", master_until_);
    archive.sync("last_timer", last_timer_);
    archive.sync("latch", latch_);
    archive.sync("transmit", transmit_);
    archive.sync("vector", vector_);
    archive.sync("seed", seed_);
  });
}
} // namespace vitrine::devices
