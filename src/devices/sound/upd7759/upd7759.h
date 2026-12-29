// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Mike Balfour, Howie Cohen, Olivier Galibert, Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/sound/upd7759.cpp (the states, their lengths and the ADPCM tables)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's uPD7759 speech chip: 4-bit ADPCM at up to 160,000 samples a second divided by 1 to 64, from its own ROM or a
// byte at a time from the computer.
//
// Standing alone, it plays the message whose number is written to it. With /MD low it is a slave: it asks for each byte
// of the same data with a pulse on /DRQ, and the computer must have written it by the time the chip looks.
class Upd7759 {
public:
  static constexpr int kClockHz = 640'000;
  static constexpr std::size_t kBankBytes = 0x20000; // what its 17 address lines reach

  // The clock that run_to() counts in, which is also the synth's.
  void set_clock(int ticks_per_second) { ticks_per_second_ = ticks_per_second; }
  // Must outlive the chip.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  void set_volume(int percent) { volume_ = percent; }
  void reset();

  // Makes the sound up to `time`, in ticks from the start of the frame. Call it before anything below.
  void run_to(int time, StereoSynth& synth);
  // Starts the next frame's count.
  void end_frame(int time, StereoSynth& synth);
  // Ticks until the chip next does something, or a large number when it is silent.
  [[nodiscard]] int ticks_to_event() const;

  // The data port with a pulse on /ST: a message's number, or a slave's next byte.
  void write(std::uint8_t value);
  // The /MD pin low, or high again.
  void set_slave(bool slave);
  // The ROM's address lines that the chip hasn't.
  void set_bank(int bank) { bank_ = bank; }
  // /BUSY low.
  [[nodiscard]] bool busy() const { return state_ != State::Idle; }

  // The end of a /DRQ pulse, in slave mode: a byte is wanted.
  [[nodiscard]] bool take_request() {
    const bool wanted = request_edge_;
    request_edge_ = false;
    return wanted;
  }

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t {
    Idle,
    DropRequest,
    Start,
    FirstRequest,
    LastSample,
    Dummy1,
    AddressHigh,
    AddressLow,
    Dummy2,
    BlockHeader,
    NibbleCount,
    HighNibble,
    LowNibble,
  };

  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t offset) const;
  // The next byte of the message: the ROM's at `offset`, or what the computer wrote.
  [[nodiscard]] std::uint8_t fetch(std::uint32_t offset) const { return slave_ ? written_ : rom_byte(offset); }
  [[nodiscard]] std::uint8_t next_byte();
  void advance_state();
  void read_header();
  void decode(int nibble);
  void output(int time, StereoSynth& synth);

  int ticks_per_second_ = 1;
  int volume_ = 100;
  std::span<const std::uint8_t> rom_;

  int time_ = 0;            // where the last run_to() got to in this frame
  std::int64_t phase_ = 0;  // since the chip's last clock edge, in ticks times its clock
  int level_ = 0;           // the output as the synth has it
  int bank_ = 0;

  State state_ = State::Idle;
  State after_request_ = State::Idle;
  int clocks_left_ = 0;
  int clocks_after_request_ = 0;
  bool slave_ = false;      // the mode it is in
  bool slave_pin_ = false;  // the pin, which it looks at when idle
  bool request_edge_ = false;

  std::uint8_t written_ = 0;
  std::uint8_t message_ = 0;
  std::uint8_t last_message_ = 0;
  std::uint8_t header_ = 0;
  bool header_seen_ = false; // one that isn't 0, so that a 0 ends the message
  int rate_ = 0;             // the sample rate's divisor
  int nibbles_left_ = 0;
  int repeats_ = 0;
  std::uint32_t offset_ = 0;
  std::uint32_t repeat_offset_ = 0;
  std::uint8_t data_ = 0;
  int step_ = 0;
  int sample_ = 0;
};

} // namespace vitrine::devices
