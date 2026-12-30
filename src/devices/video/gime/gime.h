// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/mame/trs/gime.cpp and gime.h (the GIME's registers, its memory mapping, its interrupt
// and timer behaviour, its palettes and its video modes; Nathan Woods, from Tepolt's GIME notes, Gault's FAQ and
// John Kowalski's mid-frame research; thanks to Sean Riddle)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors. A class, not
// a device with delegates: the owner runs the chip's events from its own clock and reads the results.

#pragma once

#include "devices/logic/mc6883/mc6883.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace vitrine::devices {

// The Tandy TCC1014 GIME (Graphics Interrupt Memory Enhancement), the Tandy Color Computer 3's SAM, VDG and more
// in one chip (README.md has the sources and what is not done). It replaces the MC6883 and the MC6847 of the CoCo
// 1 and 2 and keeps their modes for their software:
//
// - **The MMU**, &FFA0-&FFAF: eight 8K task registers, in two sets (TR, &FF91 bit 0, picks one), mapping the
//   machine's eight 8K windows (&FF90 bit 6 MMUEN) onto 128K or 512K of RAM or the 32K of ROM (blocks 56-63, and
//   &FF90 bits 0-1 pick the ROM mapping; a cartridge's ROM takes their place for the vector area).
// - **The mode registers**, &FF90-&FF9F: the initialization registers, the timer's reload and its two rates, the
//   IRQ and FIRQ enable registers and their pending flags, the video mode, resolution, border colour, vertical
//   scroll and offset, and the screen's start address.
// - **The palette**, &FFB0-&FFBF: sixteen 6-bit entries, four levels a channel on RGB (the CM-8 monitor) and a
//   composite value on a TV; the ROM loads the MC6847's colours into the first twelve at boot.
// - **The SAM's registers**, &FFC0-&FFDF (the same bit layout as the MC6883's, so that chip's model does the
//   work) and the VDG-compatible video the CoCo 1 and 2's software uses.
// - **Native video**: graphics at 640x200 (or 640x225, 320x200, 320x225...) in 2, 4 or 16 colours, and text of 32,
//   40, 64 or 80 columns with or without the per-character attributes (blink, underline, two colours from eight).
// - **The constant RAM vectors** at &FE00-&FEFF (&FF90 bit 3 MC3: RAM there rather than the last page of ROM).
// - **Interrupts** to the 6809's IRQ and FIRQ: the timer, the vertical border, the horizontal border and the three
//   external lines (&FF92/&FF93).
//
// Time is the machine's clock in ticks of the 14.31818 MHz (NTSC) or 14.2375 MHz (PAL) dot clock: 912 a line and
// 263 or 312 lines a frame. The owner calls mem_cycle() for every CPU cycle (the chip grants the cycle and times
// it), then read_pointer()/write_pointer() for the memory it reaches; run_event() runs the chip's own events.
class Gime final {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  // The line and the frame, in dot-clock ticks (912 = the VDG's 912 half-pixels, the same line everywhere).
  static constexpr int kLineTicks = 912;
  static constexpr int kNtscLines = 263;
  static constexpr int kPalLines = 312;
  // The picture the machine shows: 720 pixels a line (the active 512 or 640 and the border either side), 240
  // lines from the frame's second line (the top border's 24, the body's 192, the bottom border's 24).
  static constexpr int kPictureWidth = 720;
  static constexpr int kPictureHeight = 240;
  static constexpr int kFirstVisibleLine = 1;
  // HS falls at the line's start and rises 64 ticks in (the VDG's timing); the active area starts at tick 184.
  static constexpr int kHsRiseOffset = 64;
  // The frame's regions: 25 lines of top border, 192 of body, 27 of bottom border, then 6 of retrace and 13 of
  // blanking (263); the PAL GIME has 312 lines with the same body and more blanking.
  static constexpr int kTopBorder = 25;
  static constexpr int kBodyLines = 192;
  static constexpr int kFieldSyncLine = 244;
  // Where the active area sits in the 720: 512 pixels in a narrow mode, 640 in a wide one.
  static constexpr int kNarrowBorder = (kPictureWidth - 512) / 2;
  static constexpr int kWideBorder = (kPictureWidth - 640) / 2;

  // The interrupt sources: the bits of &FF92 (IRQ) and &FF93 (FIRQ).
  enum Interrupt : std::uint8_t {
    kInterruptEi0 = 0x01,    // the cartridge's line
    kInterruptEi1 = 0x02,    // the keyboard (unused: the CoCo 3 wires the keyboard to PIA0)
    kInterruptEi2 = 0x04,    // serial data
    kInterruptVbord = 0x08,  // the vertical border
    kInterruptHbord = 0x10,  // the horizontal border
    kInterruptTimer = 0x20,  // the timer
  };

  // What run_event() did, for the owner's own once-a-line chores.
  enum class Event : std::uint8_t { None, HsRise, LineStart, Timer, FieldSync };

  explicit Gime(bool pal);

  // The memory the MMU maps (the machine's own vectors; they must outlive the GIME). `ram_size` is 128K or 512K.
  void connect(std::uint8_t* ram, std::size_t ram_size, const std::uint8_t* rom, const std::uint8_t* cart,
               std::size_t cart_size);
  void reset(std::int64_t now);
  // Video output is computed only on frames that are shown (the frontend's fast-forward skips it).
  void set_render(bool on) { render_ = on; }

  // ---- the CPU's cycles ----
  // A cycle at `address`: the SAM-compatible registers at &FFC0-&FFDF are written here, and the cycle's length in
  // ticks (16 slow, 8 in the fast modes) is returned.
  [[nodiscard]] int mem_cycle(bool rnw, std::uint16_t address);
  // The RAM, ROM or cartridge byte the CPU reaches at `address` (nullptr for the I/O pages, which are the owner's,
  // or a cartridge's missing ROM). Writes into ROM land on a dummy page.
  [[nodiscard]] std::uint8_t* read_pointer(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t* write_pointer(std::uint16_t address) const;

  // ---- the chip's registers, &FF90-&FFDF ----
  [[nodiscard]] std::uint8_t read(int offset, std::uint8_t floating_bus);
  void write(int offset, std::uint8_t data, std::int64_t now);
  [[nodiscard]] std::uint8_t peek_register(int offset) const;  // no side effects (the debugger)
  // &FF90 bit 2 (MC2): the spare chip select is on, so a disk cartridge answers at &FF40-&FF5F.
  [[nodiscard]] bool scs_enabled() const { return (regs_[0] & 0x04) != 0; }

  // ---- interrupts ----
  [[nodiscard]] bool irq() const { return (regs_[0] & 0x20) != 0 && irq_ != 0; }
  [[nodiscard]] bool firq() const { return (regs_[0] & 0x10) != 0 && firq_ != 0; }

  // ---- the chip's own events ----
  [[nodiscard]] std::int64_t next_event() const;
  Event run_event(std::int64_t at);
  [[nodiscard]] bool hs() const { return hs_; }
  [[nodiscard]] bool field_sync() const { return fs_; }
  [[nodiscard]] int scanline() const { return scanline_; }
  [[nodiscard]] int frame_ticks() const { return kLineTicks * lines_; }

  // ---- video ----
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }
  [[nodiscard]] const std::vector<std::uint8_t>& colours() const { return colours_; }
  // A colour's luma and colour differences (Y, B-Y and R-Y, 0-1), from its RGB levels, for the composite decode.
  struct Ybr {
    float y = 0.0f, b_y = 0.0f, r_y = 0.0f;
  };
  [[nodiscard]] Ybr ybr(int colour) const { return ybr_[static_cast<std::size_t>(colour & 63)]; }
  // The VDG-compatible modes take PIA1's port B bits 7-3 (A/G, GM2-0, CSS), as the MC6847 does.
  void set_vdg_mode(unsigned mode);
  [[nodiscard]] bool legacy_video() const { return (regs_[0] & 0x80) != 0; }

  void sync_state(emu::StateArchive& ar);

private:
  // ---- memory ----
  void update_memory();
  void update_memory(int window);
  [[nodiscard]] std::uint8_t read_ram(std::uint32_t address) const { return ram_[address & ram_mask_]; }
  // ---- registers ----
  void write_register(int offset, std::uint8_t data, std::int64_t now);
  void write_mmu(int offset, std::uint8_t data);
  void write_palette(int offset, std::uint8_t data);
  void build_colour_tables();
  // ---- interrupts and the timer ----
  void set_interrupt(std::uint8_t source, bool level);
  void set_irq(std::uint8_t value) { irq_ = value; }
  void set_firq(std::uint8_t value) { firq_ = value; }
  void reset_timer(std::int64_t now);
  [[nodiscard]] int timer_period() const;
  // ---- video ----
  void new_frame();
  void record_line();
  void record_body_native();
  void record_body_legacy();
  void advance_row();
  [[nodiscard]] int lines_per_row() const;
  [[nodiscard]] std::uint32_t video_base() const;
  [[nodiscard]] std::uint8_t border_colour() const;
  void put_pixels(int x, int count, std::uint8_t colour);
  [[nodiscard]] std::uint8_t glyph(int character, int row) const;

  bool pal_ = false;
  bool render_ = true;
  int lines_ = kNtscLines;
  Mc6883 sam_;  // the SAM-compatible half: the registers at &FFC0-&FFDF, the CPU's rate and the VDG counters

  // the memory the MMU maps
  std::uint8_t* ram_ = nullptr;
  std::size_t ram_mask_ = 0x1FFFF;
  std::uint8_t* rom_ = nullptr;
  std::uint8_t* cart_ = nullptr;
  std::size_t cart_size_ = 0;
  std::array<std::uint8_t*, 9> read_bank_{};
  std::array<std::uint8_t*, 9> write_bank_{};
  std::array<std::uint8_t, 0x2000> dummy_{};  // a write into ROM lands here

  // the chip's state
  std::array<std::uint8_t, 16> regs_{};   // &FF90-&FF9F
  std::array<std::uint8_t, 16> mmu_{};    // &FFA0-&FFAF
  std::array<std::uint8_t, 16> palette_{};  // &FFB0-&FFBF
  std::uint8_t irq_ = 0, firq_ = 0;       // the pending sources (the enables are regs_[2], regs_[3])
  std::uint8_t interrupt_value_ = 0;      // the sources' levels now, for their rising edges
  bool blinking_ = false;                 // the timer's other output: the blink attribute's phase
  int timer_reload_ = 0;
  std::int64_t timer_at_ = kNever;

  // the palette's outputs
  std::array<std::uint32_t, 64> rgb_{};
  std::array<Ybr, 64> ybr_{};

  // the VDG-compatible lines
  unsigned vdg_mode_ = 0;

  // the line and the frame
  int scanline_ = 0;
  bool hs_ = true, fs_ = true;
  std::int64_t line_start_ = 0;
  std::int64_t hs_rise_at_ = kNever, hs_fall_at_ = kNever;
  // the video address counters
  bool legacy_ = false;
  std::uint32_t video_position_ = 0;
  int pitch_ = 0;
  int line_in_row_ = 0;
  // the picture: the last line's palette indices, and every line kept (and its indices, for a composite decode)
  std::array<std::uint8_t, kPictureWidth> line_{};
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint8_t> colours_;
};

} // namespace vitrine::devices
