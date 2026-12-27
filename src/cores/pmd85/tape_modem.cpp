// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The wiring is documented by MAME's driver (src/mame/tesla/pmd85.cpp and pmd85_m.cpp, BSD-3-Clause, Krzysztof
// Strzecha) and GPMD85Emulator (IifTapePMD85.cpp and Emulator.cpp, MIT, Copyright (c) Roman Bórik and Martin Bórik).

#include "cores/pmd85/tape_modem.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::pmd85 {
namespace {

constexpr int kClockHz = 2'048'000;
constexpr int kBaud = 1200;
constexpr int kHalfPeriodsHz = 2 * kBaud;
constexpr int kTapeClockCounter = 1; // of the 8253

} // namespace

int PhaseReceiver::edge(std::int64_t clock, bool level) {
  if (clock - last_ < least_) {
    return -1; // between two equal bits
  }
  last_ = clock;
  if (bit_ == kIdle) {
    if (level) {
      ready_ = true;
    } else if (ready_) {
      bit_ = 0;
      shift_ = 0;
    }
    return -1;
  }
  if (bit_ < kDataBits) {
    shift_ = static_cast<std::uint8_t>(shift_ | ((level ? 1 : 0) << bit_));
    ++bit_;
    return -1;
  }
  bit_ = kIdle;
  ready_ = level;
  return level ? shift_ : -1; // without its stop bit it wasn't a character
}

void PhaseReceiver::sync_state(emu::StateArchive& archive) {
  archive.section("receiver", 1, [&] {
    archive.sync("last", last_);
    archive.sync("bit", bit_);
    archive.sync("ready", ready_);
    archive.sync("shift", shift_);
  });
}

TapeModem::TapeModem(Clock clock, Cassette& cassette, devices::I8253& timer)
    : clock_source_(clock), cassette_(cassette), timer_(timer), receiver_(kClockHz / kBaud) {
  serial_.set_data_set_ready(true);
}

void TapeModem::catch_up(std::int64_t now) {
  if (now <= now_) {
    return;
  }
  listen(now);
  transmit(now);
  now_ = now;
}

void TapeModem::listen(std::int64_t now) {
  auto& deck = cassette_.deck();
  if (!deck.playing()) {
    return;
  }
  if (clock_source_ == Clock::kTimer) {
    tape_high_ = deck.ear_bit(now);
    serial_.set_data_set_ready(tape_high_);
    return;
  }
  std::int64_t at = now_;
  while (deck.playing()) {
    const std::int64_t wait = deck.cycles_to_next_edge(at);
    if (wait < 0 || at + wait > now) {
      break;
    }
    at += wait;
    const bool level = deck.ear_bit(at);
    if (level != tape_high_) {
      tape_high_ = level;
      const int character = receiver_.edge(at + skipped_, level);
      if (character >= 0) {
        serial_.receive(static_cast<std::uint8_t>(character));
      }
    }
  }
}

void TapeModem::transmit(std::int64_t now) {
  if (clock_source_ == Clock::kOwn) {
    timer_.clock(kTapeClockCounter, static_cast<int>(now - now_)); // it counts, though nothing uses it
    for (;;) {
      const std::int64_t at = (half_periods_ + 1) * kClockHz / kHalfPeriodsHz;
      if (at > now) {
        return;
      }
      ++half_periods_;
      transmit_clock(!clock_high_, at);
    }
  }
  std::int64_t at = now_;
  while (at < now) {
    const int clocks = static_cast<int>(std::min<std::int64_t>(now - at, timer_.clocks_to_change(kTapeClockCounter)));
    timer_.clock(kTapeClockCounter, clocks);
    at += clocks;
    transmit_clock(timer_.output(kTapeClockCounter), at);
  }
}

// The 8251 puts out its next bit when the clock falls. The tape gets a bit's opposite while the clock is low, and
// the bit while it is high.
void TapeModem::transmit_clock(bool high, std::int64_t at) {
  if (high == clock_high_) {
    return;
  }
  clock_high_ = high;
  if (!high) {
    ++transmit_clocks_;
    serial_.run_to(transmit_clocks_);
    data_high_ = serial_.transmit_line();
  }
  cassette_.deck().record_level(data_high_ == clock_high_, at);
}

std::uint8_t TapeModem::read(bool control) { return control ? serial_.status() : serial_.read_data(); }

void TapeModem::write(bool control, std::uint8_t value) {
  if (serial_.next_event() == INT64_MAX) {
    serial_.run_to(transmit_clocks_ + 1); // a character starts when the clock next falls
  }
  if (control) {
    serial_.write_control(value);
  } else {
    serial_.write_data(value);
  }
}

void TapeModem::sync_state(emu::StateArchive& archive) {
  archive.section("tape_modem", 1, [&] {
    serial_.sync_state(archive);
    receiver_.sync_state(archive);
    archive.sync("now", now_);
    archive.sync("skipped", skipped_);
    archive.sync("half_periods", half_periods_);
    archive.sync("transmit_clocks", transmit_clocks_);
    archive.sync("clock_high", clock_high_);
    archive.sync("data_high", data_high_);
    archive.sync("tape_high", tape_high_);
  });
}

} // namespace vitrine::cores::pmd85
