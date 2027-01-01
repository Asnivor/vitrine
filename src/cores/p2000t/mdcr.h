// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Erwin Jansen
// Derived from: MAME @ db241df3f0 src/devices/machine/mdcr.cpp, mdcr.h (the Philips MDCR220 mini digital cassette
//               recorder: its transport, phase decoder, ports and recording) and
//               src/lib/formats/p2000t_cas.cpp (the .cas tape waveform)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//               The tape is a list of Vitrine TapeBlocks timed in 3.5 MHz T-states; the phase decoder
//               runs in integer 1/35 MHz time units (10 to a tape T-state, 14 to a CPU cycle).

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::p2000t {

// Reads a P2000T .cas image: 1280-byte records, each a 256-byte snapshot of the machine's system
// variables (its header at +0x30) and a 1024-byte data block at +0x100. The tape waveform is MAME's:
// a one-second beginning-of-tape gap, then per block a 515 ms gap, the mark AA 00 00 AA, an 85 ms gap,
// the data record (sync AA, 32-byte header, 1024 data bytes, 2-byte checksum, post sync AA) and a
// 155 ms gap; a 1.8 s end-of-tape gap follows the last block. Bits are phase encoded at 84 us a half
// (bit 1 high then low, bit 0 low then high).
[[nodiscard]] std::vector<devices::TapeBlock> read_p2000t_cas(std::span<const std::uint8_t> image,
                                                             const std::string& name);

// A blank tape for recording: a single long silent block (300 seconds).
[[nodiscard]] std::vector<devices::TapeBlock> blank_tape_blocks();

// The Philips MDCR220 mini digital cassette recorder built into the P2000T and P2000M. The ROM drives
// it through port &10 (bit 0 the write data, bit 1 the write strobe, bit 2 reverse, bit 3 forward) and
// reads port &20 (bits 3-7: write enabled, cassette in place, begin/end of tape, read clock and read
// data). The tape is a square-wave signal; a phase decoder turns its transitions into bits, each new
// bit flipping the read clock and putting the bit on the read data line.
class Mdcr {
public:
  // Time units: 1/35 MHz. A tape T-state is 10 units, a 2.5 MHz CPU cycle 14 units.
  static constexpr std::int64_t kUnitsPerSecond = 35'000'000;
  static constexpr std::int64_t kUnitsPerTstate = 10;
  static constexpr std::int64_t kUnitsPerCpuCycle = 14;

  Mdcr();

  // ---- media ----
  void load(std::vector<devices::TapeBlock> blocks, int64_t now_units);
  void eject(int64_t now_units);
  [[nodiscard]] bool loaded() const { return loaded_; }
  [[nodiscard]] const std::vector<devices::TapeBlock>& blocks() const { return blocks_; }
  [[nodiscard]] bool write_enabled() const { return loaded_; }
  // True once the ROM has recorded a block onto the tape since it was loaded (or last cleared).
  [[nodiscard]] bool dirty() const { return dirty_; }
  void clear_dirty() { dirty_ = false; }

  // ---- the ROM's port lines ----
  void wda(int state) { wda_ = state != 0; }
  void wdc(int state, int64_t now_units);
  void rev(int state, int64_t now_units);
  void fwd(int state, int64_t now_units);
  // Port &20's input bits (the top five bits; the low three are the printer and strap).
  [[nodiscard]] std::uint8_t port_input(int64_t now_units);

  // ---- the transport controls (TapeDeckStatus) ----
  void manual_play(int64_t now_units);
  void manual_stop(int64_t now_units);
  void manual_rewind(int64_t now_units);
  void manual_record(int64_t now_units);
  void seek_block(std::size_t index, int64_t now_units);
  [[nodiscard]] bool motor_on() const { return motor_on_; }
  [[nodiscard]] bool recording() const { return recording_; }
  [[nodiscard]] bool record_armed() const { return record_armed_; }
  [[nodiscard]] int current_block() const;
  [[nodiscard]] double position_seconds() const { return static_cast<double>(position_) / kUnitsPerSecond; }
  [[nodiscard]] double length_seconds() const { return static_cast<double>(length_) / kUnitsPerSecond; }
  [[nodiscard]] const std::vector<std::int64_t>& block_starts() const { return block_starts_; }

  // ---- running ----
  // Brings the transport and phase decoder up to `now_units`.
  void advance_to(int64_t now_units);
  // Loader acceleration: moves the tape on (processing every transition and bit as in real time) until
  // the read clock flips, so a waiting polling loop sees the next bit at once. It moves at most
  // `max_units` of tape (rolling back if the flip is further off) and returns true if the clock flipped.
  bool fast_forward_until_rdc_change(int64_t now_units,
                                     int64_t max_units = std::numeric_limits<std::int64_t>::max());
  [[nodiscard]] bool at_end_or_start(int64_t now_units);
  [[nodiscard]] bool tape_level(int64_t now_units);

  void sync_state(emu::StateArchive& ar);
private:
  // The Philips MDCR220's phase decoder (MAME's mdcr_device::phase_decoder), in integer time units.
  class PhaseDecoder {
  public:
    PhaseDecoder() { reset(); }

    void reset();
    [[nodiscard]] bool pull_bit();
    // `state` is the signal's level now, `delay` the tape distance since the previous call.
    bool signal(bool state, int64_t delay);
    [[nodiscard]] bool within_tolerance(int64_t x, int64_t y) const;
    [[nodiscard]] bool synced() const { return needs_sync_ == 0; }
    [[nodiscard]] bool state_is(bool state) const { return last_signal_ == state; }
    [[nodiscard]] int64_t current_clock() const { return current_clock_; }
    [[nodiscard]] int64_t clock_period() const { return clock_period_; }
    [[nodiscard]] int64_t units_to_timeout() const;

    bool last_signal_ = false;
    int needs_sync_ = kSyncBits;
    std::uint8_t bit_queue_ = 0;
    std::uint8_t bit_place_ = 0;
    std::int64_t current_clock_ = 0;
    std::int64_t clock_period_ = 0;

  private:
    static constexpr int kSyncBits = 7;
    static constexpr int kQueueDelay = 2;

    void add_bit(bool bit);
    bool sync_signal(bool state);
  };

  struct Run {
    std::int64_t start = 0;
    std::int64_t end = 0;
    bool level = false;
  };

  void rebuild_runs();
  void forward_transport(int64_t now_units);
  void reverse_transport(int64_t now_units);
  void stop_transport(int64_t now_units);
  bool fwd_effective() const { return fwd_bit_ || manual_fwd_; }
  bool rev_effective() const { return !fwd_effective() && (rev_bit_ || manual_rev_); }
  [[nodiscard]] bool read_clock() const;
  [[nodiscard]] bool read_data() const;
  void new_bit();
  void write_bit(bool value, int64_t now_units);
  void finish_recording(int64_t now_units);
  void add_recorded_run(int64_t relative_units, bool level);

  // The tape as a waveform. Runs cover [0, length_) without gaps.
  std::vector<devices::TapeBlock> blocks_;
  std::vector<Run> runs_;
  std::vector<std::int64_t> block_starts_;  // in units, one per block, then the tape end
  std::int64_t length_ = 0;
  std::int64_t position_ = 0;
  std::int64_t last_time_ = 0;
  bool loaded_ = false;
  bool dirty_ = false;

  // transport
  bool fwd_bit_ = false;
  bool rev_bit_ = false;
  bool manual_fwd_ = false;
  bool manual_rev_ = false;
  bool motor_on_ = false;
  bool moving_fwd_ = true;
  bool line_fwd_ = false;
  bool record_armed_ = false;
  std::int64_t fwd_pulse_time_ = 0;
  bool fwd_pulse_seen_ = false;

  // recording
  bool recording_ = false;
  bool wda_ = false;
  bool rec_level_ = false;
  std::int64_t rec_start_pos_ = 0;
  std::int64_t rec_last_change_ = 0;  // units into the recording
  std::int64_t rec_emitted_tstates_ = 0;
  devices::TapeBlock rec_block_;

  // the read flip-flops and phase decoder
  bool rdc_ = false;
  bool rda_ = false;
  PhaseDecoder decoder_;
};

} // namespace vitrine::cores::p2000t
