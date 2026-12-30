// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64) @ 27231db3ee,
//   VCCore/Components/VICII/VICII.h, VICII.cpp, VICIICycles.cpp, VICIIDraw.cpp, VICIIMemory.cpp,
//   VICIISprites.cpp, VICIITable.cpp, VCCore/Infrastructure/TimeDelayed.h, GPL-3.0-or-later
//   (dual-licensed with MPL-2.0; taken under the GPL)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The VIC-II revisions. They differ in timing (cycles a line, lines a frame, the 856x's register
// latencies), in their colours (luma levels: see vic2_palette.h) and in small bugs.
enum class Vic2Revision : std::uint8_t {
  Pal6569R1,     // the first PAL C64s: 5 luma levels; delayed light pen interrupts
  Pal6569R3,     // the later PAL breadbins
  Pal8565,       // the PAL C64C: grey dots
  Ntsc6567R56A,  // the first NTSC C64s: 64 cycles a line, 262 lines
  Ntsc6567R8,    // the NTSC breadbins from 1984: 65 cycles, 263 lines
  Ntsc8562,      // the NTSC C64C: grey dots
  PalN6572,      // the Drean's (Argentina, PAL-N): the 6567R8's 65-cycle line, 312 lines of PAL video
};

// What the VIC-II reads: the 64K RAM, the character ROM (seen at $1000 and $9000 of banks 0 and 2),
// the colour RAM (1K nibbles, on its own 4 data lines), the cartridge's ROMH (8K; in Ultimax mode the
// VIC sees its top 4K at $x000 of every bank's $3000 slot), and the CPU's data bus (whose low nibble the
// VIC takes as colour in the 3 cycles a badline's c-accesses start before AEC is its).
struct Vic2Bus {
  const std::uint8_t* ram = nullptr;
  const std::uint8_t* char_rom = nullptr;
  const std::uint8_t* color_ram = nullptr;
  const std::uint8_t* romh = nullptr;
  const std::uint8_t* cpu_data = nullptr;
  // A machine with its own VIC memory map (the CBM-II P500: video RAM, the 4K character ROM, the RAM
  // bank chosen by TPI2) replaces the C64's bank/character-ROM rule. `phi2` is true in the second half
  // of the cycle (the c-accesses and the previous cycle's sprite reads), false in Phi1.
  using VideoRead = std::uint8_t (*)(void* context, std::uint16_t address, bool phi2);
  VideoRead video_read = nullptr;
  void* video_read_context = nullptr;
};

// The MOS 6567/6569/8562/8565 VIC-II, cycle-exact: each tick() is one Phi2 cycle. In its first half
// (Phi1) the VIC fetches (refresh, character and bitmap data, sprite pointers, idle reads) and draws 8
// pixels; at the end of the second (Phi2) it decides BA. On a badline, and for each sprite's data, it
// takes Phi2 too: BA goes low 3 cycles before (the CPU stops at its next read: RDY) and the VIC uses
// the bus from then on (AEC). The machine runs it before the CPU in each cycle.
//
// The model is VirtualC64's: registers written by the CPU show in the next cycle's drawing through a
// "current"/"delayed" pair, pixel by pixel as the chip shows them (colours after the first pixel,
// $D016 after the fourth, and the 656x's $D011 in two steps); border flip-flops, badlines and the
// display/idle state, sprite DMA and display (with MC/MCBASE and the $D017 crunch), the sprite shift
// registers' freeze in DMA cycles, collisions through a depth buffer, the raster and light pen
// interrupts, and the VIC's bank switching through the C64C's integrated glue logic.
//
// The picture comes out as colour indices (0-15), one byte a pixel, 8 pixels a cycle, the whole line
// (blanking included): the monitor model turns them into the chip's luma and chroma for its revision.
class Vic2 {
public:
  static constexpr int kMaxCycles = 65;
  static constexpr int kMaxWidth = kMaxCycles * 8;
  static constexpr int kMaxLines = 312;

  explicit Vic2(Vic2Revision revision = Vic2Revision::Ntsc6567R8);

  // The revision is fixed per machine; set it before power_on().
  void set_revision(Vic2Revision revision);
  [[nodiscard]] Vic2Revision revision() const { return revision_; }
  [[nodiscard]] bool pal() const { return pal_; }
  [[nodiscard]] int cycles_per_line() const { return cycles_; }
  [[nodiscard]] int lines_per_frame() const { return lines_; }
  // The 856x's grey dots: a pixel of light grey where a colour register is written (on by default
  // for those revisions; the others never show it).
  void set_gray_dot_bug(bool on) { gray_dot_bug_ = on; }
  // The C64C's glue logic (in the PLA's IC rather than discrete TTL): switching the VIC's bank passes
  // through an intermediate bank for a cycle.
  void set_ic_glue_logic(bool on) { ic_glue_ = on; }

  void set_bus(const Vic2Bus& bus) { bus_ = bus; }

  void power_on();
  void tick();

  // The registers, $D000-$D03F (mirrored every 64 bytes up to $D3FF).
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // ---- the pins ----
  // BA low: the CPU must stop at its next read (RDY).
  [[nodiscard]] bool ba_low() const { return ba_.current() != 0; }
  // BA fell in this cycle's second half, for a sprite whose DMA the Y compare turned on in it (cycles 55/56): a
  // device that samples BA as the cycle starts (the REU's 8726) still sees it high.
  [[nodiscard]] bool ba_fell_late() const { return ba_late_; }
  // BA falls in the next cycle: for a sprite whose DMA is already on (not on its first line, where the Y compare
  // turns the DMA on in that cycle itself), or for a badline (in cycle 12).
  [[nodiscard]] bool sprite_ba_next() const {
    const int next = cycle_ >= cycles_ ? 1 : cycle_ + 1;
    return !ba_low() && ((sprite_dma_on_off_ & cycle_info_[static_cast<std::size_t>(next)].ba_sprites) != 0 ||
                         (bad_line_ && next == 12));
  }
  // AEC: BA has been low for 3 cycles, so the VIC has the bus in Phi2 too. The CPU does no access.
  [[nodiscard]] bool owns_phi2() const { return ba_.delayed(clock_) != 0; }
  // The IRQ output (active: true).
  [[nodiscard]] bool irq() const { return irq_line_; }
  // VA14/VA15 from CIA2's port A, as the bank (0-3: $0000, $4000, $8000, $C000). `ddr` true when the
  // change came from a write to the data direction register (the IC glue logic switches differently).
  void set_bank(int bank, bool ddr);
  // Ultimax mode (a cartridge's GAME low and EXROM high): the VIC sees ROMH in place of the character ROM.
  void set_ultimax(bool on);
  // The LP pin (CIA1 PB4 and the joystick port's fire button): a falling edge latches the light pen.
  void set_lp(bool level);
  // The data the VIC last fetched in Phi1: what the CPU reads from an address nothing drives.
  [[nodiscard]] std::uint8_t phi1_data() const { return data_bus_phi1_; }

  // ---- the raster ----
  [[nodiscard]] int line() const { return line_; }      // 0 .. lines-1
  [[nodiscard]] int cycle() const { return cycle_; }    // 1 .. cycles, the one last run
  [[nodiscard]] int raster() const { return static_cast<int>(y_counter_); }
  // The first and last lines of vertical blanking (the frame, as presented, starts after the last).
  [[nodiscard]] int vblank_first() const { return pal_ ? 300 : 13; }
  [[nodiscard]] int vblank_last() const { return pal_ ? 15 : 40; }
  // True once when the frame is complete (on entering vertical blanking).
  [[nodiscard]] bool take_frame_done() {
    const bool done = frame_done_;
    frame_done_ = false;
    return done;
  }

  // ---- the picture: the last complete frame ----
  // Rows start at the first line of vertical blanking (so the visible picture is the rows from
  // `vblank_last() - vblank_first() + 1`, mod the frame). Each row is cycles x 8 pixels, cycle 1 first.
  [[nodiscard]] const std::uint8_t* frame() const { return frames_[1 - drawing_].data(); }
  [[nodiscard]] int frame_width() const { return cycles_ * 8; }
  [[nodiscard]] int frame_height() const { return lines_; }
  [[nodiscard]] int frame_stride() const { return kMaxWidth; }

  void sync_state(emu::StateArchive& ar);

private:
  // A value with its history, read a fixed number of cycles late (VirtualC64's TimeDelayed).
  template <class T, int Delay>
  class Delayed {
  public:
    void clear() {
      pipe_.fill(T{});
      stamp_ = 0;
    }
    void write(T value, std::uint64_t now) {
      const auto diff = static_cast<std::int64_t>(now - stamp_);
      for (int i = Delay; i >= 0; --i) {
        pipe_[i] = (i - diff > 0) ? pipe_[static_cast<std::size_t>(i - diff)] : pipe_[0];
      }
      stamp_ = now;
      pipe_[0] = value;
    }
    [[nodiscard]] T current() const { return pipe_[0]; }
    [[nodiscard]] T delayed(std::uint64_t now) const {
      const std::int64_t offset = static_cast<std::int64_t>(stamp_) - static_cast<std::int64_t>(now) + Delay;
      return offset <= 0 ? pipe_[0] : pipe_[static_cast<std::size_t>(offset)];
    }
    void sync(emu::StateArchive& ar, const char* name) {
      ar.section(name, 1, [&] {
        ar.sync_array("Pipe", std::span(pipe_));
        ar.sync("Stamp", stamp_);
      });
    }

  private:
    std::array<T, Delay + 1> pipe_{};
    std::uint64_t stamp_ = 0;
  };

  struct Registers {
    std::array<std::uint16_t, 8> spr_x{};  // $D000.. with the 9th bits of $D010
    std::array<std::uint8_t, 8> spr_y{};
    std::uint8_t ctrl1 = 0;        // $D011
    std::uint8_t spr_enable = 0;   // $D015
    std::uint8_t ctrl2 = 0;        // $D016
    std::uint8_t spr_expand_y = 0; // $D017
    std::uint8_t spr_priority = 0; // $D01B
    std::uint8_t spr_mc = 0;       // $D01C
    std::uint8_t spr_expand_x = 0; // $D01D
    std::array<std::uint8_t, 15> colors{};  // $D020-$D02E
    std::uint8_t xscroll = 0;
    void sync(emu::StateArchive& ar, const char* name);
  };

  struct SpriteShifter {
    std::uint32_t data = 0;
    std::uint8_t chunk1 = 0, chunk2 = 0, chunk3 = 0;
    bool mc_flop = false;
    bool exp_flop = false;
    std::uint8_t col_bits = 0;
  };

  // What each cycle of a line does with sprites (built per revision from where sprite 0's pointer is
  // fetched: cycle 58 on PAL, 59 on NTSC, then every second cycle).
  struct CycleInfo {
    std::int8_t s1_prev = -1;   // sprite whose first data byte was fetched in the last cycle's Phi2
    std::int8_t s3_prev = -1;   // sprite whose third byte was
    std::int8_t pointer = -1;   // sprite whose pointer is fetched in this cycle's Phi1
    std::int8_t second = -1;    // sprite whose second byte is fetched in this cycle's Phi1
    std::int8_t finalize = -1;  // sprite whose DMA ends in this cycle
    std::uint8_t ba_sprites = 0;  // sprites whose DMA pulls BA low in this cycle
  };

  // ---- the cycle ----
  void begin_line();
  void end_line();
  void process_delayed();
  void update_ba(std::uint8_t value);
  void trigger_irq(std::uint8_t source) {
    irr_ |= source;
    delay_ |= kUpdateIrqLine;
  }
  [[nodiscard]] bool bad_line_condition() const;
  void check_raster_irq();
  void check_vertical_frame_ff();
  void set_vertical_frame_ff(bool value);
  void set_main_frame_ff(bool value);
  [[nodiscard]] std::uint16_t left_comparison() const { return (reg_.ctrl2 & 0x08) != 0 ? 24 : 31; }
  [[nodiscard]] std::uint16_t right_comparison() const { return (reg_.ctrl2 & 0x08) != 0 ? 344 : 335; }
  [[nodiscard]] std::uint16_t upper_comparison() const { return (reg_.ctrl1 & 0x08) != 0 ? 51 : 55; }
  [[nodiscard]] std::uint16_t lower_comparison() const { return (reg_.ctrl1 & 0x08) != 0 ? 251 : 247; }
  [[nodiscard]] bool is_last_cycle() const { return cycle_ >= cycles_; }

  // ---- the memory accesses ----
  [[nodiscard]] std::uint8_t mem_access(std::uint16_t addr, bool phi2);
  [[nodiscard]] bool is_char_rom_addr(std::uint16_t addr) const;
  void r_access();
  void i_access();
  void c_access();
  void g_access();
  [[nodiscard]] std::uint16_t g_access_addr(bool bmm, bool ecm) const;
  void p_access(int sprite);
  void s_access1(int sprite);
  void s_access2(int sprite);
  void s_access3(int sprite);

  // ---- sprites ----
  [[nodiscard]] std::uint8_t compare_sprite_y() const;
  void turn_sprite_dma_off();
  void turn_sprite_dma_on();
  void turn_sprites_on_or_off();
  void update_sprite_shift_registers();

  // ---- the light pen ----
  [[nodiscard]] std::uint16_t lightpen_x() const;
  void check_lightpen_irq();
  void check_lightpen_irq_at_frame_start();

  // ---- drawing ----
  void draw_border();
  void draw_border17();
  void draw_border55();
  void draw_canvas();
  void draw_canvas_pixels(int from, int to, std::uint8_t mode, std::uint8_t d016);
  void shift_out(int from, int to, std::uint8_t mode, std::uint8_t d016);
  [[nodiscard]] std::uint8_t canvas_color(int mode, std::uint8_t colorbits) const;
  void load_shift_register();
  void draw_sprites();
  void draw_sprite_pixel(int pixel, std::uint8_t enable_bits, std::uint8_t freeze_bits);
  void check_collisions();
  void set_pixel(int pixel, std::uint8_t color, std::uint8_t depth);
  void set_sprite_pixel(int sprite, int pixel, std::uint8_t color);

  // ---- constants ----
  static constexpr std::uint16_t kUpdateIrqLine = 1 << 0;
  static constexpr std::uint16_t kLpTransition = 1 << 1;
  static constexpr std::uint16_t kUpdateFlipflops = 1 << 2;
  static constexpr std::uint16_t kUpdateRegisters = 1 << 3;
  static constexpr std::uint16_t kUpdateBankAddr = 1 << 4;
  static constexpr std::uint16_t kSetDisplayState = 1 << 5;
  static constexpr std::uint16_t kClrSprSprColl = 1 << 6;
  static constexpr std::uint16_t kClrSprBgColl = 1 << 7;

  // depths: <source:3><collision:1><sprite:4>, nearer is lower
  static constexpr std::uint8_t kDepthBorder = 0b00100000;
  static constexpr std::uint8_t kDepthSpriteFg = 0b01000000;
  static constexpr std::uint8_t kDepthFg = 0b01110000;
  static constexpr std::uint8_t kDepthSpriteBg = 0b10000000;
  static constexpr std::uint8_t kDepthBg = 0b10100000;

  enum ColorReg : int {
    kBorder = 0, kBg0, kBg1, kBg2, kBg3, kSprEx1, kSprEx2, kSpr0,
  };

  // ---- configuration ----
  Vic2Revision revision_;
  bool pal_ = false;
  bool is856x_ = false;
  bool gray_dot_bug_ = false;
  bool ic_glue_ = false;
  bool delayed_lp_irqs_ = false;
  int cycles_ = 65;
  int lines_ = 263;
  std::array<CycleInfo, kMaxCycles + 1> cycle_info_{};
  Vic2Bus bus_;

  // ---- state ----
  std::uint64_t clock_ = 0;
  int line_ = 0;
  int cycle_ = 1;
  Registers reg_;      // as written (VirtualC64's reg.current)
  Registers delayed_;  // as the pixels see them (reg.delayed)
  std::uint16_t raster_irq_line_ = 0;
  std::uint8_t latched_lpx_ = 0, latched_lpy_ = 0;
  std::uint8_t mem_select_ = 0;
  std::uint8_t irr_ = 0, imr_ = 0;
  bool irq_line_ = false;
  std::uint8_t refresh_counter_ = 0;
  std::uint16_t x_counter_ = 0;
  std::uint32_t y_counter_ = 0;
  std::uint16_t vc_ = 0, vc_base_ = 0;
  std::uint8_t rc_ = 0;
  std::array<std::uint8_t, 40> video_matrix_{};
  std::array<std::uint8_t, 40> color_line_{};
  std::uint8_t vmli_ = 0;
  struct {
    std::uint8_t data = 0;
    bool can_load = false;
    bool mc_flop = false;
    std::uint8_t latched_chr = 0;
    std::uint8_t latched_col = 0;
    std::uint8_t colorbits = 0;
  } sr_;
  std::array<SpriteShifter, 8> sprite_sr_{};
  std::uint8_t sprite_sr_active_ = 0;
  std::uint8_t sprite_sprite_collision_ = 0;
  // A read of $D01E clears it half-way through the cycle after next: counts 3 from the read, down at each cycle's
  // start; at 1 the collisions of that cycle's first four pixels go with it (VICE's spritevssprite).
  int ss_clear_ = 0;
  std::uint8_t sprite_background_collision_ = 0;
  struct FrameFlipflops {
    bool vertical = false;
    bool main = false;
  };
  FrameFlipflops ff_current_, ff_delayed_;
  bool vertical_ff_set_cond_ = false;
  std::uint16_t left_cmp_ = 31, right_cmp_ = 335, upper_cmp_ = 55, lower_cmp_ = 247;
  bool line_matches_irq_line_ = false;
  bool bad_line_ = false;
  bool den_was_set_in_line30_ = false;
  bool display_state_ = false;
  std::array<std::uint8_t, 8> mc_{};
  std::array<std::uint8_t, 8> mcbase_{};
  std::array<std::uint16_t, 8> sprite_ptr_{};
  std::uint8_t is_first_dma_cycle_ = 0;
  std::uint8_t is_second_dma_cycle_ = 0;
  std::uint8_t sprite_display_ = 0;
  std::uint8_t sprite_display_delayed_ = 0;
  std::uint8_t sprite_dma_on_off_ = 0;
  std::uint8_t expansion_ff_ = 0xFF;
  std::uint8_t cleared_bits_in_d017_ = 0;
  std::array<std::uint8_t, 8> collision_{};
  bool lp_line_ = true;
  bool lp_irq_has_occurred_ = false;
  bool ultimax_ = false;
  std::uint8_t data_bus_phi1_ = 0;
  std::uint8_t data_bus_phi2_ = 0;
  std::uint16_t bank_addr_ = 0;
  int bank_target_ = 0;  // where an IC glue logic switch ends, a cycle on
  Delayed<std::uint16_t, 3> ba_;
  bool ba_late_ = false;
  Delayed<std::uint32_t, 2> g_access_result_;
  std::uint16_t delay_ = 0;
  bool frame_done_ = false;

  // ---- the picture ----
  int buffer_offset_ = 0;  // the line's pixel position: (cycle - 1) x 8
  int row_ = 0;            // the frame's row being drawn
  int drawing_ = 0;        // which of the two frames is being drawn
  std::array<std::array<std::uint8_t, kMaxWidth * kMaxLines>, 2> frames_{};
  std::array<std::uint8_t, kMaxWidth + 8> z_buffer_{};
};

} // namespace vitrine::devices
