// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64) @ 27231db3ee,
//   VCCore/Components/VICII/VICII.cpp, VICIICycles.cpp, VICIIDraw.cpp, VICIIMemory.cpp,
//   VICIISprites.cpp, VICIITable.cpp, GPL-3.0-or-later (dual-licensed with MPL-2.0; taken under the GPL)
//
// Quotations marked [C.B.] are from Christian Bauer's "The MOS 6567/6569 video controller (VIC-II) and
// its application in the Commodore 64", as VirtualC64 quotes them.

#include "devices/video/vic2/vic2.h"

#include <algorithm>
#include <bit>
#include <string>

namespace vitrine::devices {

namespace {

constexpr bool bit(unsigned value, int n) { return ((value >> n) & 1) != 0; }

} // namespace

Vic2::Vic2(Vic2Revision revision) : revision_(revision) {
  set_revision(revision);
  power_on();
}

void Vic2::set_revision(Vic2Revision revision) {
  revision_ = revision;
  // (PAL video: 312 lines; the 6572's line is the NTSC chips' 65 cycles)
  pal_ = revision == Vic2Revision::Pal6569R1 || revision == Vic2Revision::Pal6569R3 ||
         revision == Vic2Revision::Pal8565 || revision == Vic2Revision::PalN6572;
  is856x_ = revision == Vic2Revision::Pal8565 || revision == Vic2Revision::Ntsc8562;
  gray_dot_bug_ = is856x_;
  ic_glue_ = is856x_;
  delayed_lp_irqs_ = revision == Vic2Revision::Pal6569R1 || revision == Vic2Revision::Ntsc6567R56A;
  switch (revision) {
    case Vic2Revision::Ntsc6567R56A:
      cycles_ = 64;
      lines_ = 262;
      break;
    case Vic2Revision::Ntsc6567R8:
    case Vic2Revision::Ntsc8562:
      cycles_ = 65;
      lines_ = 263;
      break;
    case Vic2Revision::PalN6572:
      cycles_ = 65;  // VICE's chip model: the 6567R8's cycle table, 312 lines
      lines_ = 312;
      break;
    default:
      cycles_ = 63;
      lines_ = 312;
      break;
  }

  // Sprite s's pointer is fetched in Phi1 of cycle P(s), its first data byte in Phi2 of P(s), the second
  // in Phi1 of P(s)+1, the third in Phi2 of P(s)+1. VirtualC64 performs a cycle's Phi2 sprite fetches at
  // the start of the next cycle (before that cycle's drawing). BA is low from P(s)-3 to P(s)+1, so
  // that AEC is the VIC's by the first data byte.
  cycle_info_.fill(CycleInfo{});
  const int p0 = cycles_ == 63 ? 58 : 59;  // (the 63-cycle PAL line's sprites a cycle earlier)
  const auto wrap = [&](int c) { return ((c - 1) % cycles_ + cycles_) % cycles_ + 1; };
  for (int s = 0; s < 8; ++s) {
    const int p = wrap(p0 + 2 * s);
    cycle_info_[static_cast<std::size_t>(p)].pointer = static_cast<std::int8_t>(s);
    cycle_info_[static_cast<std::size_t>(wrap(p + 1))].s1_prev = static_cast<std::int8_t>(s);
    cycle_info_[static_cast<std::size_t>(wrap(p + 1))].second = static_cast<std::int8_t>(s);
    cycle_info_[static_cast<std::size_t>(wrap(p + 2))].s3_prev = static_cast<std::int8_t>(s);
    cycle_info_[static_cast<std::size_t>(wrap(p + 2))].finalize = static_cast<std::int8_t>(s);
    for (int c = p - 3; c <= p + 1; ++c) {
      cycle_info_[static_cast<std::size_t>(wrap(c))].ba_sprites |= static_cast<std::uint8_t>(1 << s);
    }
  }
}

void Vic2::power_on() {
  clock_ = 0;
  // the first tick starts line 0
  line_ = lines_ - 1;
  cycle_ = cycles_;
  reg_ = Registers{};
  delayed_ = Registers{};
  raster_irq_line_ = 0;
  latched_lpx_ = latched_lpy_ = 0;
  mem_select_ = 0;
  irr_ = imr_ = 0;
  irq_line_ = false;
  refresh_counter_ = 0xFF;
  x_counter_ = 0;
  // the counter starts at the frame's last line, so that the first line is raster 0 (VirtualC64)
  y_counter_ = static_cast<std::uint32_t>(lines_);
  vc_ = vc_base_ = 0;
  rc_ = 0;
  video_matrix_.fill(0);
  color_line_.fill(0);
  vmli_ = 0;
  sr_ = {};
  sprite_sr_.fill(SpriteShifter{});
  sprite_sr_active_ = 0;
  sprite_sprite_collision_ = sprite_background_collision_ = 0;
  ss_clear_ = 0;
  ff_current_ = ff_delayed_ = FrameFlipflops{};
  vertical_ff_set_cond_ = false;
  left_cmp_ = left_comparison();
  right_cmp_ = right_comparison();
  upper_cmp_ = upper_comparison();
  lower_cmp_ = lower_comparison();
  line_matches_irq_line_ = false;
  bad_line_ = false;
  den_was_set_in_line30_ = false;
  display_state_ = false;
  mc_.fill(0);
  // VICE's testprog VICII/spritemcbase: the 656x powers up with MCBASE at 63, the 856x at 0
  mcbase_.fill(is856x_ ? 0x00 : 0x3F);
  sprite_ptr_.fill(0);
  is_first_dma_cycle_ = is_second_dma_cycle_ = 0;
  sprite_display_ = sprite_display_delayed_ = 0;
  sprite_dma_on_off_ = 0;
  expansion_ff_ = 0xFF;
  cleared_bits_in_d017_ = 0;
  collision_.fill(0);
  lp_line_ = true;
  lp_irq_has_occurred_ = false;
  ultimax_ = false;
  data_bus_phi1_ = data_bus_phi2_ = 0;
  bank_addr_ = 0;
  bank_target_ = 0;
  ba_.clear();
  g_access_result_.clear();
  delay_ = 0;
  frame_done_ = false;
  buffer_offset_ = 0;
  row_ = 0;
  drawing_ = 0;
  for (auto& f : frames_) {
    f.fill(0);
  }
  z_buffer_.fill(0);
}

// ---------------------------------------------------------------------------------------------------
// The cycle
// ---------------------------------------------------------------------------------------------------

// Each cycle in this order (VirtualC64's):
//   the previous cycle's Phi2 sprite fetches
//   Phi1: the frame logic, the drawing, the fetch
//   Phi2: the raster interrupt, the sprite logic, VC/RC, BA, the c-access
void Vic2::tick() {
  ++clock_;
  if (ss_clear_ > 0) {
    --ss_clear_;
  }
  // on to the next cycle (the current one stays current through the CPU's half, as the registers'
  // timing needs)
  if (cycle_ >= cycles_) {
    end_line();
  } else {
    ++cycle_;
  }
  const int c = cycle_;
  const CycleInfo& info = cycle_info_[static_cast<std::size_t>(c)];
  const auto sprite_dma_before = sprite_dma_on_off_;
  const bool ba_before = ba_.current() != 0;

  if (c == 1) {
    begin_line();
  }
  if (c == 2) {
    // a light pen held low at the start of the frame triggers at once
    if (!lp_line_ && line_ == 0) {
      check_lightpen_irq_at_frame_start();
    }
  }

  // ---- the previous cycle's Phi2 fetches ----
  if (info.s3_prev >= 0) {
    s_access3(info.s3_prev);
  }
  if (info.s1_prev >= 0) {
    s_access1(info.s1_prev);
  }

  // the raster counter wraps to 0 in cycle 2 of line 0
  if (c == 2 && line_ == 0) {
    y_counter_ = 0;
    check_raster_irq();
  }

  // ---- Phi1: the frame logic ----
  check_vertical_frame_ff();
  if (c == 1 && vertical_ff_set_cond_) {
    set_vertical_frame_ff(true);
  }
  if (c == 17) {
    // "If the X coordinate reaches the left comparison value and the vertical border flip flop is not
    //  set, the main flip flop is reset." [C.B.]
    if (left_cmp_ == 24 && !ff_current_.vertical && !vertical_ff_set_cond_) {
      set_main_frame_ff(false);
    }
  } else if (c == 18) {
    if (left_cmp_ == 31 && !ff_current_.vertical && !vertical_ff_set_cond_) {
      set_main_frame_ff(false);
    }
  } else if (c == 56) {
    // "If the X coordinate reaches the right comparison value, the main border flip flop is set."
    if (right_cmp_ == 335) {
      set_main_frame_ff(true);
    }
  } else if (c == 57) {
    if (right_cmp_ == 344) {
      set_main_frame_ff(true);
    }
  }

  // ---- Phi1: drawing ----
  if (c == 18) {
    sr_.can_load = true;  // entering the display window's columns
  }
  draw_canvas();
  if (c == 18) {
    draw_border17();
  } else if (c == 56) {
    draw_border55();
  } else {
    draw_border();
  }
  draw_sprites();
  if (c == 57) {
    sr_.can_load = false;
  }

  // ---- Phi1: the fetch ----
  if (info.finalize >= 0) {
    is_second_dma_cycle_ = 0;
  }
  if (info.pointer >= 0) {
    p_access(info.pointer);
  } else if (info.second >= 0) {
    s_access2(info.second);
  } else if (c >= 11 && c <= 15) {
    r_access();  // the five DRAM refreshes
  } else if (c >= 16 && c <= 55) {
    g_access();
  } else {
    i_access();
  }

  // ---- Phi2: the raster interrupt ----
  if (c == 1) {
    check_raster_irq();
  }

  // ---- Phi2: the sprite logic ----
  if (c == 16) {
    turn_sprite_dma_off();
  } else if (c == 55) {
    turn_sprite_dma_on();
  } else if (c == 56) {
    turn_sprite_dma_on();
    expansion_ff_ ^= reg_.spr_expand_y;
  } else if (c == 58) {
    sprite_display_delayed_ = sprite_display_;
    turn_sprites_on_or_off();
  } else if (c == 59) {
    sprite_display_delayed_ = sprite_display_;
  }

  // ---- Phi2: VC and RC ----
  if (c == 14) {
    // "In the first phase of cycle 14 of each line, VC is loaded from VCBASE (VCBASE->VC) and VMLI is
    //  cleared. If there is a Bad Line Condition in this phase, RC is also reset to zero." [C.B.]
    vc_ = vc_base_;
    vmli_ = 0;
    if (bad_line_) {
      rc_ = 0;
    }
  } else if (c == 58) {
    // "In the first phase of cycle 58, the VIC checks if RC=7. If so, the video logic goes to idle
    //  state and VCBASE is loaded from VC (VC->VCBASE). If the video logic is in display state
    //  afterwards (this is always the case if there is a Bad Line Condition), RC is incremented."
    if (rc_ == 7) {
      display_state_ = bad_line_;
      vc_base_ = vc_;
    }
    if (display_state_) {
      rc_ = static_cast<std::uint8_t>((rc_ + 1) & 7);
    }
  }

  // ---- Phi2: BA ----
  if (c >= 12 && c <= 54) {
    update_ba(bad_line_ ? 1 : 0);
  } else {
    update_ba(static_cast<std::uint8_t>(sprite_dma_on_off_ & info.ba_sprites));
  }
  ba_late_ = !ba_before && ba_.current() != 0 && (c < 12 || c > 54) && (sprite_dma_before & info.ba_sprites) == 0;

  // ---- Phi2: the c-access ----
  if (c >= 15 && c <= 54 && bad_line_) {
    c_access();
  }
  if (c == 15) {
    cleared_bits_in_d017_ = 0;
  }

  // ---- the end of the cycle ----
  data_bus_phi2_ = 0xFF;
  x_counter_ = static_cast<std::uint16_t>(x_counter_ + 8);
  buffer_offset_ += 8;
  if (delay_ != 0) {
    process_delayed();
  }
  if (ss_clear_ == 1) {
    sprite_sprite_collision_ = 0;  // (no pixels drawn this cycle)
    ss_clear_ = 0;
  }
  if (c == 14) {
    x_counter_ = 0;
  }
}

void Vic2::begin_line() {
  if (line_ == 0) {
    // "An 8 bit refresh counter (REF) is used to generate 256 DRAM row addresses. The counter is reset
    //  to $ff in raster line 0 and decremented by 1 after each refresh access." [C.B.]
    refresh_counter_ = 0xFF;
    // "Once somewhere outside of the range of raster lines $30-$f7, VCBASE is reset to zero. This is
    //  presumably done in raster line 0." [C.B.]
    vc_base_ = 0;
    lp_irq_has_occurred_ = false;
  }
  vertical_ff_set_cond_ = false;
  // the raster counter counts on in cycle 1, except into line 0 (it wraps in cycle 2)
  if (line_ != 0) {
    ++y_counter_;
  }
  // DEN in any cycle of line $30 enables badlines for the frame (checked here and on writes)
  if (y_counter_ == 0x30) {
    den_was_set_in_line30_ = (reg_.ctrl1 & 0x10) != 0;
  }
  if ((bad_line_ = bad_line_condition())) {
    delay_ |= kSetDisplayState;
  }
  buffer_offset_ = 0;
  if (line_ == vblank_first()) {
    // the frame is complete: present it, and draw the next
    drawing_ = 1 - drawing_;
    frame_done_ = true;
  }
  row_ = (line_ - vblank_first() + lines_) % lines_;
}

void Vic2::end_line() {
  if (vertical_ff_set_cond_) {
    set_vertical_frame_ff(true);
  }
  z_buffer_.fill(0);
  cycle_ = 1;
  if (++line_ >= lines_) {
    line_ = 0;
  }
}

void Vic2::process_delayed() {
  if ((delay_ & kUpdateIrqLine) != 0) {
    irq_line_ = (irr_ & imr_) != 0;
  }
  if ((delay_ & kUpdateFlipflops) != 0) {
    ff_delayed_ = ff_current_;
  }
  if ((delay_ & kSetDisplayState) != 0) {
    display_state_ = display_state_ || bad_line_;
  }
  if ((delay_ & kUpdateRegisters) != 0) {
    delayed_ = reg_;
  }
  if ((delay_ & kLpTransition) != 0) {
    check_lightpen_irq();
  }
  if ((delay_ & kUpdateBankAddr) != 0) {
    bank_addr_ = static_cast<std::uint16_t>(bank_target_ << 14);
  }
  if ((delay_ & kClrSprSprColl) != 0) {
    sprite_sprite_collision_ = 0;
  }
  if ((delay_ & kClrSprBgColl) != 0) {
    sprite_background_collision_ = 0;
  }
  delay_ = 0;
}

void Vic2::update_ba(std::uint8_t value) {
  if (value != ba_.current()) {
    if (value != 0) {
      ba_.write(value, clock_);
    } else {
      ba_.clear();
    }
  }
}

bool Vic2::bad_line_condition() const {
  // "A Bad Line Condition is given at any arbitrary clock cycle, if at the negative edge of Phi0 at the
  //  beginning of the cycle RASTER >= $30 and RASTER <= $f7 and the lower three bits of RASTER are equal
  //  to YSCROLL and if the DEN bit was set during an arbitrary cycle of raster line $30." [C.B.]
  return y_counter_ >= 0x30 && y_counter_ <= 0xF7 && (y_counter_ & 7) == (reg_.ctrl1 & 7u) &&
         den_was_set_in_line30_;
}

void Vic2::check_raster_irq() {
  // in the line's last cycle the comparison is with the next line
  const std::uint32_t counter = is_last_cycle() ? y_counter_ + 1 : y_counter_;
  const bool match = raster_irq_line_ == counter;
  if (match && !line_matches_irq_line_) {
    trigger_irq(1);
  }
  line_matches_irq_line_ = match;
}

void Vic2::check_vertical_frame_ff() {
  if (y_counter_ == upper_cmp_) {
    if ((reg_.ctrl1 & 0x10) != 0) {
      set_vertical_frame_ff(false);
    }
  } else if (y_counter_ == lower_cmp_) {
    vertical_ff_set_cond_ = true;  // set in cycle 1 of the next line
  }
}

void Vic2::set_vertical_frame_ff(bool value) {
  if (value != ff_delayed_.vertical) {
    ff_current_.vertical = value;
    delay_ |= kUpdateFlipflops;
  }
}

void Vic2::set_main_frame_ff(bool value) {
  if (value != ff_delayed_.main) {
    ff_current_.main = value;
    delay_ |= kUpdateFlipflops;
  }
}

// ---------------------------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------------------------

void Vic2::set_ultimax(bool on) { ultimax_ = on; }

void Vic2::set_bank(int bank, bool ddr) {
  bank &= 3;
  if (!ic_glue_) {
    // discrete glue logic switches at once
    bank_addr_ = static_cast<std::uint16_t>(bank << 14);
    bank_target_ = bank;
    return;
  }
  // The C64C's glue passes through an intermediate bank for a cycle (VICE's testprog fetchsplit)
  static constexpr std::uint8_t kViaPa[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 3}, {0, 3, 2, 3}, {0, 1, 2, 3}};
  static constexpr std::uint8_t kViaDdr[4][4] = {{0, 1, 2, 3}, {1, 1, 3, 3}, {2, 3, 2, 3}, {0, 3, 3, 3}};
  const int from = bank_addr_ >> 14;
  const int via = ddr ? kViaDdr[from][bank] : kViaPa[from][bank];
  bank_addr_ = static_cast<std::uint16_t>(via << 14);
  bank_target_ = bank;
  delay_ |= kUpdateBankAddr;
}

bool Vic2::is_char_rom_addr(std::uint16_t addr) const {
  if (bus_.video_read != nullptr) {
    return false;
  }
  const int page = (addr | bank_addr_) >> 12;
  return page == 1 || page == 9;
}

std::uint8_t Vic2::mem_access(std::uint16_t addr, bool phi2) {
  if (bus_.video_read != nullptr) {
    return bus_.video_read(bus_.video_read_context, addr, phi2);
  }
  const auto a = static_cast<std::uint16_t>(bank_addr_ | (addr & 0x3FFF));
  const int page = a >> 12;
  if (ultimax_) {
    // in Ultimax mode $3000, $7000, $B000 and $F000 of the VIC's view are the cartridge's ROMH
    if ((page & 3) == 3) {
      return bus_.romh != nullptr ? bus_.romh[0x1000 | (a & 0x0FFF)] : bus_.ram[a];
    }
    return bus_.ram[a];
  }
  if (page == 1 || page == 9) {
    return bus_.char_rom[a & 0x0FFF];
  }
  return bus_.ram[a];
}

void Vic2::r_access() {
  data_bus_phi1_ = mem_access(static_cast<std::uint16_t>(0x3F00 | refresh_counter_), false);
  --refresh_counter_;
}

void Vic2::i_access() { data_bus_phi1_ = mem_access(0x3FFF, false); }

void Vic2::c_access() {
  if (ba_.delayed(clock_) != 0) {
    // |VM13|VM12|VM11|VM10|VC9|...|VC0|
    const auto addr = static_cast<std::uint16_t>((mem_select_ & 0xF0) << 6 | vc_);
    data_bus_phi2_ = mem_access(addr, true);
    video_matrix_[vmli_ % 40] = data_bus_phi2_;
    color_line_[vmli_ % 40] = static_cast<std::uint8_t>(bus_.color_ram[vc_ & 0x3FF] & 0x0F);
  } else {
    // "In the first three cycles after BA went low, the VIC reads $ff as character pointers and as color
    //  information the lower 4 bits of the opcode after the access to $d011." [C.B.]
    data_bus_phi2_ = 0xFF;
    video_matrix_[vmli_ % 40] = 0xFF;
    color_line_[vmli_ % 40] = static_cast<std::uint8_t>((bus_.cpu_data != nullptr ? *bus_.cpu_data : 0xFF) & 0x0F);
  }
}

std::uint16_t Vic2::g_access_addr(bool bmm, bool ecm) const {
  //  BMM=1: |CB13| VC9| VC8|VC7|VC6|VC5|VC4|VC3|VC2|VC1|VC0|RC2|RC1|RC0|
  //  BMM=0: |CB13|CB12|CB11|D7 |D6 |D5 |D4 |D3 |D2 |D1 |D0 |RC2|RC1|RC0|
  std::uint16_t addr = 0;
  if (bmm) {
    addr = static_cast<std::uint16_t>((mem_select_ & 0x08) << 10 | vc_ << 3 | rc_);
  } else {
    addr = static_cast<std::uint16_t>((mem_select_ & 0x0E) << 10 | video_matrix_[vmli_ % 40] << 3 | rc_);
  }
  // "If the ECM bit is set, the address generator always holds the address lines 9 and 10 low." [C.B.]
  if (ecm) {
    addr &= 0xF9FF;
  }
  return addr;
}

void Vic2::g_access() {
  if (display_state_) {
    std::uint16_t addr = 0;
    if (is856x_) {
      addr = g_access_addr(bit(delayed_.ctrl1, 5), bit(delayed_.ctrl1, 6));
    } else {
      // the 656x: a BMM change shows a cycle early, mixed with the old address when it turns to the
      // character ROM (VICE's testprog VICII/split-tests/modesplit)
      const bool old_bmm = bit(delayed_.ctrl1, 5);
      const bool new_bmm = bit(reg_.ctrl1, 5);
      const bool new_ecm = bit(reg_.ctrl1, 6);
      addr = g_access_addr(old_bmm || new_bmm, new_ecm);
      if (old_bmm != new_bmm) {
        const std::uint16_t old_addr = g_access_addr(old_bmm, bit(delayed_.ctrl1, 6));
        const std::uint16_t new_addr = g_access_addr(new_bmm, new_ecm);
        if (is_char_rom_addr(new_addr) && !is_char_rom_addr(old_addr)) {
          addr = static_cast<std::uint16_t>((new_addr & 0x3F00) | (old_addr & 0x00FF));
        }
      }
    }
    data_bus_phi1_ = mem_access(addr, false);
    // byte 0 the data, 1 the colour, 2 the character
    g_access_result_.write(static_cast<std::uint32_t>(data_bus_phi1_) |
                               static_cast<std::uint32_t>(color_line_[vmli_ % 40]) << 8 |
                               static_cast<std::uint32_t>(video_matrix_[vmli_ % 40]) << 16,
                           clock_);
    // "VC and VMLI are incremented after each g-access in display state."
    vc_ = static_cast<std::uint16_t>((vc_ + 1) & 0x3FF);
    vmli_ = static_cast<std::uint8_t>((vmli_ + 1) & 0x3F);
  } else {
    // idle state: $3FFF, or $39FF with ECM. In the cycle a DMA delay is triggered (a $D011 write making a badline
    // in idle state, the display state taken at this cycle's end) the real VIC-II fetches from $38FF (the 656x) or
    // $3807 (the 856x) instead (VICE's testprog VICII/vsp-tester, measured on several machines)
    const std::uint8_t ctrl1 = is856x_ ? delayed_.ctrl1 : reg_.ctrl1;
    std::uint16_t addr = bit(ctrl1, 6) ? 0x39FF : 0x3FFF;
    if ((delay_ & kSetDisplayState) != 0 && bad_line_) {
      addr = is856x_ ? 0x3807 : 0x38FF;
    }
    data_bus_phi1_ = mem_access(addr, false);
    g_access_result_.write(data_bus_phi1_, clock_);
  }
}

void Vic2::p_access(int sprite) {
  // |VM13|VM12|VM11|VM10| 1 | 1 | 1 | 1 | 1 | 1 | 1 | sprite |
  data_bus_phi1_ = mem_access(static_cast<std::uint16_t>((mem_select_ & 0xF0) << 6 | 0x03F8 | sprite), false);
  sprite_ptr_[static_cast<std::size_t>(sprite)] = static_cast<std::uint16_t>(data_bus_phi1_ << 6);
}

void Vic2::s_access1(int sprite) {
  const auto s = static_cast<std::size_t>(sprite);
  is_first_dma_cycle_ = static_cast<std::uint8_t>(1 << sprite);
  if (bit(sprite_dma_on_off_, sprite)) {
    if (ba_.delayed(clock_) != 0) {
      data_bus_phi2_ = mem_access(static_cast<std::uint16_t>(sprite_ptr_[s] | mc_[s]), true);
    }
    mc_[s] = static_cast<std::uint8_t>((mc_[s] + 1) & 0x3F);
  }
  sprite_sr_[s].chunk1 = data_bus_phi2_;
}

void Vic2::s_access2(int sprite) {
  const auto s = static_cast<std::size_t>(sprite);
  is_first_dma_cycle_ = 0;
  is_second_dma_cycle_ = static_cast<std::uint8_t>(1 << sprite);
  if (bit(sprite_dma_on_off_, sprite)) {
    data_bus_phi1_ = mem_access(static_cast<std::uint16_t>(sprite_ptr_[s] | mc_[s]), false);
    mc_[s] = static_cast<std::uint8_t>((mc_[s] + 1) & 0x3F);
  } else {
    data_bus_phi1_ = mem_access(0x3FFF, false);  // an idle access
  }
  sprite_sr_[s].chunk2 = data_bus_phi1_;
}

void Vic2::s_access3(int sprite) {
  const auto s = static_cast<std::size_t>(sprite);
  if (bit(sprite_dma_on_off_, sprite)) {
    data_bus_phi2_ = mem_access(static_cast<std::uint16_t>(sprite_ptr_[s] | mc_[s]), true);
    mc_[s] = static_cast<std::uint8_t>((mc_[s] + 1) & 0x3F);
  }
  sprite_sr_[s].chunk3 = data_bus_phi2_;
}

// ---------------------------------------------------------------------------------------------------
// Registers
// ---------------------------------------------------------------------------------------------------

std::uint8_t Vic2::peek(int reg) const {
  reg &= 0x3F;
  if (reg < 0x10) {
    return (reg & 1) != 0 ? reg_.spr_y[static_cast<std::size_t>(reg >> 1)]
                          : static_cast<std::uint8_t>(reg_.spr_x[static_cast<std::size_t>(reg >> 1)]);
  }
  switch (reg) {
    case 0x10: {
      std::uint8_t v = 0;
      for (int i = 0; i < 8; ++i) {
        if ((reg_.spr_x[static_cast<std::size_t>(i)] & 0x100) != 0) {
          v |= static_cast<std::uint8_t>(1 << i);
        }
      }
      return v;
    }
    case 0x11:
      return static_cast<std::uint8_t>((reg_.ctrl1 & 0x7F) | (y_counter_ > 0xFF ? 0x80 : 0));
    case 0x12:
      return static_cast<std::uint8_t>(y_counter_);
    case 0x13:
      return latched_lpx_;
    case 0x14:
      return latched_lpy_;
    case 0x15:
      return reg_.spr_enable;
    case 0x16:
      return static_cast<std::uint8_t>(reg_.ctrl2 | 0xC0);
    case 0x17:
      return reg_.spr_expand_y;
    case 0x18:
      return static_cast<std::uint8_t>(mem_select_ | 0x01);
    case 0x19:
      return static_cast<std::uint8_t>((irr_ & imr_) != 0 ? (irr_ | 0xF0) : (irr_ | 0x70));
    case 0x1A:
      return static_cast<std::uint8_t>(imr_ | 0xF0);
    case 0x1B:
      return reg_.spr_priority;
    case 0x1C:
      return reg_.spr_mc;
    case 0x1D:
      return reg_.spr_expand_x;
    case 0x1E:
      return sprite_sprite_collision_;
    case 0x1F:
      return sprite_background_collision_;
    default:
      if (reg <= 0x2E) {
        return static_cast<std::uint8_t>(reg_.colors[static_cast<std::size_t>(reg - 0x20)] | 0xF0);
      }
      return 0xFF;
  }
}

std::uint8_t Vic2::read(int reg) {
  reg &= 0x3F;
  const std::uint8_t result = peek(reg);
  if (reg == 0x1E) {
    ss_clear_ = 3;
  } else if (reg == 0x1F) {
    delay_ |= kClrSprBgColl;
  }
  data_bus_phi2_ = result;
  return result;
}

void Vic2::write(int reg, std::uint8_t value) {
  reg &= 0x3F;
  data_bus_phi2_ = value;
  if (reg < 0x10) {
    const auto i = static_cast<std::size_t>(reg >> 1);
    if ((reg & 1) != 0) {
      reg_.spr_y[i] = value;
    } else {
      reg_.spr_x[i] = static_cast<std::uint16_t>((reg_.spr_x[i] & 0x100) | value);
    }
    delay_ |= kUpdateRegisters;
    return;
  }
  switch (reg) {
    case 0x10:
      for (int i = 0; i < 8; ++i) {
        auto& x = reg_.spr_x[static_cast<std::size_t>(i)];
        x = static_cast<std::uint16_t>((x & 0xFF) | (bit(value, i) ? 0x100 : 0));
      }
      break;
    case 0x11:
      reg_.ctrl1 = value;
      if (y_counter_ == 0x30 && (value & 0x10) != 0) {
        den_was_set_in_line30_ = true;
      }
      if ((bad_line_ = bad_line_condition())) {
        delay_ |= kSetDisplayState;
      }
      upper_cmp_ = upper_comparison();
      lower_cmp_ = lower_comparison();
      raster_irq_line_ = static_cast<std::uint16_t>((raster_irq_line_ & 0x00FF) | ((value & 0x80) << 1));
      check_raster_irq();
      break;
    case 0x12:
      raster_irq_line_ = static_cast<std::uint16_t>((raster_irq_line_ & 0xFF00) | value);
      check_raster_irq();
      return;
    case 0x13:
    case 0x14:
      return;
    case 0x15:
      reg_.spr_enable = value;
      break;
    case 0x16:
      reg_.ctrl2 = value;
      reg_.xscroll = value & 7;
      left_cmp_ = left_comparison();
      right_cmp_ = right_comparison();
      break;
    case 0x17:
      reg_.spr_expand_y = value;
      cleared_bits_in_d017_ = static_cast<std::uint8_t>(~value & ~expansion_ff_);
      // "The expansion flip flop is set as long as the bit in MxYE in register $d017 corresponding to
      //  the sprite is cleared." [C.B.]
      expansion_ff_ |= static_cast<std::uint8_t>(~value);
      break;
    case 0x18:
      mem_select_ = value;
      return;
    case 0x19:
      irr_ &= static_cast<std::uint8_t>(~value & 0x0F);  // a 1 acknowledges
      delay_ |= kUpdateIrqLine;
      return;
    case 0x1A:
      imr_ = value & 0x0F;
      delay_ |= kUpdateIrqLine;
      return;
    case 0x1B:
      reg_.spr_priority = value;
      break;
    case 0x1C:
      reg_.spr_mc = value;
      break;
    case 0x1D:
      reg_.spr_expand_x = value;
      break;
    case 0x1E:
    case 0x1F:
      return;
    default:
      if (reg <= 0x2E) {
        reg_.colors[static_cast<std::size_t>(reg - 0x20)] = value & 0x0F;
        // the 856x's grey dot: the pixel at the write shows light grey
        if (gray_dot_bug_ && is856x_) {
          delayed_.colors[static_cast<std::size_t>(reg - 0x20)] = 0x0F;
        }
        break;
      }
      return;
  }
  delay_ |= kUpdateRegisters;
}

// ---------------------------------------------------------------------------------------------------
// Sprites
// ---------------------------------------------------------------------------------------------------

std::uint8_t Vic2::compare_sprite_y() const {
  std::uint8_t result = 0;
  for (int i = 0; i < 8; ++i) {
    if (reg_.spr_y[static_cast<std::size_t>(i)] == (y_counter_ & 0xFF)) {
      result |= static_cast<std::uint8_t>(1 << i);
    }
  }
  return result;
}

void Vic2::turn_sprite_dma_off() {
  // "In the first phase of cycle 16, it is checked if the expansion flip flop is set. If so, MCBASE
  //  load from MC (MC->MCBASE), unless the CPU cleared the Y expansion bit in $d017 in the second phase
  //  of cycle 15, in which case MCBASE is set to X = (101010 & (MCBASE & MC)) | (010101 & (MCBASE | MC)).
  //  After the MCBASE update, the VIC checks if MCBASE is equal to 63 and turns off the DMA of the sprite
  //  if it is." [VIC Addendum]
  for (int i = 0; i < 8; ++i) {
    const auto s = static_cast<std::size_t>(i);
    if (bit(expansion_ff_, i)) {
      if (bit(cleared_bits_in_d017_, i)) {
        mcbase_[s] = static_cast<std::uint8_t>((0b101010 & (mcbase_[s] & mc_[s])) | (0b010101 & (mcbase_[s] | mc_[s])));
      } else {
        mcbase_[s] = mc_[s];
      }
      if (mcbase_[s] == 63) {
        sprite_dma_on_off_ &= static_cast<std::uint8_t>(~(1 << i));
      }
    }
  }
}

void Vic2::turn_sprite_dma_on() {
  // "In the first phases of cycle 55 and 56, the VIC checks for every sprite if the corresponding MxE bit
  //  in register $d015 is set and the Y coordinate of the sprite matches the lower 8 bits of RASTER. If
  //  this is the case and the DMA for the sprite is still off, the DMA is switched on, MCBASE is cleared,
  //  and if the MxYE bit is set the expansion flip flop is reset." [C.B.]
  const auto rising = static_cast<std::uint8_t>(~sprite_dma_on_off_ & (reg_.spr_enable & compare_sprite_y()));
  for (int i = 0; i < 8; ++i) {
    if (bit(rising, i)) {
      mcbase_[static_cast<std::size_t>(i)] = 0;
    }
  }
  sprite_dma_on_off_ |= rising;
  expansion_ff_ |= rising;
}

void Vic2::turn_sprites_on_or_off() {
  // "In the first phase of cycle 58, the MC of every sprite is loaded from its belonging MCBASE
  //  (MCBASE->MC) and it is checked if the DMA for the sprite is turned on and the Y coordinate of the
  //  sprite matches the lower 8 bits of RASTER. If this is the case, the display of the sprite is turned
  //  on." [C.B.]
  mc_ = mcbase_;
  sprite_display_ |= static_cast<std::uint8_t>(reg_.spr_enable & compare_sprite_y());
  sprite_display_ &= sprite_dma_on_off_;
}

void Vic2::update_sprite_shift_registers() {
  if (is_second_dma_cycle_ == 0) {
    return;
  }
  for (int i = 0; i < 8; ++i) {
    if (bit(is_second_dma_cycle_, i)) {
      auto& s = sprite_sr_[static_cast<std::size_t>(i)];
      s.data = static_cast<std::uint32_t>(s.chunk3) | static_cast<std::uint32_t>(s.chunk2) << 8 |
               static_cast<std::uint32_t>(s.chunk1) << 16;
    }
  }
}

// ---------------------------------------------------------------------------------------------------
// The light pen
// ---------------------------------------------------------------------------------------------------

void Vic2::set_lp(bool level) {
  if (level == lp_line_) {
    return;
  }
  if (lp_line_ && !level) {
    delay_ |= kLpTransition;
  }
  lp_line_ = level;
}

std::uint16_t Vic2::lightpen_x() const {
  const int c = cycle_;
  switch (revision_) {
    case Vic2Revision::Pal6569R1:
    case Vic2Revision::Pal6569R3:
      return static_cast<std::uint16_t>(4 + (c < 14 ? 392 + 8 * c : (c - 14) * 8));
    case Vic2Revision::Pal8565:
      return static_cast<std::uint16_t>(2 + (c < 14 ? 392 + 8 * c : (c - 14) * 8));
    case Vic2Revision::Ntsc8562:
      return static_cast<std::uint16_t>(2 + (c < 14 ? 400 + 8 * c : (c - 14) * 8));
    default:
      return static_cast<std::uint16_t>(4 + (c < 14 ? 400 + 8 * c : (c - 14) * 8));
  }
}

void Vic2::check_lightpen_irq() {
  // once a frame, and not in the last PAL line after its first cycle
  if (lp_irq_has_occurred_) {
    return;
  }
  if (y_counter_ == 311 && cycle_ != 1) {
    return;
  }
  latched_lpx_ = static_cast<std::uint8_t>(lightpen_x() / 2);
  latched_lpy_ = static_cast<std::uint8_t>(y_counter_);
  // the newer chips interrupt at once
  if (!delayed_lp_irqs_) {
    trigger_irq(8);
  }
  lp_irq_has_occurred_ = true;
}

void Vic2::check_lightpen_irq_at_frame_start() {
  // the coordinates VICE latches
  latched_lpx_ = cycles_ == 63 ? 209 : 213;
  latched_lpy_ = 0;
  trigger_irq(8);
  lp_irq_has_occurred_ = true;
}

// ---------------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------------

void Vic2::set_pixel(int pixel, std::uint8_t color, std::uint8_t depth) {
  const int x = buffer_offset_ + pixel;
  frames_[static_cast<std::size_t>(drawing_)][static_cast<std::size_t>(row_ * kMaxWidth + x)] = color;
  z_buffer_[static_cast<std::size_t>(x)] = depth;
}

void Vic2::set_sprite_pixel(int sprite, int pixel, std::uint8_t color) {
  const int x = buffer_offset_ + pixel;
  auto& z = z_buffer_[static_cast<std::size_t>(x)];
  const auto depth = static_cast<std::uint8_t>(
      (bit(delayed_.spr_priority, sprite) ? kDepthSpriteBg : kDepthSpriteFg) | sprite);
  if (depth <= z) {
    frames_[static_cast<std::size_t>(drawing_)][static_cast<std::size_t>(row_ * kMaxWidth + x)] = color;
    z = static_cast<std::uint8_t>(depth | (z & 0x10));
  }
}

void Vic2::draw_border() {
  if (ff_delayed_.main) {
    set_pixel(0, delayed_.colors[kBorder], kDepthBorder);
    for (int pixel = 1; pixel <= 7; ++pixel) {
      set_pixel(pixel, reg_.colors[kBorder], kDepthBorder);
    }
  }
}

void Vic2::draw_border17() {
  if (ff_delayed_.main && !ff_current_.main) {
    // 38 columns: only pixels 0-6
    set_pixel(0, delayed_.colors[kBorder], kDepthBorder);
    for (int pixel = 1; pixel <= 6; ++pixel) {
      set_pixel(pixel, reg_.colors[kBorder], kDepthBorder);
    }
  } else {
    draw_border();
  }
}

void Vic2::draw_border55() {
  if (!ff_delayed_.main && ff_current_.main) {
    // 38 columns: the border starts at pixel 7
    set_pixel(7, delayed_.colors[kBorder], kDepthBorder);
  } else {
    draw_border();
  }
}

void Vic2::load_shift_register() {
  if (!ff_delayed_.vertical && sr_.can_load) {
    const std::uint32_t g = g_access_result_.delayed(clock_);
    sr_.data = static_cast<std::uint8_t>(g);
    sr_.latched_col = static_cast<std::uint8_t>(g >> 8);
    sr_.latched_chr = static_cast<std::uint8_t>(g >> 16);
    sr_.mc_flop = true;
  }
}

void Vic2::draw_canvas() {
  // "The graphics data sequencer is capable of 8 different graphics modes that are selected by the bits
  //  ECM, BMM and MCM in the registers $d011 and $d016." [C.B.]
  std::uint8_t d011 = delayed_.ctrl1;
  std::uint8_t d016 = delayed_.ctrl2;
  auto mode = static_cast<std::uint8_t>((d011 & 0x60) | (d016 & 0x10));

  if (delayed_.ctrl1 == reg_.ctrl1 && delayed_.ctrl2 == reg_.ctrl2 &&
      std::equal(delayed_.colors.begin() + kBg0, delayed_.colors.begin() + kBg3 + 1, reg_.colors.begin() + kBg0)) {
    draw_canvas_pixels(0, 8, mode, d016); // nothing changes on the way
    return;
  }
  draw_canvas_pixels(0, 1, mode, d016);
  // after the first pixel, the background colours show their changes
  for (int r = kBg0; r <= kBg3; ++r) {
    delayed_.colors[static_cast<std::size_t>(r)] = reg_.colors[static_cast<std::size_t>(r)];
  }
  draw_canvas_pixels(1, 4, mode, d016);

  // after the fourth, a change of $D016 changes the mode; on the 656x, $D011's set bits show too
  const std::uint8_t new_d016 = reg_.ctrl2;
  if (!is856x_) {
    d011 = static_cast<std::uint8_t>(d011 | reg_.ctrl1);
  }
  mode = static_cast<std::uint8_t>((d011 & 0x60) | (new_d016 & 0x10));
  draw_canvas_pixels(4, 6, mode, d016);

  // and on the 656x its cleared bits here
  if (!is856x_) {
    d011 = reg_.ctrl1;
    mode = static_cast<std::uint8_t>((d011 & 0x60) | (new_d016 & 0x10));
  }
  draw_canvas_pixels(6, 7, mode, d016);

  // before the last pixel the $D016 change is complete; MCM rising resets the multicolour flip-flop
  if (d016 != new_d016) {
    if ((d016 & 0x10) == 0 && (new_d016 & 0x10) != 0) {
      sr_.mc_flop = false;
    }
    d016 = new_d016;
  }
  draw_canvas_pixels(7, 8, mode, d016);
}

void Vic2::draw_canvas_pixels(int from, int to, std::uint8_t mode, std::uint8_t d016) {
  // "The heart of the sequencer is a 8 bit shift register that is shifted by 1 bit every pixel and
  //  reloaded with new graphics data after every g-access. With XSCROLL from register $d016 the
  //  reloading can be delayed by 0-7 pixels." [C.B.]
  const int reload = delayed_.xscroll;
  if (reload < from || reload >= to) {
    shift_out(from, to, mode, d016);
    return;
  }
  shift_out(from, reload, mode, d016);
  load_shift_register();
  shift_out(reload, to, mode, d016);
}

void Vic2::shift_out(int from, int to, std::uint8_t mode, std::uint8_t d016) {
  if (from == to) {
    return;
  }
  const std::uint8_t mc_bit = sr_.latched_col & 0x08;
  const bool multicolor_display = (mode & 0x10) != 0 && ((mode & 0x20) != 0 || mc_bit != 0);
  const bool generate_multicolor = (d016 & 0x10) != 0 && ((mode & 0x20) != 0 || mc_bit != 0);
  std::array<std::uint8_t, 4> colors{}, depths{};
  for (std::uint8_t bits = 0; bits < 4; ++bits) {
    colors[bits] = canvas_color(mode | mc_bit, bits);
    depths[bits] = (multicolor_display ? (bits & 0x02) != 0 : bits != 0) ? kDepthFg : kDepthBg;
  }
  std::uint8_t* const out =
      &frames_[static_cast<std::size_t>(drawing_)][static_cast<std::size_t>(row_ * kMaxWidth + buffer_offset_)];
  std::uint8_t* const depth = &z_buffer_[static_cast<std::size_t>(buffer_offset_)];
  std::uint8_t data = sr_.data, bits = sr_.colorbits;
  bool flop = sr_.mc_flop;
  for (int pixel = from; pixel < to; ++pixel) {
    if (!generate_multicolor) {
      bits = static_cast<std::uint8_t>((data >> 7) << (multicolor_display ? 1 : 0));
    } else if (flop) {
      bits = static_cast<std::uint8_t>((data >> 6) >> (multicolor_display ? 0 : 1));
    }
    data = static_cast<std::uint8_t>(data << 1);
    flop = !flop;
    out[pixel] = colors[bits];
    depth[pixel] = depths[bits];
  }
  sr_.data = data;
  sr_.colorbits = bits;
  sr_.mc_flop = flop;
}

// What the shift register's bits mean in a mode (with the colour's own multicolour bit).
std::uint8_t Vic2::canvas_color(int mode, std::uint8_t colorbits) const {
  const auto& c = delayed_.colors;
  const std::uint8_t chr = sr_.latched_chr;
  const std::uint8_t col = sr_.latched_col;
  switch ((mode >> 1) | colorbits) {
    // standard text
    case 0x00: case 0x04: return c[kBg0];
    case 0x01: case 0x05: return col;
    case 0x02: case 0x06: return c[kBg0];
    case 0x03: case 0x07: return col;
    // multicolour text, MC = 0
    case 0x08: return c[kBg0];
    case 0x09: return col;
    case 0x0A: return c[kBg0];
    case 0x0B: return col;
    // multicolour text, MC = 1
    case 0x0C: return c[kBg0];
    case 0x0D: return c[kBg1];
    case 0x0E: return c[kBg2];
    case 0x0F: return col & 0x07;
    // standard bitmap
    case 0x10: case 0x14: return chr & 0x0F;
    case 0x11: case 0x15: return chr >> 4;
    case 0x12: case 0x16: return chr & 0x0F;
    case 0x13: case 0x17: return chr >> 4;
    // multicolour bitmap
    case 0x18: case 0x1C: return c[kBg0];
    case 0x19: case 0x1D: return chr >> 4;
    case 0x1A: case 0x1E: return chr & 0x0F;
    case 0x1B: case 0x1F: return col;
    // extended background colour
    case 0x20: case 0x24: return c[static_cast<std::size_t>(kBg0 + (chr >> 6))];
    case 0x21: case 0x25: return col;
    case 0x22: case 0x26: return c[static_cast<std::size_t>(kBg0 + (chr >> 6))];
    case 0x23: case 0x27: return col;
    // the invalid modes: black
    default: return 0;
  }
}

void Vic2::draw_sprites() {
  collision_.fill(0);
  const std::uint8_t first_dma = is_first_dma_cycle_;
  const std::uint8_t second_dma = is_second_dma_cycle_;

  draw_sprite_pixel(0, sprite_display_delayed_, second_dma);
  // after the first pixel, the sprite colours show their changes
  for (int r = kSprEx1; r < kSpr0 + 8; ++r) {
    delayed_.colors[static_cast<std::size_t>(r)] = reg_.colors[static_cast<std::size_t>(r)];
  }
  draw_sprite_pixel(1, sprite_display_delayed_, second_dma);
  // a shift register stops in its second DMA cycle
  sprite_sr_active_ &= static_cast<std::uint8_t>(~second_dma);
  draw_sprite_pixel(2, sprite_display_delayed_, second_dma);
  draw_sprite_pixel(3, sprite_display_delayed_, first_dma | second_dma);
  // a loaded shift register's new data appears here
  update_sprite_shift_registers();
  draw_sprite_pixel(4, sprite_display_, first_dma | second_dma);
  draw_sprite_pixel(5, sprite_display_, first_dma | second_dma);
  // X expansion and priority changes show here
  delayed_.spr_expand_x = reg_.spr_expand_x;
  delayed_.spr_priority = reg_.spr_priority;
  const auto toggle = static_cast<std::uint8_t>(delayed_.spr_mc ^ reg_.spr_mc);
  if (toggle != 0 && is856x_) {
    // the 856x (VICE's model): toggled multicolour bits flip the MC flip-flop unless X-expanded
    delayed_.spr_mc = reg_.spr_mc;
    for (int i = 0; i < 8; ++i) {
      if (bit(toggle, i)) {
        auto& s = sprite_sr_[static_cast<std::size_t>(i)];
        s.mc_flop = s.mc_flop != !s.exp_flop;
      }
    }
  }
  draw_sprite_pixel(6, sprite_display_, first_dma | second_dma);
  if (toggle != 0 && !is856x_) {
    delayed_.spr_mc = reg_.spr_mc;
    for (int i = 0; i < 8; ++i) {
      if (bit(toggle, i)) {
        sprite_sr_[static_cast<std::size_t>(i)].mc_flop = false;
      }
    }
  }
  draw_sprite_pixel(7, sprite_display_, first_dma);
  check_collisions();
}

void Vic2::draw_sprite_pixel(int pixel, std::uint8_t enable_bits, std::uint8_t freeze_bits) {
  if (enable_bits == 0 && sprite_sr_active_ == 0) {
    return;
  }
  for (int sprite = 0; sprite < 8; ++sprite) {
    const bool enable = bit(enable_bits, sprite);
    bool active = bit(sprite_sr_active_, sprite);
    if (!enable && !active) {
      continue;
    }
    auto& s = sprite_sr_[static_cast<std::size_t>(sprite)];
    const bool freeze = bit(freeze_bits, sprite);
    const bool mcol = bit(delayed_.spr_mc, sprite);
    const bool xexp = bit(delayed_.spr_expand_x, sprite);
    // an enabled sprite's shift register starts when X matches
    if (enable && !active && x_counter_ + pixel == delayed_.spr_x[static_cast<std::size_t>(sprite)] && !freeze) {
      sprite_sr_active_ |= static_cast<std::uint8_t>(1 << sprite);
      active = true;
      s.exp_flop = true;
      s.mc_flop = true;
    }
    if (!active) {
      continue;
    }
    if (!freeze) {
      if (s.exp_flop) {
        if (mcol) {
          // multicolour: 2 bits every second pixel
          if (s.mc_flop) {
            s.col_bits = static_cast<std::uint8_t>((s.data >> 22) & 0x03);
          }
          s.mc_flop = !s.mc_flop;
        } else {
          s.col_bits = static_cast<std::uint8_t>((s.data >> 22) & 0x02);
        }
        s.data <<= 1;
        if (s.data == 0 && s.col_bits == 0) {
          active = false;
          sprite_sr_active_ &= static_cast<std::uint8_t>(~(1 << sprite));
        }
      }
      // X-expanded sprites shift every second pixel
      s.exp_flop = !s.exp_flop || !xexp;
    }
    if (s.col_bits != 0) {
      // only the first sprite pixel at a position is drawn
      if (collision_[static_cast<std::size_t>(pixel)] == 0) {
        const auto& c = delayed_.colors;
        const std::uint8_t color = s.col_bits == 1   ? c[kSprEx1]
                                   : s.col_bits == 2 ? c[static_cast<std::size_t>(kSpr0 + sprite)]
                                                     : c[kSprEx2];
        set_sprite_pixel(sprite, pixel, color);
      }
      collision_[static_cast<std::size_t>(pixel)] |= static_cast<std::uint8_t>(1 << sprite);
    }
  }
}

void Vic2::check_collisions() {
  if (std::bit_cast<std::uint64_t>(collision_) == 0 && ss_clear_ != 1) {
    return;
  }
  for (int i = 0; i < 8; ++i) {
    if (i == 4 && ss_clear_ == 1) {
      sprite_sprite_collision_ = 0;  // a read's clear, half-way through the cycle after next
      ss_clear_ = 0;
    }
    const std::uint8_t c = collision_[static_cast<std::size_t>(i)];
    if (c == 0) {
      continue;
    }
    // two or more sprites
    if ((c & (c - 1)) != 0) {
      if (sprite_sprite_collision_ == 0) {
        trigger_irq(4);
      }
      sprite_sprite_collision_ |= c;
    }
    // a sprite on foreground graphics
    if ((z_buffer_[static_cast<std::size_t>(buffer_offset_ + i)] & 0x10) != 0) {
      if (sprite_background_collision_ == 0) {
        trigger_irq(2);
      }
      sprite_background_collision_ |= c;
    }
  }
}

// ---------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------

void Vic2::Registers::sync(emu::StateArchive& ar, const char* name) {
  ar.section(name, 1, [&] {
    ar.sync_array("SprX", std::span(spr_x));
    ar.sync_array("SprY", std::span(spr_y));
    ar.sync("Ctrl1", ctrl1);
    ar.sync("SprEnable", spr_enable);
    ar.sync("Ctrl2", ctrl2);
    ar.sync("SprExpandY", spr_expand_y);
    ar.sync("SprPriority", spr_priority);
    ar.sync("SprMC", spr_mc);
    ar.sync("SprExpandX", spr_expand_x);
    ar.sync_array("Colors", std::span(colors));
    ar.sync("XScroll", xscroll);
  });
}

void Vic2::sync_state(emu::StateArchive& ar) {
  ar.section("Vic2", 2, [&] {
    ar.sync("Clock", clock_);
    ar.sync("Line", line_);
    ar.sync("Cycle", cycle_);
    reg_.sync(ar, "Current");
    delayed_.sync(ar, "Delayed");
    ar.sync("RasterIrqLine", raster_irq_line_);
    ar.sync("LPX", latched_lpx_);
    ar.sync("LPY", latched_lpy_);
    ar.sync("MemSelect", mem_select_);
    ar.sync("IRR", irr_);
    ar.sync("IMR", imr_);
    ar.sync("IrqLine", irq_line_);
    ar.sync("Refresh", refresh_counter_);
    ar.sync("XCounter", x_counter_);
    ar.sync("YCounter", y_counter_);
    ar.sync("VC", vc_);
    ar.sync("VCBase", vc_base_);
    ar.sync("RC", rc_);
    ar.sync_array("VideoMatrix", std::span(video_matrix_));
    ar.sync_array("ColorLine", std::span(color_line_));
    ar.sync("VMLI", vmli_);
    ar.sync("SrData", sr_.data);
    ar.sync("SrCanLoad", sr_.can_load);
    ar.sync("SrMcFlop", sr_.mc_flop);
    ar.sync("SrChr", sr_.latched_chr);
    ar.sync("SrCol", sr_.latched_col);
    ar.sync("SrColorBits", sr_.colorbits);
    for (std::size_t i = 0; i < 8; ++i) {
      auto& s = sprite_sr_[i];
      const std::string n = "Sprite" + std::to_string(i);
      ar.section(n.c_str(), 1, [&] {
        ar.sync("Data", s.data);
        ar.sync("Chunk1", s.chunk1);
        ar.sync("Chunk2", s.chunk2);
        ar.sync("Chunk3", s.chunk3);
        ar.sync("McFlop", s.mc_flop);
        ar.sync("ExpFlop", s.exp_flop);
        ar.sync("ColBits", s.col_bits);
      });
    }
    ar.sync("SpriteSrActive", sprite_sr_active_);
    ar.sync("SSColl", sprite_sprite_collision_);
    ar.sync("SBColl", sprite_background_collision_);
    ar.sync("FFVertical", ff_current_.vertical);
    ar.sync("FFMain", ff_current_.main);
    ar.sync("FFVerticalDelayed", ff_delayed_.vertical);
    ar.sync("FFMainDelayed", ff_delayed_.main);
    ar.sync("VerticalSetCond", vertical_ff_set_cond_);
    ar.sync("LeftCmp", left_cmp_);
    ar.sync("RightCmp", right_cmp_);
    ar.sync("UpperCmp", upper_cmp_);
    ar.sync("LowerCmp", lower_cmp_);
    ar.sync("LineMatchesIrq", line_matches_irq_line_);
    ar.sync("BadLine", bad_line_);
    ar.sync("DEN30", den_was_set_in_line30_);
    ar.sync("DisplayState", display_state_);
    ar.sync_array("MC", std::span(mc_));
    ar.sync_array("MCBase", std::span(mcbase_));
    ar.sync_array("SpritePtr", std::span(sprite_ptr_));
    ar.sync("FirstDMA", is_first_dma_cycle_);
    ar.sync("SecondDMA", is_second_dma_cycle_);
    ar.sync("SpriteDisplay", sprite_display_);
    ar.sync("SpriteDisplayDelayed", sprite_display_delayed_);
    ar.sync("SpriteDma", sprite_dma_on_off_);
    ar.sync("ExpansionFF", expansion_ff_);
    ar.sync("ClearedD017", cleared_bits_in_d017_);
    ar.sync("LP", lp_line_);
    ar.sync("LPIrqDone", lp_irq_has_occurred_);
    ar.sync("Ultimax", ultimax_);
    ar.sync("BusPhi1", data_bus_phi1_);
    ar.sync("BusPhi2", data_bus_phi2_);
    ar.sync("BankAddr", bank_addr_);
    ar.sync("BankTarget", bank_target_);
    ba_.sync(ar, "BA");
    g_access_result_.sync(ar, "GAccess");
    ar.sync("Delay", delay_);
    ar.sync("FrameDone", frame_done_);
    ar.sync("BufferOffset", buffer_offset_);
    ar.sync("Row", row_);
    ar.sync("Drawing", drawing_);
    if (ar.section_version() >= 2) {
      ar.sync("SSClear", ss_clear_);
    } else if (ar.is_reading()) {
      ss_clear_ = (delay_ & kClrSprSprColl) != 0 ? 2 : 0;  // (a clear pending from the old timing)
    }
  });
}

} // namespace vitrine::devices
