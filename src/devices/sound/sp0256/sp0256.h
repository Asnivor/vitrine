// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// The microsequencer's data-format tables (kDataFormat, kDataFormatIndex) are from MAME
// src/devices/sound/sp0256.cpp, BSD-3-Clause, copyright-holders Joseph Zbiciak and Tim Lindner.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// General Instrument's SP0256 narrator speech processor, as fitted with the AL2 allophone ROM to the
// Amstrad SSA-1 and the Dk'tronics speech synthesiser.
//
// Speech by linear prediction: software loads an allophone number (0-63); a microsequencer runs that
// allophone's program out of the chip's 2K ROM, each instruction loading amplitude, pitch and twelve
// filter coefficients and holding them for a number of samples. The source is a pitch-period impulse
// train, or a 15-bit LFSR's noise when the period is 0, through six cascaded second-order sections. One
// sample every 312 clocks: 10 kHz at the SSA-1's 3.12 MHz, 12.8 kHz at the Dk'tronics' 4 MHz.
//
// Two handshake lines, kept apart: LRQ (load request) goes busy as an allophone is written and ready
// again as soon as the sequencer has taken it, so the next can be queued while this one speaks; SBY
// (standby) goes low with the write and rises only when the sequencer halts with nothing queued.
// Software that detects an SSA-1 by one line changing before the other depends on it.
class Sp0256 {
public:
  static constexpr int kClockDivider = 312;  // chip clocks per output sample

  // How a board has it: where in the chip's 64K of bytes `rom` begins, and which address lines the software sets.
  struct Wiring {
    int rom_at = 0x1000;               // the chip's own 2K; 0 for a board with speech ROMs besides, which gives all 64K
    std::uint8_t address_mask = 0x3F;  // the AL2 has 64 allophones
    bool buffer = false;               // an SPB640 at 1800h, from which software sends speech of its own
  };

  // `rom`: the 2048-byte AL2 ROM (the SP0256AL2 firmware), or what the wiring says.
  explicit Sp0256(std::vector<std::uint8_t> rom) : Sp0256(std::move(rom), Wiring{}) {}
  Sp0256(std::vector<std::uint8_t> rom, Wiring wiring) : rom_(std::move(rom)), wiring_(wiring) { reset(); }

  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }

  [[nodiscard]] bool load_request() const { return lrq_ready_; }  // will take another allophone now
  [[nodiscard]] bool standby() const { return sby_; }            // has stopped talking
  [[nodiscard]] bool idle() const { return halted_; }

  void reset();
  // Loads an allophone; ignored, as by the chip, while the previous one has not been taken. An idle chip
  // takes it after a short latch delay, which the caller runs before take_allophone().
  void write(std::uint8_t allophone);
  void take_allophone();
  // The SPB640: 64 words of ten bits. A word that finds it full is lost.
  [[nodiscard]] bool buffer_full() const { return buffer_used_ >= kBufferSize; }
  void write_buffer(std::uint16_t word);
  // One output sample, roughly -32768 to 32767.
  int sample();

  void sync_state(emu::StateArchive& ar);

private:
  bool filter(int& sample);
  void decode();
  int get_bits(int length);
  [[nodiscard]] int rom_byte(int address) const;
  void pick_up();
  void next_buffered();
  void micro();

  static constexpr int kBufferSize = 64;
  static constexpr int kBufferBits = 10;

  std::vector<std::uint8_t> rom_;
  Wiring wiring_;
  // the microsequencer
  std::int32_t pc_ = 0, stack_ = 0, page_ = 0, mode_ = 0;
  bool halted_ = true, lrq_ready_ = true;
  std::int32_t ald_ = 0;
  bool sby_ = true, silent_ = true, hold_pickup_ = false;
  // the filter
  std::array<std::uint8_t, 16> r_{};
  std::int32_t rpt_ = -1, cnt_ = 0, per_ = 0, amp_ = 0, rng_ = 1;
  bool interp_ = false;
  // the SPB640
  std::array<std::uint16_t, kBufferSize> buffer_{};
  std::int32_t buffer_from_ = 0, buffer_used_ = 0, buffer_bit_ = 0;
  bool reads_buffer_ = false;
  std::array<std::int16_t, 6> b_coef_{}, f_coef_{}, z0_{}, z1_{};
};

} // namespace vitrine::devices
