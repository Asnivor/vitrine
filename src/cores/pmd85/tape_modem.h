// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::pmd85 {

// Characters out of a phase-encoded signal: a 1 is low then high, a 0 high then low, so there is always an edge in the
// middle of a bit. An edge at least three quarters of a bit after the last such one is the next.
class PhaseReceiver {
public:
  explicit PhaseReceiver(int bit_clocks) : least_(bit_clocks * 3 / 4) {}

  // The signal went to `level`. Returns a character if that was its first stop bit, or -1.
  int edge(std::int64_t clock, bool level);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kIdle = -1;
  static constexpr int kDataBits = 8;

  int least_;
  std::int64_t last_ = 0; // the last bit's middle
  int bit_ = kIdle;       // of the character being received
  bool ready_ = false;    // the line has been high since the last character
  std::uint8_t shift_ = 0;
};

// The serial chip and what is between it and the cassette. All the models write a tape with the 8251's data combined
// with its clock. The PMD 85-1 and the Alfa recover the clock of a tape they read and give the 8251 its bits; the later
// models put the signal on its DSR input, and their programs time the edges.
class TapeModem {
public:
  enum class Clock : std::uint8_t {
    kOwn,   // 1200 Hz from the video chain; reads through the 8251
    kTimer, // the 8253's second counter; reads through DSR
  };

  TapeModem(Clock clock, Cassette& cassette, devices::I8253& timer);

  // The 8251 alone is reset; the clocks run on.
  void reset() { serial_.reset(); }

  // Everything up to `now`, on the CPU's clock. Call it before anything touches the deck or the timer.
  void catch_up(std::int64_t now);
  // The deck was moved on this many clocks by itself, short of an edge.
  void tape_skipped(std::int64_t clocks) { skipped_ += clocks; }

  [[nodiscard]] std::uint8_t read(bool control);
  void write(bool control, std::uint8_t value);
  // A character has come that the program hasn't read.
  [[nodiscard]] bool receive_ready() const { return serial_.receive_ready(); }

  void sync_state(emu::StateArchive& archive);

private:
  void listen(std::int64_t now);
  void transmit(std::int64_t now);
  void transmit_clock(bool high, std::int64_t at);

  Clock clock_source_;
  Cassette& cassette_;
  devices::I8253& timer_;
  devices::I8251 serial_;
  PhaseReceiver receiver_;
  std::int64_t now_ = 0;
  std::int64_t skipped_ = 0;       // clocks taken out of the tape
  std::int64_t half_periods_ = 0;  // of the clock from the video chain
  std::int64_t transmit_clocks_ = 0;
  bool clock_high_ = true;
  bool data_high_ = true;
  bool tape_high_ = false;
};

} // namespace vitrine::cores::pmd85
