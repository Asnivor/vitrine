// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Processor Technology's cassette interface, the CUTS ("Computer Users' Tape Standard") of the Sol-20 and the 88-CUTS
// card: a UART whose serial line goes on the tape as tones, and comes back from them. The machine calls tick() with the
// tape's level at 19,200 Hz, sixteen times in a bit at 1200 baud.
//
// At 1200 baud the signal changes at the start of each bit, and for a 1 also in its middle: a cycle of 1200 Hz is a 1,
// half of one of 600 Hz a 0. At 300 baud (the Kansas City standard) a 1 is eight cycles of 2400 Hz, a 0 four of 1200
// Hz.
class CutsInterface {
public:
  static constexpr int kTicksPerSecond = 19'200;

  void reset();
  void set_slow(bool slow); // 300 baud

  void tick(bool tape_level);
  // The level that goes to the recorder. The tone of the 1s runs on while nothing is sent.
  [[nodiscard]] bool output() const { return output_; }

  // ---- the UART ----
  void write_data(std::uint8_t value);
  std::uint8_t read_data();
  [[nodiscard]] bool buffer_empty() const { return !waiting_; }
  [[nodiscard]] bool data_ready() const { return received_; }
  [[nodiscard]] bool overrun() const { return overrun_; }
  [[nodiscard]] bool framing_error() const { return framing_error_; }

  void sync_state(emu::StateArchive& archive);

private:
  void edge(int ticks);
  void receive_bit(bool bit);
  void sample_line();
  void deliver(bool stop_bit);
  void send_tick();
  [[nodiscard]] bool next_bit();

  bool slow_ = false;

  // from the tape
  bool level_ = false;
  int since_edge_ = 0;     // ticks, up to where the tape counts as silent
  bool in_middle_ = false; // the last change was a 1's second
  bool line_ = true;       // at 300 baud: what the tone says
  int sample_ticks_ = 0;
  int bit_number_ = 0; // of the character arriving: 0 none, 1 to 8 its data, 9 its stop bit
  std::uint8_t shift_in_ = 0;
  std::uint8_t data_in_ = 0;
  bool received_ = false;
  bool overrun_ = false;
  bool framing_error_ = false;

  // to the tape
  bool output_ = false;
  bool bit_out_ = true;
  int cell_tick_ = 0;
  int bits_left_ = 0; // of the character leaving
  std::uint16_t shift_out_ = 0;
  std::uint8_t data_out_ = 0;
  bool waiting_ = false;
};

} // namespace vitrine::devices
