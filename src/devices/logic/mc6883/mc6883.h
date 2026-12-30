// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mc6883.c and src/mc6883.h (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later),
// whose VDG address counters reflect Stewart Orchard's research for the SAMx4 reproduction
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A class without delegates (the
// owner renders the VDG before a display register changes: display_register()), savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6883 / SN74LS783 Synchronous Address Multiplexer, the memory and timing heart of the Dragon and
// the Tandy Color Computer 1 and 2 (README.md):
// - **Address decode:** each CPU cycle's S (the select lines: 0 RAM, 1 and 2 the ROMs at &8000 and &A000, 3 the
//   cartridge's ROM at &C000, 4-6 the I/O pages &FF00, &FF20, &FF40, 7 nothing), the RAM's row and column and
//   RAS0/RAS1, for every memory size (4K, 16K, 64K) and both map types (TY 0: 32K RAM and 32K ROM; TY 1: 64K of
//   RAM, the Dragon 64's and the CoCo's 64K mode).
// - **The control register** at &FFC0-&FFDF (a write to the even address clears a bit, the odd one sets it):
//   V (the VDG's addressing mode), F (the display's base, bits 9-15), P (the page bit), R (the MPU rate), M
//   (memory size), TY (map type).
// - **The CPU's clock:** a cycle's length in 14.31818 MHz ticks (16 slow, 8 fast), with the interleave against
//   the VDG's fetches: R = 1 (the "address-dependent" rate, POKE 65495,0) runs ROM and I/O other than &FF0x fast
//   and RAM slow; R = 2 or 3 runs everything fast (the VDG then sees what the CPU addressed).
// - **The video address counter**, with its dividers for each V mode and the glitches a mode change mid-frame
//   gives (Stewart Orchard's research; XRoar's model).
class Mc6883 {
public:
  // The SAM's outputs for the cycle mem_cycle() decoded.
  std::uint8_t S = 0;
  unsigned Zrow = 0, Zcol = 0;  // the CPU's RAM address
  unsigned Vrow = 0, Vcol = 0;  // the video address (vdg_bytes)
  bool nWE = true;
  bool RAS0 = false, RAS1 = false;

  Mc6883();
  void reset();
  // Decodes one CPU cycle: returns its length in 14.31818 MHz ticks. A write to the control register takes
  // effect here, so the owner renders the display first when display_register() says it matters.
  int mem_cycle(bool rnw, std::uint16_t a);
  // Whether a write here may change the display (V or F): the owner brings the VDG up to now first.
  [[nodiscard]] static bool display_register(bool rnw, std::uint16_t a) {
    return !rnw && (a & 0xFFE0) == 0xFFC0 && (a <= 0xFFC5 || (a >= 0xFFDA && a <= 0xFFDD));
  }
  // The S a cycle would have, without its side effects (tools, the debugger's memory view).
  [[nodiscard]] unsigned decode(bool rnw, std::uint16_t a) const;
  // The RAM row and column (and which of RAS0/RAS1) a CPU access to `a` would reach, without side effects:
  // for tools, which read RAM the way the CPU would. False when `a` isn't RAM.
  [[nodiscard]] bool ram_address(std::uint16_t a, unsigned& row, unsigned& col, bool& ras1) const;

  // The VDG's horizontal and field sync (the counters clear at each).
  void vdg_hsync(bool level);
  void vdg_fsync(bool level);
  // `nbytes` of video wanted: Vrow/Vcol are where they start; returns how many are there before the next
  // 16-byte boundary (call again for the rest).
  int vdg_bytes(int nbytes);

  // The control register as one 16-bit value (V 0-2, F 3-9, P 10, R 11-12, M 13-14, TY 15).
  [[nodiscard]] std::uint16_t register_value() const;
  void set_register(std::uint16_t v);
  [[nodiscard]] bool map_type() const { return TY_; }
  [[nodiscard]] unsigned rate() const { return R_; }
  [[nodiscard]] unsigned vmode() const { return V_; }
  [[nodiscard]] std::uint16_t display_base() const { return F_; }

  void sync_state(emu::StateArchive& ar);

private:
  enum Counter { B15_5 = 0, YDIV4, YDIV3, YDIV2, B4, XDIV3, XDIV2, B3_0, Ground, kCounters };
  struct VCounter {
    std::uint16_t value = 0;
    bool input = false, output = false;
    std::uint16_t val_mod = 0, out_mask = 0;
    int input_from = -1;
  };

  void vcounter_update(int i);
  void vcounter_set(int i, int val);
  void vcounter_reset(int i);
  void update_from_register();
  [[nodiscard]] unsigned translate_row(unsigned a) const {
    return (a & ram_row_mask_) | ((a & ram_ras1_bit_) == 0 ? ram_ras1_ : 0);
  }
  [[nodiscard]] unsigned translate_col(unsigned a) const {
    return ((a >> ram_col_shift_) & ram_col_mask_) | ((a & ram_ras1_bit_) == 0 ? ram_ras1_ : 0);
  }

  // the control register
  unsigned V_ = 0;
  std::uint16_t F_ = 0;
  bool P_ = false;
  unsigned R_ = 0, M_ = 0;
  bool TY_ = false;
  // timing
  bool mpu_rate_fast_ = false, running_fast_ = false, extend_slow_cycle_ = false;
  // the address multiplexer
  std::uint16_t ram_row_mask_ = 0x7F, ram_col_mask_ = 0x3F, ram_ras1_bit_ = 0x1000, ram_ras1_ = 0x80, ram_page_bit_ = 0;
  std::uint8_t ram_col_shift_ = 6;
  // the video counter
  unsigned Vprev_ = 0;
  int clr_mode_ = 0;
  std::array<VCounter, kCounters> vc_{};
};

} // namespace vitrine::devices
