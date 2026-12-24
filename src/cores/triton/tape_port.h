// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::triton {

// The Triton's cassette interface: an AY-5-1013 UART and a modem of tones, 2400 Hz for a one and 1200 Hz for a zero, at
// 300 bits a second. A character is a start bit, eight of data and two stop bits.
//
// It is brought up to the CPU's time when the program looks at it and once a frame, and after every instruction while the
// tape moves.
class TapePort {
public:
  TapePort(Cassette& cassette, int clock_hz);

  void reset();
  void advance(std::int64_t now);

  // The UART, once it has been brought up to date.
  void transmit(std::uint8_t value);
  std::uint8_t receive();
  [[nodiscard]] std::uint8_t peek() const { return received_; }
  // DAV, PE, FE, OR and TBMT, from bit 0. The parity isn't used.
  [[nodiscard]] std::uint8_t status() const;

  void sync_state(emu::StateArchive& archive);

private:
  void half_wave();       // the transmitter's clock, 4800 Hz
  void next_sent_bit();
  void sample(std::int64_t now); // the receiver's, faster
  void receive_bit(bool level);
  [[nodiscard]] std::int64_t time_of(std::int64_t count, int rate) const;

  Cassette& cassette_;
  int clock_hz_;

  // Counts since the start, which give the two clocks their times.
  std::int64_t half_waves_ = 0;
  std::int64_t samples_ = 0;

  std::uint8_t waiting_ = 0;
  bool is_waiting_ = false;
  int sending_ = 0;    // the bits still to go, the next at the bottom
  int bits_left_ = 0;
  int waves_left_ = 0; // of this bit
  bool sent_bit_ = true;
  bool second_half_ = false; // of a half wave of the low tone
  bool output_ = false;

  bool input_ = false;
  std::int64_t last_edge_ = 0;
  bool line_ = true;    // what the modem makes of the tones
  int receiving_ = -1;  // the next bit, or -1 while there is no character
  int until_bit_ = 0;   // samples
  std::uint8_t shifter_ = 0;
  std::uint8_t received_ = 0;
  bool available_ = false;
  bool framing_error_ = false;
  bool overrun_ = false;
};

} // namespace vitrine::cores::triton
