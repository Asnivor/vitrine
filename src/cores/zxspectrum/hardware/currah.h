// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) Nigel Barnes, Thomas Busse (MAME, BSD-3-Clause: licenses/MAME-uspeech-BSD-3-Clause.txt)
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/spectrum/uspeech.cpp (the Currah MicroSpeech: its ROM's paging, its addresses
// and the SP0256's clocks), BSD-3-Clause

#pragma once

#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::zx {

// Currah's MicroSpeech (1983): an SP0256-AL2 speech chip and a 2K ROM on the expansion port.
// - **Its ROM** (2K, seen twice over &0000-&0FFF) is paged in and out by a flip-flop that every opcode fetch from
//   &0038 toggles, and every IN from port &0038. So the 50 Hz interrupt pages it in, its own handler runs (BASIC's
//   speech: it speaks S$), and it jumps back to &0038, which pages it out and runs the Spectrum's handler.
// - **While it is paged in:** a read of &1000-&1FFF gives the chip's state on bit 0 (1 busy, 0 ready for another
//   allophone); a write to &1000-&1FFF gives the chip an allophone (its low six bits); a write to an even address in
//   &3000-&3FFF sets the low intonation (the chip clocked at 3.05 MHz), an odd one the high (3.26 MHz), as MAME
//   measured them. Writes while it is paged out go to the Spectrum's ROM, as reads do.
// - The chip runs at 3.5 MHz (MAME's 14 MHz / 4) until an intonation is chosen.
class CurrahSpeech {
public:
  static constexpr std::size_t kRomSize = 0x0800;
  static constexpr std::int64_t kResetHz = 3'500'000;
  static constexpr std::int64_t kLowHz = 3'050'000;
  static constexpr std::int64_t kHighHz = 3'260'000;

  CurrahSpeech(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> al2, std::int64_t cpu_hz);

  [[nodiscard]] bool paged() const { return paged_; }
  void on_fetch(std::uint16_t addr) {
    if (addr == 0x0038) [[unlikely]] {
      paged_ = !paged_;
    }
  }
  // IN: port &0038 toggles the paging (the ULA answers the read: the port is even)
  void on_in(std::uint16_t port) {
    if (port == 0x0038) [[unlikely]] {
      paged_ = !paged_;
    }
  }
  // &0000-&3FFF while paged: the ROM, the chip's state, else nothing driven (&FF)
  [[nodiscard]] std::uint8_t read(std::uint16_t addr, int cycle, devices::StereoSynth& out);
  [[nodiscard]] std::uint8_t peek(std::uint16_t addr) const;  // (the ROM; the state as last run)
  void write(std::uint16_t addr, std::uint8_t value, int cycle, devices::StereoSynth& out);

  void end_frame(int frame_cycles, devices::StereoSynth& out) { chip_.end_frame(frame_cycles, out); }
  void reset();
  void sync_state(emu::StateArchive& ar);

private:
  std::array<std::uint8_t, kRomSize> rom_{};
  devices::Sp0256Clocked chip_;
  bool paged_ = false;
  std::int64_t clock_ = kResetHz;
};

} // namespace vitrine::cores::zx
