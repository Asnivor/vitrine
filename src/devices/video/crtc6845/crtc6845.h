// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Technical information from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System
// (CC BY-NC-ND): facts only, cited by section (ACCC n.n); none of its text is reproduced.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The 6845 cathode ray tube controller, in the five variants the CPC range shipped with (the CPC
// community's type numbers), and usable by any machine built round a 6845 (the BBC Micro's is a type 0
// or 2 part):
//
//   type 0  Hitachi HD6845S, UMC UM6845
//   type 1  UMC UM6845R (1-A; 1-B, the same part honouring RFD#10, is Type1B)
//   type 2  Motorola MC6845
//   type 3  Amstrad AMS40489 (the Plus range's and GX4000's ASIC)
//   type 4  Amstrad AMS40041 / AMS40226 (the cost-down 464 and 6128's pre-ASIC)
//   SY6545-1  Synertek's 6845 work-alike with the light-pen/update-address registers (the Microbee's)
//
// One frame engine runs every type; what differs is a set of behaviours chosen per type when the chip
// is made (flags), and a handful of hooks that switch on the type. No virtual calls: clock() runs once
// a microsecond. The machine is told of HSYNC and VSYNC edges, of the HSYNC's last character, and asked
// for a Plus ASIC's split-screen address, through `Listener`, which must provide:
//
//   void crtc_hsync_on(); void crtc_hsync_off(); void crtc_vsync_on(); void crtc_vsync_off();
//   void crtc_hsync_final_character();
//   int crtc_split_address(int c4, int c9);   // -1: not the split line
//   bool crtc_has_split() const;              // a split screen exists (the Plus ASIC)
template <class Listener>
class Crtc6845 {
public:
  enum class Type : int { Type0 = 0, Type1 = 1, Type2 = 2, Type3 = 3, Type4 = 4, Type1B = 5, Sy6545 = 6 };

  Crtc6845(Type type, Listener& listener) : type_(type), l_(listener) { configure(); }

  // The type number: 0-4 (1-B reads as 1).
  [[nodiscard]] int crtc_type() const { return type_ == Type::Type1B ? 1 : static_cast<int>(type_); }
  [[nodiscard]] Type type() const { return type_; }

  // ---- pins ----
  [[nodiscard]] bool hsync() const { return s_.hsync; }
  [[nodiscard]] bool vsync() const { return s_.vsync; }
  [[nodiscard]] bool disptmg() const { return s_.disptmg; }
  [[nodiscard]] bool cudisp() const { return s_.cudisp; }
  // The CLK input as the Gate Array presents it: A0 of the video fetch address.
  void set_clk(bool v) { s_.clk = v; }
  [[nodiscard]] bool get_clk() const { return s_.clk; }

  // The video fetch address as the CPC's Gate Array wires it: MA13-12 to A15-14, RA2-0 to A13-11,
  // MA9-0 to A10-1, CLK to A0. The Plus's vertical soft scroll adds to the raster address.
  [[nodiscard]] std::uint16_t ma_address() const {
    const int ra = raster_address() + s_.soft_scroll_rows;
    return static_cast<std::uint16_t>((s_.clk ? 1 : 0) | ((s_.ma & 0x3FF) << 1) | ((ra & 0x07) << 11) | ((s_.ma & 0x3000) << 2));
  }

  // A later work-alike of types 1 and 2 whose rows, and the registers that count them, have eight bits where the 6845's
  // have seven (the Tandy 1000 TL's video chip). Fixed per instance, not state.
  void set_eight_bit_rows() { row_mask_ = 0xFF; }
  // The Plus ASIC's vertical soft scroll (SSCR bits 6-4); 0 elsewhere.
  void set_soft_scroll_rows(int rows) { s_.soft_scroll_rows = rows; }
  // The second byte of the current character is border though DISPTMG is on (ACCC 17.6.2, 18.3.2).
  [[nodiscard]] bool border_on_second_byte() const { return s_.border_on_second_byte; }
  // Set by the machine while a block output (OUTI and its kin) writes the CRTC.
  void set_write_is_block_out(bool v) { s_.write_is_block_out = v; }

  // The Compendium's counters, for tooling and tests.
  [[nodiscard]] int c0() const { return hcc(); }
  [[nodiscard]] int c4() const { return vcc(); }
  [[nodiscard]] int c9() const { return vlc(); }
  [[nodiscard]] int vma() const { return s_.ma; }
  // The raster address presented with the video pointer (C9, or C9 and the field in interlace video mode).
  [[nodiscard]] int ra() const { return s_.ra; }
  [[nodiscard]] std::uint8_t reg(int r) const { return regs_[static_cast<std::size_t>(r & 31)]; }

  // Characters between the address the CRTC is on as a pixel is drawn and the address its light pen
  // latch takes for it (fitted against the Trojan Light Phazer's games, as Caprice32 found +4).
  static constexpr int kLightPenDelayCharacters = 4;
  void light_pen_strobe() {
    const int address = (s_.ma + kLightPenDelayCharacters) & 0x3FFF;
    regs_[16] = static_cast<std::uint8_t>(address >> 8);
    regs_[17] = static_cast<std::uint8_t>(address);
    if (is_type1()) {
      s_.status |= 1 << 6;  // the UM6845R reports a strobe in status bit 6; reading R16 or R17 clears it
    }
  }

  // ---- direct register access, for machines that decode the chip themselves ----
  void write_index(int value) { s_.address_register = static_cast<std::uint8_t>(value & 0x1F); }
  [[nodiscard]] int index() const { return s_.address_register & 0x1F; }
  void write_data(int value) {
    const int r = s_.address_register & 0x1F;
    const int previous = regs_[static_cast<std::size_t>(r)];
    write_register(value);
    on_register_written(r, previous);
  }
  [[nodiscard]] int read_data() {
    int data = 0;
    read_register(data);
    return data;
  }
  [[nodiscard]] std::uint8_t status_read() {
    int data = 0;
    read_status(data);
    return static_cast<std::uint8_t>(data);
  }

  // The SY6545-1's light pen input (the Microbee wires the keyboard matrix to it): a strobe latches
  // the address and sets status bit 6; reading R16 or R17 clears it. The update-address registers
  // (R18/R19) are the address the machine is then to present to the keyboard.
  void assert_light_pen(std::uint16_t address) {
    if (type_ != Type::Sy6545) {
      return;
    }
    regs_[16] = static_cast<std::uint8_t>((address >> 8) & 0x3F);
    regs_[17] = static_cast<std::uint8_t>(address & 0xFF);
    s_.status |= 0x40;
  }
  void clear_light_pen() { s_.status &= static_cast<std::uint8_t>(~0x40); }
  [[nodiscard]] std::uint16_t update_address() const {
    return static_cast<std::uint16_t>(((regs_[18] & 0x3F) << 8) | regs_[19]);
  }

  // ---- the port: bit 14 low selects it; bits 9-8 the function ----
  // An IN: true if the CRTC drives the bus (result set).
  bool read_port(std::uint16_t port, int& result) {
    const int upper = port >> 8;
    if ((upper & 0x40) != 0) {
      return false;
    }
    if ((upper & 0x02) != 0 && (upper & 0x01) == 0) {
      return read_status(result);
    }
    if ((upper & 3) == 3) {
      return read_register(result);
    }
    result = 0;
    return false;
  }
  // An OUT.
  void write_port(std::uint16_t port, int value) {
    const int upper = port >> 8;
    if ((upper & 0x40) != 0) {
      return;
    }
    switch (upper & 3) {
    case 0: s_.address_register = static_cast<std::uint8_t>(value & 0x1F); break;
    case 1: {
      const int r = s_.address_register & 0x1F;
      const int previous = regs_[static_cast<std::size_t>(r)];
      write_register(value);
      on_register_written(r, previous);
      break;
    }
    default: break;
    }
  }

  // RESET: the counters clear on the next clock; the registers are untouched.
  void reset() { s_.in_reset = 1; }
  // Power-on: the registers clear as well.
  void hard_reset() {
    regs_.fill(0);
    s_.status = is_type1() ? 0x40 : 0;
    s_.address_register = 0;
    reset();
  }

  // One CRTC character (1 MHz).
  void clock();

  void sync_state(emu::StateArchive& ar);

private:
  enum class AdjustC4Mode : int { OnceOnly, PerCharacterRow, Frozen };
  enum class PointerReloadRule : int { AtFrameStart, WhileC4IsZero, AtR1OnLastLine };
  static constexpr int R0 = 0, R1 = 1, R2 = 2, R3 = 3, R4 = 4, R5 = 5, R6 = 6, R7 = 7, R8 = 8, R9 = 9, R10 = 10, R11 = 11,
                       R12 = 12, R13 = 13, R14 = 14, R15 = 15, R16 = 16, R17 = 17, R18 = 18, R19 = 19;

  // Everything that counts, in one place: a CRTC 1 block output's R0 can be taken "before the wrap" by
  // putting this back as it was (the register file is not part of it).
  struct State {
    bool clk = false;
    bool hsync = false, vsync = false, disptmg = false, cudisp = false;
    int ma = 0, ra = 0;
    std::uint8_t address_register = 0;
    std::uint8_t status = 0;
    int hcc = 0, hsc = 0, vcc = 0, vsc = 0, vlc = 0, vtac = 0, cfc = 0;
    int in_reset = 0;
    bool latch_hdisp = false, latch_vdisp = false;
    int soft_scroll_rows = 0;
    bool write_is_block_out = false;
    bool border_on_second_byte = false;
    // the engine
    bool c0_wrapped_at_r0 = false;
    bool r6_conflict = false, first_line_of_frame = false;
    bool last_line = false, adjust = false, adjust_c4_done = false, adjust_overflowing = false;
    bool interlace_parity_owes = false, interlacing_at_frame_start = false, on_interlace_line = false;
    bool parity_frame_odd = false, parity_r6_odd = false, parity_c9_odd = false;
    bool vma_from_start_address = true, rfd_parity_in_c9_test = false;
    bool stored_at_r1 = false;
    int ma_prime_before_r1_store = 0;
    bool vma_from_start_address_before_r1_store = false;
    bool rfd_parity_locked = false, rfd_parity_latched = false, rfd_parity_odd = false;
    bool last_line_enlarged = false, mid_vsync_owed = false, parity_frame_odd_before = false;
    bool display_unskewed = false;
    int display_history = 0;
    // the cursor: its last three characters (for R8's cursor skew) and the fields counted for its blink
    int cursor_history = 0;
    int fields = 0;
    bool r1_met_this_line = false;
    bool vsync_latched = false;
    int lines_since_vsync = 1000;
    bool border_r6 = false, r6_zero_at_frame_start = false;
    int ma_prime = 0;
    bool line_reached_c0_two = false, previous_line_reached_c0_two = true, counters_managed_at_line_end = true;
    bool adjust_held = false, hsync_ended_this_character = false;
    int frame_start_split = -1;
    bool vsync_line_uncounted = false;
    int vsync_latch_c4 = 0;
    bool ghost_vsync = false;
    // CRTC 0
    bool t0_adjust_latched = false, t0_c9_managed = true, t0_ivm_status = false, t0_frozen_c4_spent = false;
    bool t0_r0_growth_overflow = false, t0_r0_runaway = false;
    // CRTC 2
    int t2_c9_ivm = 0, t2_c9_at_line_end = 0;
    bool t2_repeat_line_zero = false, t2_additional_line_cancelled = false, t2_overrunning = false;
    bool t2_last_line_management = true, t2_previous_last_line = false, t2_hsync_at_line_start = false;
    bool t2_ignored_write_this_line = false;
  };

  // ---- the per-type behaviours (set once from the type) ----
  struct Traits {
    bool zero_hsync_width_suppresses_hsync = true;
    bool c9_can_overflow = true;
    bool has_c5_counter = false;
    bool r5_zero_holds_adjustment = false;
    bool adjust_lines_store_pointer = true;
    bool vsync_requires_line_start = false;
    bool adjust_c4_needs_row_end = false;
    bool r1_write_meets_current_character = true;
    bool r1_write_stores_pointer = true;
    bool border_byte_at_r0 = false;
    bool block_out_r0_counts_at_the_wrap = false;
    bool has_vsync_reentry_protection = true;
    bool vsync_ghosts_during_hsync = false;
    bool border_off_suppressed_during_hsync = false;
    bool overflow_wrap_authorises_display = true;
    bool allows_contiguous_hsync = true;
    bool hsync_overflow_shows_an_edge = false;
    bool zero_r6_forces_border = false;
    bool zero_r6_is_a_conflict_on_the_first_line = false;
    bool has_skew_functions = false;
    bool lowered_skew_counts_at_once = true;
    AdjustC4Mode adjust_c4 = AdjustC4Mode::PerCharacterRow;
    PointerReloadRule pointer_rule = PointerReloadRule::AtFrameStart;
    bool interlace_line_uses_parity_r6 = false;
    bool parity_frame_toggles = false;
    bool adjustment_counter_overflows = true;
    bool interlace_line_is_whole_adjustment = true;
    bool r5_written_on_interlace_line_overflows = true;
    bool mid_vsync_decided_live = true;
    bool uses_asic_ivm_counting = false;
    bool uses_ivm_line_counting = false;
    bool vsync_jit_skips_starting_line = false;
    bool r7_write_waits_for_mid_vsync = false;
    bool vsync_needs_preceding_line_length = false;
    bool vsync_counts_on_line_wrap = false;
    int vsync_jit_first_count = 0;
    bool supports_rfd10 = false;
  };

  void configure() {
    Traits t;
    switch (type_) {
    case Type::Type0:
      t.adjust_c4 = AdjustC4Mode::OnceOnly;
      t.has_skew_functions = true;
      t.border_byte_at_r0 = true;
      t.zero_r6_is_a_conflict_on_the_first_line = true;
      t.overflow_wrap_authorises_display = false;
      t.interlace_line_uses_parity_r6 = true;
      t.allows_contiguous_hsync = false;
      t.vsync_needs_preceding_line_length = true;
      t.vsync_jit_skips_starting_line = true;
      break;
    case Type::Type1:
    case Type::Type1B:
      t.has_c5_counter = true;
      t.r5_zero_holds_adjustment = true;
      t.hsync_overflow_shows_an_edge = true;
      t.vsync_jit_first_count = 1;
      t.vsync_jit_skips_starting_line = true;
      t.vsync_counts_on_line_wrap = true;
      t.block_out_r0_counts_at_the_wrap = true;
      t.pointer_rule = PointerReloadRule::WhileC4IsZero;
      t.zero_r6_forces_border = true;
      t.uses_ivm_line_counting = true;
      t.parity_frame_toggles = true;
      t.r7_write_waits_for_mid_vsync = true;
      t.supports_rfd10 = type_ == Type::Type1B;
      break;
    case Type::Type2:
    case Type::Sy6545:
      t.zero_hsync_width_suppresses_hsync = false;
      t.has_c5_counter = true;
      t.border_byte_at_r0 = true;
      t.zero_r6_is_a_conflict_on_the_first_line = true;
      t.vsync_ghosts_during_hsync = true;
      t.border_off_suppressed_during_hsync = true;
      t.interlace_line_uses_parity_r6 = true;
      t.r5_written_on_interlace_line_overflows = false;
      t.adjust_c4_needs_row_end = true;
      t.r1_write_stores_pointer = false;
      t.r7_write_waits_for_mid_vsync = true;
      t.pointer_rule = PointerReloadRule::AtR1OnLastLine;
      break;
    case Type::Type3:
    case Type::Type4:
      t.zero_hsync_width_suppresses_hsync = false;
      t.c9_can_overflow = false;
      t.uses_asic_ivm_counting = true;
      t.parity_frame_toggles = true;
      t.vsync_requires_line_start = true;
      t.adjust_lines_store_pointer = false;
      t.lowered_skew_counts_at_once = false;
      t.r1_write_meets_current_character = false;
      t.has_vsync_reentry_protection = false;
      t.adjust_c4 = AdjustC4Mode::Frozen;
      t.adjustment_counter_overflows = false;
      t.has_skew_functions = true;
      break;
    }
    t_ = t;
  }

  [[nodiscard]] bool is_type1() const { return type_ == Type::Type1 || type_ == Type::Type1B; }
  [[nodiscard]] bool is_asic() const { return type_ == Type::Type3 || type_ == Type::Type4; }

  // ---- registers as each type reads them ----
  [[nodiscard]] int r0() const { return regs_[R0]; }
  [[nodiscard]] int r1() const { return regs_[R1]; }
  [[nodiscard]] int r2() const { return regs_[R2]; }
  [[nodiscard]] int r3_hsync_width() const { return regs_[R3] & 0x0F; }
  [[nodiscard]] int r3_vsync_width() const {
    if (type_ == Type::Type1 || type_ == Type::Type1B || type_ == Type::Type2) {
      return 16;  // bits 7-4 ignored: always 16 lines
    }
    const int w = (regs_[R3] >> 4) & 0x0F;
    return w == 0 ? 16 : w;
  }
  [[nodiscard]] int r4() const { return regs_[R4]; }
  [[nodiscard]] int r5() const { return regs_[R5]; }
  [[nodiscard]] int r6() const { return regs_[R6]; }
  [[nodiscard]] int r7() const { return regs_[R7]; }
  [[nodiscard]] int r8_skew_disptmg() const { return t_.has_skew_functions ? (regs_[R8] >> 4) & 0x03 : 0; }
  [[nodiscard]] int r8_interlace() const { return regs_[R8] & 0x03; }
  [[nodiscard]] int r9() const { return regs_[R9]; }

  // ---- the counters, at their widths ----
  [[nodiscard]] int hcc() const { return s_.hcc & 0xFF; }
  void set_hcc(int v) { s_.hcc = v & 0xFF; }
  [[nodiscard]] int hsc() const { return s_.hsc & 0x0F; }
  void set_hsc(int v) { s_.hsc = v & 0x0F; }
  [[nodiscard]] int vcc() const { return s_.vcc & row_mask_; }
  void set_vcc(int v) { s_.vcc = v & row_mask_; }
  [[nodiscard]] int vsc() const { return s_.vsc & 0x0F; }
  void set_vsc(int v) { s_.vsc = v & 0x0F; }
  [[nodiscard]] int vlc() const { return s_.vlc & 0x1F; }
  void set_vlc(int v) { s_.vlc = v & 0x1F; }
  // C5: CRTC 0, 3 and 4 have none and reuse C9 (ACCC 11.1).
  [[nodiscard]] int vtac() const { return t_.has_c5_counter ? s_.vtac & 0x1F : vlc(); }
  void set_vtac(int v) {
    if (t_.has_c5_counter) {
      s_.vtac = v & 0x1F;
    } else {
      set_vlc(v);
    }
  }
  [[nodiscard]] int cfc() const { return s_.cfc & 0x1F; }
  void set_cfc(int v) { s_.cfc = v & 0x1F; }

  // ---- the pins, edge-detecting as the machine needs ----
  void set_hsync(bool v) {
    if (v != s_.hsync) {
      s_.hsync = v;
      if (v) {
        l_.crtc_hsync_on();
      } else {
        l_.crtc_hsync_off();
      }
    }
  }
  void set_vsync(bool v) {
    if (v != s_.vsync) {
      s_.vsync = v;
      if (v) {
        s_.fields = (s_.fields + 1) & 0x1F;
        l_.crtc_vsync_on();
      } else {
        l_.crtc_vsync_off();
      }
    }
  }

  // ---- the engine (Crtc6845.inl) ----
  void check_reset();
  [[nodiscard]] int raster_address() const;
  void advance_line();
  void compare_r6_at_line_start();
  void advance_normal();
  [[nodiscard]] bool c9_matches_r9() const;
  [[nodiscard]] bool c9_matches_r9_default() const;
  void advance_asic_ivm_line();
  void advance_ivm_line();
  void enter_adjustment();
  void advance_adjustment();
  void begin_frame();
  void evaluate_last_line_at(int c0);
  void evaluate_last_line_default();
  [[nodiscard]] bool adjustment_wanted() const;
  [[nodiscard]] bool interlace_line_owed() const;
  [[nodiscard]] bool interlace_line_decided_live() const { return t_.uses_asic_ivm_counting || t_.interlace_line_uses_parity_r6; }
  [[nodiscard]] bool on_first_line() const { return s_.first_line_of_frame && vcc() == 0 && vlc() == 0; }
  [[nodiscard]] bool counters_are_managed() const { return type_ == Type::Type0 ? s_.t0_c9_managed : true; }
  [[nodiscard]] bool asic_vsync_waits_for_second_line() const;
  [[nodiscard]] bool vsync_waits_for_second_line() const;
  [[nodiscard]] bool stores_pointer_mid_row() const { return type_ == Type::Type2 && r8_interlace() == 3 && vlc() == (r9() >> 1); }
  void update_horizontal_sync();
  void update_horizontal_sync_pin();
  bool start_hsync_if_allowed(bool ended_this_character);
  void update_vertical_sync();
  void start_vsync(int first_count);
  void block_vsync() {
    s_.vsync_latched = true;
    s_.vsync_latch_c4 = vcc();
  }
  void update_display_enable();
  [[nodiscard]] int skew_of(int r8);
  void update_cursor();
  void apply_skew();
  void meet_r1_in_current_character();
  void latch_video_pointer();
  [[nodiscard]] bool on_final_adjustment_line() const;
  [[nodiscard]] bool stores_pointer_at_r1() const;
  void latch_video_pointer_via_status();
  [[nodiscard]] bool scanline_matches_r9() const;
  void reload_pointer_at_line_start();
  [[nodiscard]] int start_address() const { return ((regs_[R12] << 8) | regs_[R13]) & 0x3FFF; }
  [[nodiscard]] int frame_start_address() const { return s_.frame_start_split >= 0 ? s_.frame_start_split : start_address(); }
  void update_status();
  void on_register_written(int r, int previous);
  void on_sync_widths_written();
  void on_vertical_limit_written();
  void on_vertical_adjust_written(int previous);
  void on_vsync_position_written();
  void on_vsync_position_written_default();
  void on_interlace_written(int previous);
  void on_horizontal_total_written(int previous);
  bool take_block_out_r0_before_the_wrap(int previous);
  bool advance_custom_line();
  void advance_frozen_line();
  void on_row_complete();
  void on_line_ending();
  void on_line_advanced();
  [[nodiscard]] std::uint8_t asic_status1() const;
  [[nodiscard]] std::uint8_t asic_status2() const;
  bool read_register(int& data);
  void write_register(int data);
  bool read_status(int& data);
  static std::uint8_t asic_register_width(int r, std::uint8_t v);
  void reset_engine_state();
  static void sync_fields(emu::StateArchive& ar, State& s);

  Type type_;
  Listener& l_;
  Traits t_;
  int row_mask_ = 0x7F;
  State s_;
  State before_wrap_;
  bool has_before_wrap_ = false;
  std::array<std::uint8_t, 32> regs_{};
};

} // namespace vitrine::devices

#include "devices/video/crtc6845/crtc6845.inl"
