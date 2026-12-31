// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Crtc6845 template's members (crtc6845.h). Section numbers (ACCC n.n) are "The Amstrad CPC CRTC
// Compendium" v1.11 by Longshot / Logon System; facts only, its text is not reproduced.

#pragma once

namespace vitrine::devices {

// ---- one character ----

// Follows ACCC 6.1's order: count characters, then synchronisation, then display, then the video
// pointer. The vertical counters only move when C0 wraps, which is where the per-type divergence lives.
template <class L>
void Crtc6845<L>::clock() {
  has_before_wrap_ = false;
  if (t_.block_out_r0_counts_at_the_wrap && hcc() == r0()) {
    before_wrap_ = s_;  // a block output's R0 landing in this character can be taken before the wrap
    has_before_wrap_ = true;
  }

  check_reset();

  s_.stored_at_r1 = false;
  s_.border_on_second_byte = false;

  // The video pointer advances on every character, displayed or not (ACCC 17.1).
  s_.ma = (s_.ma + 1) & 0x3FFF;

  set_hcc(hcc() + 1);
  s_.c0_wrapped_at_r0 = false;

  if (hcc() == r0() + 1) {
    set_hcc(0);
    s_.c0_wrapped_at_r0 = true;
    s_.previous_line_reached_c0_two = s_.line_reached_c0_two;
    s_.line_reached_c0_two = false;

    // Sampled here: CRTC 0 withdraws the authorisation at C0 == 0 and re-grants it at C0 == 1.
    s_.counters_managed_at_line_end = counters_are_managed();
    on_line_ending();
    advance_line();
    on_line_advanced();
    s_.ma = s_.ma_prime;
    reload_pointer_at_line_start();
  }

  // After the wrap: with R0 == 1 C0 passes through 2 on its way round but never holds it (ACCC 16.4.1.2).
  if (hcc() == 2) {
    s_.line_reached_c0_two = true;
  }

  // Re-examined every character: a register written mid-line can make or break it. Which characters
  // count is the per-type part.
  evaluate_last_line_at(hcc());

  update_horizontal_sync();
  update_vertical_sync();
  update_display_enable();
  latch_video_pointer();
  update_status();

  s_.ra = raster_address();
}

template <class L>
void Crtc6845<L>::check_reset() {
  if (s_.in_reset > 0) {
    // reset takes a whole CRTC clock cycle
    --s_.in_reset;
    set_hcc(0);
    set_hsc(0);
    set_vcc(0);
    set_vsc(0);
    set_vlc(0);
    set_vtac(0);
    set_cfc(0);
    s_.ma = 0;
    s_.ra = 0;
    s_.latch_hdisp = false;
    s_.latch_vdisp = false;
    reset_engine_state();
    // The output pins clear without firing edges into a machine that is itself resetting (MC6845: RESET
    // "clears all counters and the device stops the display operation").
    s_.vsync = false;
    s_.hsync = false;
    s_.disptmg = false;
    s_.cudisp = false;
    return;  // registers aren't touched
  }
  s_.in_reset = -1;
}

// The raster address presented to the video fetch: C9, or C9.VMA in Interlace Video Mode. Read live:
// IVM switched on mid-line takes effect at once (ACCC 19.8.3).
template <class L>
int Crtc6845<L>::raster_address() const {
  if (type_ == Type::Type2) {
    // CRTC 2's C9.IVM (ACCC 19.8.3)
    return r8_interlace() == 3 ? ((s_.t2_c9_ivm << 1) | (s_.parity_c9_odd ? 1 : 0)) & 0x1F : vlc();
  }
  return r8_interlace() == 3 && !t_.uses_ivm_line_counting && !t_.uses_asic_ivm_counting
             ? ((vlc() << 1) | (s_.parity_c9_odd ? 1 : 0)) & 0x1F
             : vlc();
}

// ---- the line's end ----

template <class L>
void Crtc6845<L>::advance_line() {
  s_.first_line_of_frame = false;

  // A chip may be in a state of its own that supersedes all of this (CRTC 0's R0 runaway). The C4 == R6
  // comparison still runs on its lines.
  if (advance_custom_line()) {
    compare_r6_at_line_start();
    return;
  }

  // CRTC 1's held adjustment: C5 goes on counting every line, and meeting a non-zero R5 releases it by
  // starting a new frame on the spot (ACCC 11.3.2).
  if (s_.adjust_held && !s_.adjust) {
    const int c5 = (vtac() + 1) & 0x1F;
    set_vtac(c5);
    if (r5() != 0 && c5 == (r5() & 0x1F)) {
      s_.adjust_held = false;
      begin_frame();
      return;
    }
  }

  if (s_.adjust) {
    // CRTC 0 with its counters frozen (R0 < 1) holds an additional management where it is (13.2.6).
    if (counters_are_managed()) {
      advance_adjustment();
    }
  } else if (s_.last_line) {
    if (adjustment_wanted()) {
      enter_adjustment();
    } else {
      // The Plus compares SPLT as the line ends: a match starts the next frame from SSA (Arnold's
      // splittrig2 and splittrig4).
      s_.frame_start_split = l_.crtc_has_split() ? l_.crtc_split_address(vcc(), vlc()) : -1;
      begin_frame();
    }
  } else {
    advance_normal();
  }

  compare_r6_at_line_start();
}

// C4 == R6 stops the display for the rest of the frame and flips the parity lookahead (ACCC 19.5).
template <class L>
void Crtc6845<L>::compare_r6_at_line_start() {
  s_.r6_conflict = false;
  if (vcc() == r6()) {
    // ACCC 18.2.3 (CRTC 1): C4 = R6 = 0 true on the frame's last character is not re-evaluated on the new
    // frame. CRTC 0 and 2 make the first line's C4 = R6 = 0 a conflict instead (18.3.2).
    if (t_.zero_r6_is_a_conflict_on_the_first_line && on_first_line()) {
      s_.r6_conflict = !s_.border_r6;
    } else if (!(t_.zero_r6_forces_border && vcc() == 0 && s_.r6_zero_at_frame_start)) {
      s_.border_r6 = true;
    }
    s_.parity_r6_odd = !s_.parity_frame_odd;
  }
}

template <class L>
void Crtc6845<L>::advance_normal() {
  // CRTC 0 re-authorises C9 at C0 == 1 each line; with R0 < 1 it freezes (ACCC 13.2.4).
  if (!counters_are_managed()) {
    advance_frozen_line();
    return;
  }
  if (t_.uses_ivm_line_counting && r8_interlace() == 3) {
    advance_ivm_line();
    return;
  }
  if (t_.uses_asic_ivm_counting && r8_interlace() == 3) {
    advance_asic_ivm_line();
    return;
  }
  // On CRTC 3 and 4 the row ends on a comparison: a too-small R9 cannot strand C9 (ACCC 10.3.4).
  if (t_.c9_can_overflow ? c9_matches_r9() : vlc() >= r9()) {
    set_vlc(0);
    set_vcc(vcc() + 1);
    on_row_complete();
  } else {
    set_vlc(vlc() + 1);
  }
}

template <class L>
bool Crtc6845<L>::c9_matches_r9_default() const {
  return t_.uses_asic_ivm_counting && r8_interlace() == 3 ? vlc() >= r9() : vlc() == r9();
}

template <class L>
bool Crtc6845<L>::c9_matches_r9() const {
  if (type_ == Type::Type0) {
    // In IVM C9 is doubled with ParityC9 in bit 0 for the test (ACCC 19.8.1); R9 is the lines a character
    // less 2. An odd R9 compares C9.VMA >= R9, which hardware's alternating five- and four-line rows need
    // (Shaker CO); an even one the printed test (Shaker CS).
    const bool ivm_now = r8_interlace() == 3;
    if (!ivm_now && !s_.t0_ivm_status) {
      return c9_matches_r9_default();
    }
    if (ivm_now && !s_.t0_ivm_status) {
      // R8 became 3 on this line: C9 itself against R9 or ParityFrame
      return vlc() == ((r9() | (s_.parity_frame_odd ? 1 : 0)) & 0x1F);
    }
    if (!ivm_now) {
      // R8 returned to 0 on this line: C9.VMA against R9, no parity added to R9
      const int vma_off = ((vlc() << 1) | (s_.parity_c9_odd ? 1 : 0)) & 0x1F;
      return (r9() & 1) == 0 ? vma_off == r9() : vma_off >= r9();
    }
    if ((r9() & 1) == 0) {
      const int pf = s_.parity_frame_odd ? 1 : 0;
      return (((vlc() << 1) | pf) & 0x1F) == ((r9() + pf) & 0x1F);
    }
    const int vma = ((vlc() << 1) | (s_.parity_c9_odd ? 1 : 0)) & 0x1F;
    return vma >= r9();
  }
  if (is_type1()) {
    // In IVM: C9 against R9 "excluding parity", as the row count (ACCC 19.8.2)
    if (r8_interlace() != 3) {
      return c9_matches_r9_default();
    }
    const int c9 = (r9() & 1) == 0 ? vlc() + 1 : vlc();
    return (c9 & 0x1E) == (r9() & 0x1E);
  }
  return c9_matches_r9_default();
}

// CRTC 3 and 4 in IVM: C9 steps in twos and carries the parity in bit 0 (ACCC 19.8.4).
template <class L>
void Crtc6845<L>::advance_asic_ivm_line() {
  if (vlc() >= r9()) {
    set_vcc(vcc() + 1);
    if ((r9() & 1) != 0) {
      s_.parity_c9_odd = !s_.parity_c9_odd;
    }
    set_vlc(s_.parity_c9_odd ? 1 : 0);
  } else {
    set_vlc(((vlc() + 2) | (s_.parity_c9_odd ? 1 : 0)) & 0x1F);
  }
}

// CRTC 1's two-stage line counting in IVM (ACCC 19.8.2).
template <class L>
void Crtc6845<L>::advance_ivm_line() {
  const bool r9_even = (r9() & 1) == 0;
  const int c9 = r9_even ? vlc() + 1 : vlc();  // "C9 = C9 + not(R9.0)"
  if ((c9 & 0x1E) == (r9() & 0x1E)) {
    set_vcc(vcc() + 1);
    if (r9_even) {
      s_.parity_c9_odd = !s_.parity_c9_odd;
    }
    set_vlc(s_.parity_c9_odd ? 1 : 0);
  } else {
    set_vlc((c9 + 1 + (r9_even ? 0 : 1)) & 0x1F);
  }
}

// The R5 / interlace adjustment after a frame's last line (ACCC 11).
template <class L>
void Crtc6845<L>::enter_adjustment() {
  const bool row_ended = vlc() == r9();
  const int c9 = vlc();

  s_.adjust = true;
  s_.adjust_c4_done = false;
  s_.adjust_overflowing = false;
  s_.adjust_held = false;
  s_.last_line = false;
  set_vlc(0);
  set_vtac(0);

  // With R5 = 0 the adjustment is the interlace line alone (ACCC 19.6.4).
  if (t_.interlace_line_is_whole_adjustment && r5() == 0 && interlace_line_owed()) {
    s_.on_interlace_line = true;
  }

  switch (t_.adjust_c4) {
  case AdjustC4Mode::PerCharacterRow:
    if (t_.adjust_c4_needs_row_end && !row_ended) {
      // An R9 written below C9 on an armed last line leaves the row running (ACCC 11.2.5)
      set_vlc((c9 + 1) & 0x1F);
      break;
    }
    set_vcc(vcc() + 1);
    s_.adjust_c4_done = true;
    break;
  case AdjustC4Mode::OnceOnly:
    set_vcc(vcc() + 1);
    s_.adjust_c4_done = true;
    break;
  case AdjustC4Mode::Frozen: break;
  }
}

template <class L>
void Crtc6845<L>::advance_adjustment() {
  const int counted = vtac() + 1;

  // After R5 has been lowered beneath the count, the 5-bit counter has to wrap round and meet it.
  const bool spent = s_.adjust_overflowing ? (counted & 0x1F) == (r5() & 0x1F) : counted >= r5();

  // CRTC 1's R5 = 0 bug (ACCC 11.3.2): the adjustment stays on out of sight, C5 loops, the counters carry on.
  if (t_.r5_zero_holds_adjustment && r5() == 0 && !spent) {
    s_.adjust = false;
    s_.adjust_overflowing = false;
    s_.adjust_held = true;
    set_vtac(counted & 0x1F);
    advance_normal();
    return;
  }

  if (spent) {
    s_.adjust_overflowing = false;
    // R5's lines are spent; one interlace line may still be owed, after them.
    if (interlace_line_owed() && !s_.on_interlace_line) {
      s_.on_interlace_line = true;
      set_vlc(0);
      set_vtac(counted);
      return;
    }
    s_.adjust = false;
    s_.on_interlace_line = false;
    begin_frame();
    return;
  }

  set_vtac(counted);

  if (!t_.has_c5_counter) {
    // CRTC 0, 3 and 4 use C9 for the comparison with R5 (ACCC 11.1): C9 follows the count.
    set_vlc(counted);
    return;
  }

  // Where C5 exists, C9 keeps counting characters through the adjustment, dragging C4 (ACCC 11.2.3).
  if (vlc() == r9()) {
    set_vlc(0);
    if (t_.adjust_c4 == AdjustC4Mode::PerCharacterRow) {
      set_vcc(vcc() + 1);
    }
  } else {
    set_vlc(vlc() + 1);
  }
}

template <class L>
void Crtc6845<L>::begin_frame() {
  s_.first_line_of_frame = true;
  set_vcc(0);
  set_vlc(0);
  if (!s_.adjust_held) {
    set_vtac(0);  // a held adjustment's C5 loops on across the frame (ACCC 11.3.2)
  }
  s_.last_line = false;
  s_.adjust = false;
  s_.on_interlace_line = false;
  s_.border_r6 = false;
  s_.r6_conflict = false;
  s_.r6_zero_at_frame_start = r6() == 0;
  set_cfc(cfc() + 1);

  // ParityFrame takes the R6 lookahead's prediction (ACCC 19.5); if C4 never reached R6 it freezes.
  s_.parity_frame_odd_before = s_.parity_frame_odd;
  s_.parity_frame_odd = t_.parity_frame_toggles ? !s_.parity_frame_odd : s_.parity_r6_odd;
  s_.parity_c9_odd = s_.parity_frame_odd;

  // On CRTC 3 and 4 C9 carries the parity in IVM, so the frame starts on it.
  if (t_.uses_asic_ivm_counting && r8_interlace() == 3 && s_.parity_c9_odd) {
    set_vlc(1);
  }
  // CRTC 1 in IVM with an even R9 starts an odd frame on C9 = 1 too (ACCC 19.5.3, 19.8.2; Shaker CO A).
  if (t_.uses_ivm_line_counting && r8_interlace() == 3 && s_.parity_c9_odd && (r9() & 1) == 0) {
    set_vlc(1);
  }

  const bool interlacing = r8_interlace() == 1 || r8_interlace() == 3;
  s_.interlace_parity_owes = t_.interlace_line_uses_parity_r6 ? s_.parity_r6_odd : !s_.parity_frame_odd;
  s_.interlacing_at_frame_start = interlacing;

  // MID-VSYNC accompanies the additional line: owed on an even frame in either interlace mode (19.7).
  s_.mid_vsync_owed = interlacing && !s_.parity_frame_odd;

  // CRTC 2 takes neither pointer from R12/R13 at a frame start.
  if (t_.pointer_rule != PointerReloadRule::AtR1OnLastLine) {
    s_.ma = frame_start_address();
    if (t_.pointer_rule != PointerReloadRule::WhileC4IsZero) {
      s_.ma_prime = frame_start_address();
    }
  }

  s_.vma_from_start_address = true;
  s_.rfd_parity_in_c9_test = false;
  s_.rfd_parity_locked = false;
  s_.rfd_parity_latched = false;
  s_.last_line_enlarged = false;
  s_.line_reached_c0_two = false;
  s_.previous_line_reached_c0_two = true;
  s_.counters_managed_at_line_end = true;
}

// ---- the last line ----

template <class L>
void Crtc6845<L>::evaluate_last_line_default() {
  if (s_.adjust) {
    s_.last_line = false;
    return;
  }
  // On CRTC 3 and 4 a C9 already past R9 counts as having reached it (ACCC 12.5; Shaker AU).
  s_.last_line = vcc() == r4() && (t_.c9_can_overflow ? c9_matches_r9() : vlc() >= r9());
}

template <class L>
void Crtc6845<L>::evaluate_last_line_at(int c0) {
  if (type_ == Type::Type0) {
    // CRTC 0 looks only while C0 is 0 or 1, confirming the adjustment at C0 == 2 (ACCC 13.2.1).
    if (c0 == 0) {
      s_.t0_c9_managed = false;
      s_.t0_ivm_status = r8_interlace() == 3;
    } else if (c0 == 1) {
      s_.t0_c9_managed = true;
      s_.t0_frozen_c4_spent = false;
    }
    if (c0 < 2) {
      evaluate_last_line_default();
      // Armed at C0 == 1 (13.2.5): a line that never reaches C0 == 2 keeps it armed.
      if (c0 == 1 && s_.last_line && !s_.adjust) {
        s_.t0_adjust_latched = true;
      }
      return;
    }
    if (c0 != 2) {
      return;
    }
    // C0 == 2 decides whether adjustment lines follow (ACCC 11.4.2).
    s_.t0_adjust_latched = s_.last_line && (r5() > 0 || interlace_line_owed());
    // An R0 that grew out of 1 cashes its armed increment here (ACCC 13.7.2).
    if (s_.t0_r0_growth_overflow) {
      s_.t0_r0_growth_overflow = false;
      set_vcc(vcc() + 1);
      // 13.7.2.2: on a last line the additional management stays on and C9 runs on to R5.
      if (s_.last_line) {
        s_.t0_r0_runaway = true;
        s_.last_line = false;
        s_.t0_adjust_latched = false;
      }
    }
    return;
  }

  if (type_ == Type::Type2) {
    // CRTC 2's latch that cannot be cancelled, gated by Last Line Management and Previous Last Line
    // (ACCC 12.4.1).
    const bool match = !s_.adjust && vcc() == r4() && vlc() == r9();
    // the HSYNC's last character decides whether this line may be recognised next time round
    if (c0 == ((r2() + r3_hsync_width() - 1) & 0xFF)) {
      // 12.4.2; but not a write the pulse ignored (Shaker C7)
      if (match && !s_.t2_ignored_write_this_line && !s_.t2_hsync_at_line_start && s_.t2_last_line_management &&
          !s_.t2_previous_last_line) {
        s_.last_line = true;
      }
      s_.t2_previous_last_line = match;
      if (!match) {
        s_.t2_last_line_management = true;
      }
    }
    if (c0 != 0) {
      return;
    }
    s_.t2_ignored_write_this_line = false;
    s_.t2_hsync_at_line_start = false;
    // a frame's first line cannot have its condition re-evaluated mid-line
    s_.t2_last_line_management = !(vcc() == 0 && vlc() == 0);
    // nor a line whose C0 = 0 the previous line's HSYNC still covers (16.4.3; Shaker CRETURN A)
    if (s_.hsync && ((hsc() + 1) & 0x0F) != r3_hsync_width()) {
      s_.t2_last_line_management = false;
      return;
    }
    if (s_.last_line) {
      return;  // already armed; cannot be cancelled
    }
    if (s_.t2_previous_last_line) {
      return;  // the previous line was itself a last line
    }
    // a HSYNC starting on this C0 = 0 (R2 = 0) refuses the test (15.6; Shaker BP)
    if (r2() == 0) {
      s_.t2_hsync_at_line_start = true;
      return;
    }
    s_.last_line = match;
    return;
  }

  // CRTC 1, 3 and 4 evaluate continuously (ACCC 13.2)
  evaluate_last_line_default();
}

template <class L>
bool Crtc6845<L>::adjustment_wanted() const {
  if (type_ == Type::Type0) {
    return s_.t0_adjust_latched;  // latched at C0 == 2 (ACCC 11.4.2, 13.2.1)
  }
  return r5() > 0 || interlace_line_owed();
}

// Whether this frame ends with the interlace line (ACCC 11.9, 19.6).
template <class L>
bool Crtc6845<L>::interlace_line_owed() const {
  const bool interlace = interlace_line_decided_live() ? (r8_interlace() == 1 || r8_interlace() == 3) : s_.interlacing_at_frame_start;
  return interlace && (t_.interlace_line_uses_parity_r6 ? s_.parity_r6_odd : s_.interlace_parity_owes);
}

template <class L>
bool Crtc6845<L>::asic_vsync_waits_for_second_line() const {
  return t_.uses_asic_ivm_counting && r8_interlace() == 3 && (r9() & 1) != 0 && s_.parity_frame_odd && (vcc() & 1) != 0;
}

template <class L>
bool Crtc6845<L>::vsync_waits_for_second_line() const {
  // CRTC 0, ACCC 19.5.2 / 16.5.1
  return type_ == Type::Type0 && r8_interlace() == 3 && (r9() & 1) != 0 && s_.parity_frame_odd && (vcc() & 1) != 0;
}

// ---- HSYNC ----

template <class L>
void Crtc6845<L>::update_horizontal_sync() {
  update_horizontal_sync_pin();
  // the pin is up and the next count ends it: the pulse's last microsecond (ACCC 27.2)
  if (s_.hsync && ((hsc() + 1) & 0x0F) == r3_hsync_width()) {
    l_.crtc_hsync_final_character();
  }
}

template <class L>
void Crtc6845<L>::update_horizontal_sync_pin() {
  bool ended_this_character = false;
  s_.hsync_ended_this_character = false;

  if (s_.hsync) {
    set_hsc(hsc() + 1);
    // C3l is four bits: a width of 0 runs to the wrap (16 characters) (ACCC 14.6)
    if (hsc() == r3_hsync_width()) {
      // 15.3.2: on CRTC 1-4, C0 = R2 on the character C3l reaches R3l keeps the pulse going
      if (hcc() == r2() && t_.allows_contiguous_hsync && !(r3_hsync_width() == 0 && t_.zero_hsync_width_suppresses_hsync)) {
        // 15.3.4: CRTC 1 shows the Gate Array a momentary end
        if (t_.hsync_overflow_shows_an_edge) {
          set_hsync(false);
          set_hsync(true);
        }
        return;
      }
      set_hsync(false);
      ended_this_character = true;
      s_.hsync_ended_this_character = true;
    }
  }

  if (hcc() != r2() || s_.hsync) {
    return;
  }
  start_hsync_if_allowed(ended_this_character);
}

template <class L>
bool Crtc6845<L>::start_hsync_if_allowed(bool ended_this_character) {
  // 15.3.1: CRTC 0 refuses contiguous HSYNCs
  if (!t_.allows_contiguous_hsync && ended_this_character) {
    return false;
  }
  // 14.6: on CRTC 0 and 1 a zero width produces no HSYNC at all
  if (r3_hsync_width() == 0 && t_.zero_hsync_width_suppresses_hsync) {
    return false;
  }
  set_hsync(true);
  set_hsc(0);
  return true;
}

// ---- VSYNC ----

template <class L>
void Crtc6845<L>::update_vertical_sync() {
  const bool pair_matches = vcc() == r7();
  // ACCC 16.3: the re-entry latch lifts when the comparison changes (Shaker AI E, DR)
  if ((!pair_matches && (s_.vsync || s_.ghost_vsync || (hcc() == 0 && vlc() == 0))) || vcc() != s_.vsync_latch_c4) {
    s_.vsync_latched = false;
  }
  if (!pair_matches && hcc() != 0) {
    return;  // a pulse neither starts here nor is counted
  }

  // MID-VSYNC (ACCC 19.7.2/19.7.3), decided as C4 reaches R7 from R8 as it stands then
  const bool parity_odd = t_.uses_asic_ivm_counting && r7() == 0 && vcc() == 0 &&
                                  vlc() == (s_.parity_c9_odd && r8_interlace() == 3 ? 1 : 0)
                              ? s_.parity_frame_odd_before
                              : s_.parity_frame_odd;
  const bool mid_line = t_.mid_vsync_decided_live ? (r8_interlace() == 1 || r8_interlace() == 3) && !parity_odd : s_.mid_vsync_owed;
  const int start_column = mid_line ? r0() / 2 : 0;

  bool at_start = hcc() == start_column;
  // CRTC 3 and 4 in IVM: a row's first line is C9 = ParityC9 (Shaker CY)
  if (t_.vsync_requires_line_start) {
    at_start = at_start && (t_.uses_asic_ivm_counting && r8_interlace() == 3
                                ? (vlc() & 0x1E) == (asic_vsync_waits_for_second_line() ? 2 : 0)
                                : vlc() == 0);
  }
  if (vsync_waits_for_second_line()) {
    at_start = at_start && vlc() == 1;
  }

  // the pulse is counted in lines, each time C0 returns to 0 (ACCC 16.1); CRTC 1 needs a genuine wrap
  const bool line_counted = hcc() == 0 && !(t_.vsync_counts_on_line_wrap && r0() == 0);
  if (line_counted && s_.lines_since_vsync < 1000) {
    ++s_.lines_since_vsync;
  }

  if ((s_.vsync || s_.ghost_vsync) && line_counted && s_.counters_managed_at_line_end && s_.vsync_line_uncounted) {
    s_.vsync_line_uncounted = false;  // the line an R7.JIT pulse began in
  } else if ((s_.vsync || s_.ghost_vsync) && line_counted && s_.counters_managed_at_line_end) {
    set_vsc(vsc() + 1);
    // C3h is four bits and the pulse ends only when it equals R3h (Shaker DR)
    if (vsc() == (r3_vsync_width() & 0x0F)) {
      set_vsync(false);
      s_.ghost_vsync = false;
    }
  }

  if (pair_matches && at_start && !s_.vsync && !s_.ghost_vsync && !(t_.has_vsync_reentry_protection && s_.vsync_latched)) {
    // CRTC 0: a preceding line of one or two characters blocks the pulse (ACCC 16.4.1.2)
    if (t_.vsync_needs_preceding_line_length && !s_.previous_line_reached_c0_two) {
      block_vsync();
      return;
    }
    start_vsync(0);
  }
}

template <class L>
void Crtc6845<L>::start_vsync(int first_count) {
  s_.vsync_latched = true;
  s_.vsync_latch_c4 = vcc();
  s_.mid_vsync_owed = false;
  set_vsc(first_count);
  s_.vsync_line_uncounted = false;
  s_.lines_since_vsync = 0;

  // CRTC 2's GHOST VSYNC inside an HSYNC, one character past the pin (16.4.3, 15.4.4), unless R2 = 0
  const bool hsync_just_started_at_line_start = s_.hsync && hcc() == 0 && r2() == 0 && hsc() == 0;
  if (!(t_.vsync_ghosts_during_hsync && ((s_.hsync && !hsync_just_started_at_line_start) || s_.hsync_ended_this_character))) {
    set_vsync(true);
  } else {
    s_.ghost_vsync = true;
  }
}

// ---- display enable ----

template <class L>
void Crtc6845<L>::update_display_enable() {
  // 15.5.2: CRTC 2 does not run the C0 == 0 test during an HSYNC
  if (hcc() == 0) {
    s_.r1_met_this_line = false;
    if (!(t_.border_off_suppressed_during_hsync && s_.hsync) && (s_.c0_wrapped_at_r0 || t_.overflow_wrap_authorises_display)) {
      s_.display_unskewed = true;
    }
  }

  int now;
  if (hcc() == r1()) {
    s_.r1_met_this_line = true;
    s_.display_unskewed = false;
    now = 0;
  } else {
    now = !s_.display_unskewed ? 0 : t_.border_byte_at_r0 && hcc() == r0() && !s_.r1_met_this_line ? 2 : 1;
  }

  s_.display_history = ((s_.display_history << 2) | now) & 0x3F;
  apply_skew();

  // CRTC 1: R6 == 0 is the border by itself, undone when R6 changes (ACCC 18.3.3)
  const bool zero_r6_border = t_.zero_r6_forces_border && r6() == 0;

  // 18.3.2: the first line's conflict becomes the border "if R6 is 0 when C0=R1"
  if (s_.r6_conflict && hcc() == r1()) {
    s_.r6_conflict = false;
    s_.border_r6 = true;
  }

  s_.latch_vdisp = !s_.border_r6 && !zero_r6_border;
  s_.disptmg = s_.latch_hdisp && s_.latch_vdisp;

  if (s_.r6_conflict && s_.disptmg) {
    s_.border_on_second_byte = true;
  }
  update_cursor();
}

// The cursor (CUDISP): the video pointer on R14:R15 and the raster within R10-R11, in the display, blinking
// as R10 bits 5-6 say (on; off; a 16-field or a 32-field cycle). R8 bits 6-7 delay it by 0-2 characters,
// or (3) turn it off, on the parts with the skew functions. The CPC leaves the pin unconnected; the BBC
// Micro's Video ULA draws it.
template <class L>
void Crtc6845<L>::update_cursor() {
  const int skew = t_.has_skew_functions ? (regs_[R8] >> 6) & 3 : 0;
  const int address = ((regs_[R14] & 0x3F) << 8) | regs_[R15];
  if (s_.ma != address || !s_.display_unskewed || !s_.latch_vdisp) {  // nearly every character
    s_.cursor_history = (s_.cursor_history << 1) & 7;
    s_.cudisp = skew != 3 && ((s_.cursor_history >> skew) & 1) != 0;
    return;
  }
  const int start = regs_[R10] & 0x1F;
  const int end = regs_[R11] & 0x1F;
  const int ra = raster_address();
  bool blink_on = true;
  switch ((regs_[R10] >> 5) & 3) {
  case 1: blink_on = false; break;
  case 2: blink_on = (s_.fields & 0x08) != 0; break;
  case 3: blink_on = (s_.fields & 0x10) != 0; break;
  default: break;
  }
  const bool now = blink_on && ra >= start && ra <= end;
  s_.cursor_history = ((s_.cursor_history << 1) | (now ? 1 : 0)) & 7;
  s_.cudisp = skew != 3 && ((s_.cursor_history >> skew) & 1) != 0;
}

template <class L>
int Crtc6845<L>::skew_of(int r8) {
  return t_.has_skew_functions ? (r8 >> 4) & 0x03 : 0;
}

// The display enable after R8's skew, from the tap it selects (ACCC 19.2); skew 3 is "BORDER ON".
template <class L>
void Crtc6845<L>::apply_skew() {
  const int skew = r8_skew_disptmg();
  int tap = skew == 3 ? 0 : (s_.display_history >> (skew * 2)) & 3;
  if (skew > 0 && tap == 2) {
    tap = 0;
  }
  s_.latch_hdisp = tap != 0;
  s_.border_on_second_byte = tap == 2;
}

// C0 == R1 met by writing R1 (ACCC 17.3).
template <class L>
void Crtc6845<L>::meet_r1_in_current_character() {
  if (t_.r1_write_stores_pointer) {
    latch_video_pointer();
  }
  s_.r1_met_this_line = true;
  s_.display_unskewed = false;
  s_.display_history &= ~3;
  apply_skew();
  s_.disptmg = s_.latch_hdisp && s_.latch_vdisp;
}

// ---- the video pointer ----

// VMA' takes VMA when C0 reaches R1 on a row's last line (ACCC 17.1).
template <class L>
void Crtc6845<L>::latch_video_pointer() {
  if (t_.pointer_rule == PointerReloadRule::WhileC4IsZero) {
    latch_video_pointer_via_status();
    return;
  }
  if (hcc() != r1()) {
    return;
  }
  // The Plus's split screen: on SPLT's line the stored pointer comes from SSA; not on the frame's last
  // line when no adjustment follows (Arnold's crtc_type3.c).
  if (l_.crtc_has_split() && !(s_.last_line && r5() == 0)) {
    const int ssa = l_.crtc_split_address(vcc(), vlc());
    if (ssa >= 0) {
      s_.ma_prime = ssa;
      return;
    }
  }
  if (t_.pointer_rule == PointerReloadRule::AtR1OnLastLine && (s_.last_line || on_final_adjustment_line())) {
    // CRTC 2 takes the offset here, not at the frame start (ACCC 20.3.3)
    s_.ma_prime = start_address();
    return;
  }
  if (stores_pointer_at_r1()) {
    s_.ma_prime = s_.ma;
  }
}

// The adjustment's last line (Shaker BRETURN).
template <class L>
bool Crtc6845<L>::on_final_adjustment_line() const {
  return s_.adjust && (s_.on_interlace_line ||
                       (!s_.adjust_overflowing && vtac() + 1 >= r5() && !(interlace_line_owed() && !s_.on_interlace_line)));
}

// Whether this line's C0 == R1 stores the next row's pointer; the Plus's soft scroll moves that line
// (Arnold's crtc_type3.c rule).
template <class L>
bool Crtc6845<L>::stores_pointer_at_r1() const {
  if (s_.adjust && !t_.adjust_lines_store_pointer) {
    return false;
  }
  if (s_.soft_scroll_rows == 0) {
    return c9_matches_r9() || stores_pointer_mid_row();
  }
  const int scrolled = vlc() + s_.soft_scroll_rows;
  return r9() >= 7 ? scrolled == r9() : (scrolled & 7) >= r9();
}

// CRTC 1: the same latch, which also closes the window on R12/R13 (ACCC 11.6).
template <class L>
void Crtc6845<L>::latch_video_pointer_via_status() {
  const bool matches_r9 = scanline_matches_r9();
  if (hcc() == r1()) {
    if (!matches_r9) {
      return;
    }
    s_.stored_at_r1 = true;
    s_.ma_prime_before_r1_store = s_.ma_prime;
    s_.vma_from_start_address_before_r1_store = s_.vma_from_start_address;
    s_.ma_prime = s_.ma;
    // 11.2.4: a row-0 frame keeps the window open
    if (!(vcc() == 0 && r4() == 0 && r5() > 0)) {
      s_.vma_from_start_address = false;
    }
    return;
  }
  // C0 can never reach R1: the comparison alone closes the window at the line's end
  if (r1() > r0() && hcc() == r0() && matches_r9) {
    s_.vma_from_start_address = false;
  }
}

// The C9 == R9 test that governs VMA', with or without frame parity folded in (ACCC 11.6).
template <class L>
bool Crtc6845<L>::scanline_matches_r9() const {
  if (!s_.rfd_parity_in_c9_test) {
    return vlc() == r9();
  }
  const bool parity_odd = s_.rfd_parity_latched ? s_.rfd_parity_odd : s_.parity_c9_odd;
  return parity_odd == ((r9() & 1) != 0) && vlc() == r9();
}

// R12/R13 to the pointer at a line's start, per the chip's rule (ACCC 20.3).
template <class L>
void Crtc6845<L>::reload_pointer_at_line_start() {
  if (vcc() == 0 && vlc() == 0) {
    // CRTC 2 takes nothing from R12/R13 here (17.4.3): the wrap has already copied VMA'
    if (t_.pointer_rule == PointerReloadRule::AtR1OnLastLine) {
      s_.frame_start_split = -1;
      return;
    }
    s_.ma = frame_start_address();
    if (t_.pointer_rule != PointerReloadRule::WhileC4IsZero) {
      s_.ma_prime = frame_start_address();
    }
    s_.frame_start_split = -1;
    return;
  }
  if (t_.pointer_rule == PointerReloadRule::WhileC4IsZero && s_.vma_from_start_address) {
    s_.ma = start_address();
  }
}

// CRTC 1's status bit 5, the BORDER R6 condition sampled once the line has wrapped (ACCC 21.3.3).
template <class L>
void Crtc6845<L>::update_status() {
  if (!is_type1() || hcc() != 0) {
    return;
  }
  if (s_.border_r6) {
    s_.status |= 1 << 5;
  } else {
    s_.status &= static_cast<std::uint8_t>(~(1 << 5));
  }
}

// ---- register writes acted on at once ----

template <class L>
void Crtc6845<L>::on_register_written(int r, int previous) {
  switch (r) {
  case R5:
    if (s_.adjust && t_.adjustment_counter_overflows && r5() < vtac() + 1 &&
        !(s_.on_interlace_line && !t_.r5_written_on_interlace_line_overflows)) {
      s_.adjust_overflowing = true;
    }
    on_vertical_adjust_written(previous);
    break;
  case R6:
    // CRTC 0, 1 and 2 compare C4 == R6 at once; CRTC 3 and 4 at a line start (ACCC 18.2)
    if (t_.zero_r6_is_a_conflict_on_the_first_line && on_first_line() && !s_.border_r6) {
      s_.r6_conflict = r6() == 0;
    } else if (!t_.vsync_requires_line_start && vcc() == r6()) {
      s_.border_r6 = true;
    }
    break;
  case R4:
  case R9: on_vertical_limit_written(); break;
  case R7: on_vsync_position_written(); break;
  case R8:
    on_interlace_written(previous);
    // 19.2.5: a lowered skew counts in this character, a raised one from the next
    if (t_.has_skew_functions && t_.lowered_skew_counts_at_once && skew_of(regs_[R8]) < skew_of(previous)) {
      apply_skew();
      s_.disptmg = s_.latch_hdisp && s_.latch_vdisp;
    }
    break;
  case R3: on_sync_widths_written(); break;
  case R0:
    if (!take_block_out_r0_before_the_wrap(previous)) {
      on_horizontal_total_written(previous);
    }
    break;
  case R2:
    // R2.JIT: a write landing on C0 = R2 still sends the HSYNC, later (ACCC 14.7; Shaker AR)
    if (!s_.hsync && hcc() == r2() && previous != r2() && start_hsync_if_allowed(s_.hsync_ended_this_character) &&
        ((hsc() + 1) & 0x0F) == r3_hsync_width()) {
      l_.crtc_hsync_final_character();
    }
    break;
  case R1:
    // 17.4.2 (R1.JIT): CRTC 1's write lands in time to cancel this character's store
    if (s_.stored_at_r1 && hcc() != r1()) {
      s_.ma_prime = s_.ma_prime_before_r1_store;
      s_.vma_from_start_address = s_.vma_from_start_address_before_r1_store;
      s_.stored_at_r1 = false;
    }
    // 17.3, 17.5: the condition is considered at once, on CRTC 3 and 4 only from the next character
    if (t_.r1_write_meets_current_character && hcc() == r1() && previous != r1()) {
      meet_r1_in_current_character();
    }
    break;
  default: break;
  }
}

// R3 written mid-pulse (ACCC 14.5).
template <class L>
void Crtc6845<L>::on_sync_widths_written() {
  if (is_type1() && s_.hsync && r3_hsync_width() == 0) {
    set_hsync(false);  // CRTC 1: a width of 0 cancels the pulse (Shaker AY)
    return;
  }
  // R3.JIT: the width set to the current count ends the pulse (Shaker BI); not a 0 read as sixteen
  if (s_.hsync && (hsc() & 0x0F) == r3_hsync_width() && !(r3_hsync_width() == 0 && !t_.zero_hsync_width_suppresses_hsync)) {
    l_.crtc_hsync_final_character();
    set_hsync(false);
    s_.hsync_ended_this_character = true;
  }
}

// R4 or R9 written: the last-line comparison may now hold, or stop holding.
template <class L>
void Crtc6845<L>::on_vertical_limit_written() {
  if (type_ == Type::Type2) {
    // only while Last Line Management is active, and not inside an HSYNC past its first character
    // (ACCC 15.6; Shaker C7)
    if (!s_.t2_last_line_management || s_.last_line || s_.adjust) {
      return;
    }
    if (s_.hsync && hsc() >= 1) {
      s_.t2_ignored_write_this_line = true;
      return;
    }
    s_.last_line = vcc() == r4() && vlc() == r9();
    return;
  }

  evaluate_last_line_at(hcc());

  if (type_ == Type::Type0) {
    // ACCC 11.2.2: after the decision at C0 == 2 the line's end follows the new values
    if (hcc() < 2 || !s_.t0_adjust_latched || s_.adjust || !s_.last_line) {
      return;
    }
    if (vcc() != r4()) {
      s_.t0_r0_runaway = true;
      s_.last_line = false;
      s_.t0_adjust_latched = false;
    } else if (hcc() < r0() && !c9_matches_r9()) {
      s_.last_line = false;
      s_.t0_adjust_latched = false;
    }
  }
}

template <class L>
void Crtc6845<L>::on_vertical_adjust_written(int previous) {
  if (type_ == Type::Type0) {
    // an R5 written while C0 is still 2 is in time for the decision taken there (Shaker CE)
    if (hcc() != 2 || s_.adjust) {
      return;
    }
    s_.t0_adjust_latched = s_.last_line && (r5() > 0 || interlace_line_owed());
    return;
  }
  if (is_type1()) {
    // Rupture For Dummies: R5 from 0 to non-zero at C0 == R0 reopens R12/R13 (ACCC 11.6)
    if (previous != 0 || r5() == 0) {
      return;
    }
    if (hcc() != r0()) {
      return;
    }
    // on a row's last line the RFD takes the status away instead
    s_.vma_from_start_address = vlc() != r9();
    if (t_.supports_rfd10 && r5() == 0x10) {
      // RFD#10 deactivates parity management, unless an ordinary RFD has fixed it on
      if (!s_.rfd_parity_locked) {
        s_.rfd_parity_in_c9_test = false;
      }
      return;
    }
    s_.rfd_parity_in_c9_test = true;
    s_.rfd_parity_locked = true;
  }
}

template <class L>
void Crtc6845<L>::on_vsync_position_written() {
  if (type_ == Type::Type0) {
    // BLOCKED VSYNC: R7 = C4 written while C0 < 2 (ACCC 16.4.1.1)
    if (hcc() < 2 && vcc() == r7() && !s_.vsync) {
      block_vsync();
      return;
    }
    // on the last character of a row's last line C4 moves on: nothing starts (Shaker B6)
    if (hcc() == r0() && vlc() == r9() && !s_.adjust && vcc() == r7()) {
      return;
    }
  }
  on_vsync_position_written_default();
}

// R7.JIT: R7 set to the current C4 starts a VSYNC (not on CRTC 3 and 4); the protections still apply.
template <class L>
void Crtc6845<L>::on_vsync_position_written_default() {
  if (t_.vsync_requires_line_start) {
    return;
  }
  if (vcc() != r7()) {
    return;
  }
  if (s_.vsync || s_.ghost_vsync) {
    return;
  }
  if (t_.has_vsync_reentry_protection && s_.vsync_latched) {
    return;
  }
  // MID-VSYNC applies to a pulse started by writing R7 (Shaker CO D)
  if (t_.r7_write_waits_for_mid_vsync &&
      (t_.mid_vsync_decided_live ? (r8_interlace() == 1 || r8_interlace() == 3) && !s_.parity_frame_odd : s_.mid_vsync_owed) &&
      hcc() < r0() / 2) {
    return;
  }
  start_vsync(t_.vsync_jit_first_count);
  s_.vsync_line_uncounted = t_.vsync_jit_skips_starting_line && hcc() > 0;
}

template <class L>
void Crtc6845<L>::on_interlace_written(int previous) {
  switch (type_) {
  case Type::Type0:
    // 19.5.2: "ParityC9 = C4.0 xor ParityFrame" when R8 becomes 3 (with an odd R9)
    if (r8_interlace() != 3 || (previous & 3) == 3) {
      return;
    }
    s_.parity_c9_odd = (r9() & 1) != 0 ? ((vcc() & 1) == 1) != s_.parity_frame_odd : s_.parity_frame_odd;
    return;
  case Type::Type1:
  case Type::Type1B: {
    // 19.5.3: toggling IVM rewrites the parity state ("IVM ON/OFF" fixes the parity)
    const bool was_ivm = (previous & 0x03) == 0x03;
    const bool is_ivm = r8_interlace() == 0x03;
    if (was_ivm == is_ivm) {
      return;
    }
    const bool on_first = vcc() == 0 && vlc() == 0;
    const bool term = (vcc() & 1) != 0 && (r9() & 1) == 0;  // "C4.0 and not R9.0"
    s_.parity_c9_odd = ((vlc() & 1) != 0) != term;
    if (is_ivm) {
      if (!s_.parity_frame_odd) {
        s_.parity_c9_odd = term;
      }
      s_.parity_frame_odd = s_.parity_frame_odd && (s_.parity_c9_odd != term);
    } else {
      s_.parity_frame_odd = s_.parity_c9_odd;
    }
    // C9.0 is overwritten with the new ParityC9 (11.6.2)
    set_vlc((vlc() & ~1) | (s_.parity_c9_odd ? 1 : 0));
    // 19.6.2: IVM toggled on line 0 decides this frame's additional line (Shaker CS, B9, CO)
    if (on_first) {
      s_.interlacing_at_frame_start = is_ivm;
      s_.interlace_parity_owes = !s_.parity_frame_odd;
    }
    return;
  }
  case Type::Type2:
    // 19.6.3: IVM on during an odd frame's first line repeats line 0
    if (r8_interlace() == 3 && (previous & 3) != 3 && vcc() == 0 && vlc() == 0 && !s_.adjust && s_.parity_frame_odd) {
      s_.t2_repeat_line_zero = true;
    }
    // the other half: IVM disabled during the additional line
    if (s_.adjust && s_.on_interlace_line && !(r8_interlace() == 1 || r8_interlace() == 3)) {
      s_.t2_additional_line_cancelled = true;
    }
    return;
  case Type::Type3:
  case Type::Type4:
    // 19.5.5: "When R8 changes to 1 or 3, ParityC9 = C9.0"
    if (t_.uses_asic_ivm_counting && (r8_interlace() & 1) != 0 && (previous & 1) == 0) {
      s_.parity_c9_odd = (vlc() & 1) != 0;
    }
    return;
  case Type::Sy6545:
    return; // nothing is known of its parity
  }
}

template <class L>
void Crtc6845<L>::on_horizontal_total_written(int previous) {
  if (type_ == Type::Type0) {
    // ACCC 13.7.2: R0 grown out of 1 at C0 == 1 leaves C4's increment armed (the C4 <> R4 branch)
    if (previous != 1 || r0() <= 1) {
      return;
    }
    if (hcc() != 1 || vlc() != r9()) {
      return;
    }
    if (s_.adjust) {
      return;
    }
    s_.t0_r0_growth_overflow = true;
    return;
  }
  if (is_type1()) {
    // R0 raised at C0 == R0 on the frame's last line: half of the second RFD trigger (13.7.1.2)
    if (!s_.adjust && s_.last_line && hcc() == previous && r0() > hcc()) {
      s_.last_line_enlarged = true;
    }
  }
}

// A block output's R0 taken as if it had landed in the character before (ACCC 13.3 note 3: CRTC 1). The
// late comparison sees six bits (fitted to Shaker B6 and A4).
template <class L>
bool Crtc6845<L>::take_block_out_r0_before_the_wrap(int previous) {
  if (!s_.write_is_block_out || !has_before_wrap_ || hcc() != 0 || ((r0() ^ previous) & 0x3F) == 0) {
    return false;
  }
  s_ = before_wrap_;
  has_before_wrap_ = false;
  on_horizontal_total_written(previous);
  clock();
  return true;
}

template <class L>
bool Crtc6845<L>::advance_custom_line() {
  if (type_ == Type::Type0) {
    if (!s_.t0_r0_runaway) {
      // R0 = 0 on a last line (13.2.6): C4 increments without C9 returning to 0, and the management
      // stays on
      if (counters_are_managed() || !s_.last_line || s_.adjust || s_.t0_frozen_c4_spent) {
        return false;
      }
      set_vcc(vcc() + 1);
      s_.t0_frozen_c4_spent = true;
      s_.t0_r0_runaway = true;
      s_.last_line = false;
      s_.t0_adjust_latched = false;
      return true;
    }
    // the additional management left running (13.7.2.2): C9 counts on, wrapping, until it meets R5
    if (!counters_are_managed()) {
      return true;
    }
    set_vlc((vlc() + 1) & 0x1F);
    if (vlc() == r5()) {
      s_.t0_r0_runaway = false;
      begin_frame();
    }
    return true;
  }
  if (type_ == Type::Type2) {
    // 19.6.3: IVM disabled during the additional line: the counters carry on as an ordinary row
    if (s_.t2_additional_line_cancelled && s_.adjust && s_.on_interlace_line) {
      s_.t2_additional_line_cancelled = false;
      s_.adjust = false;
      s_.on_interlace_line = false;
      s_.last_line = false;
      s_.t2_overrunning = true;
      set_vlc(1);
      return false;
    }
    s_.t2_additional_line_cancelled = false;
    if (!s_.t2_repeat_line_zero) {
      return false;
    }
    s_.t2_repeat_line_zero = false;
    return true;
  }
  return false;
}

// CRTC 0: C4 takes the increment armed before C9 froze, once (ACCC 13.2.4).
template <class L>
void Crtc6845<L>::advance_frozen_line() {
  if (type_ != Type::Type0) {
    return;
  }
  if (s_.t0_frozen_c4_spent || vlc() != r9()) {
    return;
  }
  set_vcc(vcc() + 1);
  s_.t0_frozen_c4_spent = true;
}

template <class L>
void Crtc6845<L>::on_row_complete() {
  switch (type_) {
  case Type::Type0:
    // 19.8.1: with an odd R9 in IVM, ParityC9 = C4.0 xor ParityFrame
    if (r8_interlace() == 3 && (r9() & 1) != 0) {
      s_.parity_c9_odd = ((vcc() & 1) == 1) != s_.parity_frame_odd;
    }
    break;
  case Type::Type1:
  case Type::Type1B:
    // ParityC9 flips with each C4 while R9 is even; an RFD's test sees it outside IVM (Shaker D9)
    if (s_.rfd_parity_in_c9_test && r8_interlace() != 3 && (r9() & 1) == 0) {
      s_.parity_c9_odd = !s_.parity_c9_odd;
      s_.rfd_parity_odd = !s_.rfd_parity_odd;
    }
    break;
  case Type::Type2:
    // C4 wrapped past 127 back to 0: a new frame
    if (s_.t2_overrunning && vcc() == 0) {
      s_.t2_overrunning = false;
      begin_frame();
    }
    break;
  default: break;
  }
}

template <class L>
void Crtc6845<L>::on_line_ending() {
  if (is_type1()) {
    // the second RFD trigger: the last-line condition cancelled during the enlarged line (13.7.1.2)
    if (!s_.last_line_enlarged) {
      return;
    }
    s_.last_line_enlarged = false;
    if (s_.last_line || s_.adjust) {
      return;
    }
    s_.rfd_parity_in_c9_test = true;
    s_.rfd_parity_locked = true;
    // 11.6.1: the status is granted only if the parity-folded test fails
    s_.vma_from_start_address = !scanline_matches_r9();
    // the RFD's own copy of the new frame's parity (11.6.2; Shaker D9 G-I)
    s_.rfd_parity_latched = true;
    s_.rfd_parity_odd = !s_.parity_c9_odd;
    return;
  }
  if (type_ == Type::Type2) {
    s_.t2_c9_at_line_end = vlc();
  }
}

template <class L>
void Crtc6845<L>::on_line_advanced() {
  if (type_ == Type::Type2) {
    // C9.IVM restarts with C9, and again after C9 == R9/2 (19.8.3)
    s_.t2_c9_ivm = vlc() == 0 || s_.t2_c9_at_line_end == (r9() >> 1) ? 0 : (s_.t2_c9_ivm + 1) & 0x1F;
  }
}

// ---- the ASICs' status (R10 and R11 on CRTC 3 and 4, ACCC 21.3.4) ----

template <class L>
std::uint8_t Crtc6845<L>::asic_status1() const {
  const int r0v = r0(), r1v = r1(), r2v = r2();
  int v = 0x40;  // bit 6 always 1
  if (hcc() == r0v) v |= 0x01;
  if (hcc() != r0v / 2) v |= 0x02;
  if (!(r0v >= r1v && hcc() == r1v - 1)) v |= 0x04;
  if (hcc() != r2v) v |= 0x08;
  if (hcc() != ((r2v + r3_hsync_width()) & 0xFF)) v |= 0x10;
  // bit 5 counts lines from the start of VSYNC (Shaker DU)
  const int r3h = regs_[R3] >> 4;
  if (r3h > 0) {
    if (s_.lines_since_vsync != r3h - 1) v |= 0x20;
  } else if (s_.lines_since_vsync < 15) {
    v |= 0x20;
  }
  // bit 7: the pointer's low byte is about to wrap
  const bool wrapping = hcc() < r0v ? (s_.ma & 0xFF) == 0xFF : (s_.ma_prime & 0xFF) == 0x00;
  if (!wrapping) v |= 0x80;
  return static_cast<std::uint8_t>(v);
}

template <class L>
std::uint8_t Crtc6845<L>::asic_status2() const {
  const int r0v = r0(), r9v = r9();
  const bool last_char = vlc() == r9v && hcc() == r0v;
  int v = 0;  // bit 6 always 0
  // bit 4: the adjustment counter equals R5 (Shaker DU)
  if (r5() == 0 || (s_.adjust && hcc() == r0v && vtac() + 1 >= r5())) v |= 0x10;
  if (!(last_char && vcc() == r4() && !s_.adjust)) v |= 0x01;
  if (!(last_char && vcc() == r6() - 1)) v |= 0x02;
  if (!(last_char && vcc() == r7() - 1)) v |= 0x04;
  if ((cfc() & 0x10) != 0) v |= 0x08;
  if (vlc() != r9v) v |= 0x20;
  if ((vlc() == r9v && hcc() == r0v) || (vlc() == 0 && hcc() < r0v)) v |= 0x80;
  return static_cast<std::uint8_t>(v);
}

// ---- the register file, per type ----

template <class L>
std::uint8_t Crtc6845<L>::asic_register_width(int r, std::uint8_t v) {
  // ACCC 4.3's widths, as on the discrete chips (R9 = &27 counts to 7, not 39)
  switch (r) {
  case 4: case 6: case 7: case 10: return static_cast<std::uint8_t>(v & 0x7F);
  case 12: case 14: return static_cast<std::uint8_t>(v & 0x3F);
  case 5: case 9: case 11: return static_cast<std::uint8_t>(v & 0x1F);
  case 8: return static_cast<std::uint8_t>(v & 0xF3);
  default: return v;
  }
}

template <class L>
bool Crtc6845<L>::read_register(int& data) {
  const int r = s_.address_register & 0x1F;
  switch (type_) {
  case Type::Type0:
    switch (r) {
    case R12: case R14: case R16: data = regs_[static_cast<std::size_t>(r)] & 0x3F; break;
    case R13: case R15: case R17: data = regs_[static_cast<std::size_t>(r)]; break;
    default: data = 0; break;  // write-only and non-existent registers read 0
    }
    return true;
  case Type::Type1:
  case Type::Type1B:
    switch (r) {
    case R14: data = regs_[R14] & 0x3F; break;
    case R15: data = regs_[R15]; break;
    case R16:
      data = regs_[R16] & 0x3F;
      s_.status &= static_cast<std::uint8_t>(0xFF ^ (1 << 6));  // reading R16 clears status bit 6
      break;
    case R17:
      data = regs_[R17];
      s_.status &= static_cast<std::uint8_t>(0xFF ^ (1 << 6));
      break;
    case 31: data = 0xFF; break;  // the dummy register (CPCWiki)
    default: data = 0; break;
    }
    return true;
  case Type::Type2:
    switch (r) {
    case R14: case R16: data = regs_[static_cast<std::size_t>(r)] & 0x3F; break;
    case R15: case R17: data = regs_[static_cast<std::size_t>(r)]; break;
    default: data = 0; break;  // driven 0, not floating (ACCC 21.2.2, 28.1.9)
    }
    return true;
  case Type::Sy6545:
    switch (r) {
    case R12: case R14: case R16: data = regs_[static_cast<std::size_t>(r)] & 0x3F; break;
    case R13: case R15: case R17: data = regs_[static_cast<std::size_t>(r)]; break;
    case R18: data = regs_[R18] & 0x3F; break;
    case R19: data = regs_[R19]; break;
    default: data = 0; break;
    }
    if (r == R16 || r == R17) {
      s_.status &= static_cast<std::uint8_t>(0xFF ^ (1 << 6));  // reading the light pen clears its status
    }
    return true;
  case Type::Type3:
  case Type::Type4:
    // Only the three low bits of the register number decode (ACCC 21.2.3)
    switch (r & 0x07) {
    case 0: data = regs_[R16] & 0x3F; break;
    case 1: data = regs_[R17]; break;
    case 2: data = asic_status1(); break;
    case 3: data = asic_status2(); break;
    case 4: data = regs_[R12] & 0x3F; break;
    case 5: data = regs_[R13]; break;
    case 6: data = regs_[R14] & 0x3F; break;
    case 7: data = regs_[R15]; break;
    }
    return true;
  }
  return true;
}

template <class L>
void Crtc6845<L>::write_register(int data) {
  const int r = s_.address_register & 0x1F;
  const auto v = static_cast<std::uint8_t>(data);
  auto& reg = regs_[static_cast<std::size_t>(r)];
  switch (type_) {
  case Type::Type0:
    switch (r) {
    case R0: case R1: case R2: case R3: case R13: case R15: reg = v; break;
    case R4: case R6: case R7: case R10: reg = static_cast<std::uint8_t>(v & 0x7F); break;
    case R12: case R14: reg = static_cast<std::uint8_t>(v & 0x3F); break;
    case R5: case R9: case R11: reg = static_cast<std::uint8_t>(v & 0x1F); break;
    case R8: reg = static_cast<std::uint8_t>(v & 0xF3); break;
    default: break;
    }
    return;
  case Type::Type1:
  case Type::Type1B:
  case Type::Type2:
    switch (r) {
    case R0: case R1: case R2: case R13: case R15: reg = v; break;
    case R4: case R6: case R7: reg = static_cast<std::uint8_t>(v & row_mask_); break;
    case R10: reg = static_cast<std::uint8_t>(v & 0x7F); break;
    case R12: case R14: reg = static_cast<std::uint8_t>(v & 0x3F); break;
    case R5: case R9: case R11: reg = static_cast<std::uint8_t>(v & 0x1F); break;
    case R3: reg = static_cast<std::uint8_t>(v & 0x0F); break;
    case R8: reg = static_cast<std::uint8_t>(v & 0x03); break;
    default: break;
    }
    return;
  case Type::Sy6545:
    switch (r) {
    case R0: case R1: case R2: case R13: case R15: reg = v; break;
    case R4: case R6: case R7: case R10: reg = static_cast<std::uint8_t>(v & 0x7F); break;
    case R12: case R14: reg = static_cast<std::uint8_t>(v & 0x3F); break;
    case R5: case R9: case R11: reg = static_cast<std::uint8_t>(v & 0x1F); break;
    case R3: reg = static_cast<std::uint8_t>(v & 0x0F); break;
    case R8: reg = static_cast<std::uint8_t>(v & 0x03); break;
    case R18: reg = static_cast<std::uint8_t>(v & 0x3F); break;
    case R19: reg = v; break;
    default: break;  // R16/R17 are the light pen latch, R31 triggers the transparent access
    }
    return;
  case Type::Type3:
  case Type::Type4:
    if (r < 16) {
      reg = asic_register_width(r, v);
    }
    return;
  }
}

template <class L>
bool Crtc6845<L>::read_status(int& data) {
  switch (type_) {
  case Type::Type0:
    // ACCC 21.3.2: CRTC 0 returns 255 or 127 apparently at random; decided by C0 here, for determinism
    data = (hcc() & 1) != 0 ? 255 : 127;
    return true;
  case Type::Type1:
  case Type::Type1B: data = s_.status; return true;  // ACCC 21.3.1: only CRTC 1 has one, on &BE00
  case Type::Type2: data = 255; return true;
  case Type::Sy6545:
    // bit 7 reads 1 (the callers wait for it), bit 6 is the light pen latch, bit 5 follows VSYNC
    // (the Microbee's keyboard repeat paces itself on it).
    data = 0x80 | (s_.status & 0x40) | (s_.vsync ? 0x20 : 0);
    return true;
  case Type::Type3:
  case Type::Type4: return read_register(data);  // &BE00 is a second read port (ACCC 21.2.3)
  }
  return false;
}

// Mirrors the serialiser field for field (less, and a reset leaves state behind).
template <class L>
void Crtc6845<L>::reset_engine_state() {
  has_before_wrap_ = false;
  s_.first_line_of_frame = false;
  s_.last_line = false;
  s_.adjust = false;
  s_.adjust_c4_done = false;
  s_.interlace_parity_owes = false;
  s_.interlacing_at_frame_start = false;
  s_.on_interlace_line = false;
  s_.parity_frame_odd = false;
  s_.parity_r6_odd = false;
  s_.parity_c9_odd = false;
  s_.vma_from_start_address = true;
  s_.frame_start_split = -1;
  s_.rfd_parity_in_c9_test = false;
  s_.rfd_parity_locked = false;
  s_.last_line_enlarged = false;
  s_.mid_vsync_owed = false;
  s_.display_unskewed = false;
  s_.display_history = 0;
  s_.vsync_latched = false;
  s_.vsync_line_uncounted = false;
  s_.ghost_vsync = false;
  s_.lines_since_vsync = 1000;
  s_.border_r6 = false;
  s_.r6_conflict = false;
  s_.ma_prime = 0;
}

template <class L>
void Crtc6845<L>::sync_fields(emu::StateArchive& ar, State& s) {
  ar.sync("clk", s.clk);
  ar.sync("hsync", s.hsync);
  ar.sync("vsync", s.vsync);
  ar.sync("disptmg", s.disptmg);
  ar.sync("cudisp", s.cudisp);
  ar.sync("ma", s.ma);
  ar.sync("ra", s.ra);
  ar.sync("address_register", s.address_register);
  ar.sync("status", s.status);
  ar.sync("hcc", s.hcc);
  ar.sync("hsc", s.hsc);
  ar.sync("vcc", s.vcc);
  ar.sync("vsc", s.vsc);
  ar.sync("vlc", s.vlc);
  ar.sync("vtac", s.vtac);
  ar.sync("cfc", s.cfc);
  ar.sync("in_reset", s.in_reset);
  ar.sync("latch_hdisp", s.latch_hdisp);
  ar.sync("latch_vdisp", s.latch_vdisp);
  ar.sync("soft_scroll_rows", s.soft_scroll_rows);
  ar.sync("write_is_block_out", s.write_is_block_out);
  ar.sync("border_on_second_byte", s.border_on_second_byte);
  ar.sync("c0_wrapped_at_r0", s.c0_wrapped_at_r0);
  ar.sync("r6_conflict", s.r6_conflict);
  ar.sync("first_line_of_frame", s.first_line_of_frame);
  ar.sync("last_line", s.last_line);
  ar.sync("adjust", s.adjust);
  ar.sync("adjust_c4_done", s.adjust_c4_done);
  ar.sync("adjust_overflowing", s.adjust_overflowing);
  ar.sync("interlace_parity_owes", s.interlace_parity_owes);
  ar.sync("interlacing_at_frame_start", s.interlacing_at_frame_start);
  ar.sync("on_interlace_line", s.on_interlace_line);
  ar.sync("parity_frame_odd", s.parity_frame_odd);
  ar.sync("parity_r6_odd", s.parity_r6_odd);
  ar.sync("parity_c9_odd", s.parity_c9_odd);
  ar.sync("vma_from_start_address", s.vma_from_start_address);
  ar.sync("rfd_parity_in_c9_test", s.rfd_parity_in_c9_test);
  ar.sync("stored_at_r1", s.stored_at_r1);
  ar.sync("ma_prime_before_r1_store", s.ma_prime_before_r1_store);
  ar.sync("vma_from_start_address_before_r1_store", s.vma_from_start_address_before_r1_store);
  ar.sync("rfd_parity_locked", s.rfd_parity_locked);
  ar.sync("rfd_parity_latched", s.rfd_parity_latched);
  ar.sync("rfd_parity_odd", s.rfd_parity_odd);
  ar.sync("last_line_enlarged", s.last_line_enlarged);
  ar.sync("mid_vsync_owed", s.mid_vsync_owed);
  ar.sync("parity_frame_odd_before", s.parity_frame_odd_before);
  ar.sync("display_unskewed", s.display_unskewed);
  ar.sync("display_history", s.display_history);
  ar.sync("cursor_history", s.cursor_history);
  ar.sync("fields", s.fields);
  ar.sync("r1_met_this_line", s.r1_met_this_line);
  ar.sync("vsync_latched", s.vsync_latched);
  ar.sync("lines_since_vsync", s.lines_since_vsync);
  ar.sync("border_r6", s.border_r6);
  ar.sync("r6_zero_at_frame_start", s.r6_zero_at_frame_start);
  ar.sync("ma_prime", s.ma_prime);
  ar.sync("line_reached_c0_two", s.line_reached_c0_two);
  ar.sync("previous_line_reached_c0_two", s.previous_line_reached_c0_two);
  ar.sync("counters_managed_at_line_end", s.counters_managed_at_line_end);
  ar.sync("adjust_held", s.adjust_held);
  ar.sync("hsync_ended_this_character", s.hsync_ended_this_character);
  ar.sync("frame_start_split", s.frame_start_split);
  ar.sync("vsync_line_uncounted", s.vsync_line_uncounted);
  ar.sync("vsync_latch_c4", s.vsync_latch_c4);
  ar.sync("ghost_vsync", s.ghost_vsync);
  ar.sync("t0_adjust_latched", s.t0_adjust_latched);
  ar.sync("t0_c9_managed", s.t0_c9_managed);
  ar.sync("t0_ivm_status", s.t0_ivm_status);
  ar.sync("t0_frozen_c4_spent", s.t0_frozen_c4_spent);
  ar.sync("t0_r0_growth_overflow", s.t0_r0_growth_overflow);
  ar.sync("t0_r0_runaway", s.t0_r0_runaway);
  ar.sync("t2_c9_ivm", s.t2_c9_ivm);
  ar.sync("t2_c9_at_line_end", s.t2_c9_at_line_end);
  ar.sync("t2_repeat_line_zero", s.t2_repeat_line_zero);
  ar.sync("t2_additional_line_cancelled", s.t2_additional_line_cancelled);
  ar.sync("t2_overrunning", s.t2_overrunning);
  ar.sync("t2_last_line_management", s.t2_last_line_management);
  ar.sync("t2_previous_last_line", s.t2_previous_last_line);
  ar.sync("t2_hsync_at_line_start", s.t2_hsync_at_line_start);
  ar.sync("t2_ignored_write_this_line", s.t2_ignored_write_this_line);
}

template <class L>
void Crtc6845<L>::sync_state(emu::StateArchive& ar) {
  ar.section("crtc6845", 1, [&] {
    ar.sync_array("registers", std::span(regs_));
    sync_fields(ar, s_);
    // a frame can end inside the character that kept it (CRTC 1 starts its VSYNC as C0 wraps)
    ar.sync("before_wrap", has_before_wrap_);
    if (has_before_wrap_) {
      ar.section("before_wrap_state", 1, [&] { sync_fields(ar, before_wrap_); });
    }
  });
}

} // namespace vitrine::devices
