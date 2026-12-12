// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace vitrine::devices {

// The Texas Instruments TMS9918A family of video display processors: the TMS9918A and TMS9928A (60 Hz) and
// the TMS9929A (50 Hz, the European part the Memotech MTX has), and the original TMS9918 (no Graphics II).
// Vitrine's own, written from TI's TMS9918A/TMS9928A/TMS9929A data manual and Sean Young's "TMS9918A"
// notes; MAME's tms9928a (BSD-3-Clause) was read for the undocumented mixed modes and the Graphics II table
// masks; the VRAM access slots are the positions the openMSX team measured on a real TMS9918 (see README.md).
//
// Time is the chip's pixel clock (the "dot": its crystal / 2: 5.369 MHz NTSC, 5.344 MHz on the TMS9929A),
// an absolute count from power-on that only goes forward; the machine converts its CPU cycles to dots. A
// frame is lines() lines of 342 dots. The device is lazy: every port access carries its dot and catches the
// chip up first (drawing the picture and running the sprite logic up to it), and the machine calls run_to()
// at next_event() (the interrupt flag, a VRAM access the CPU is waiting on) and at the end of its frame.
//
// It does everything at its own moment within the line: the picture is drawn a pattern column at a time,
// each column's name, pattern and colour read as the raster reaches it, so mid-line changes show where they
// happen; the sprites for a line are looked up at the end of the line before (the fifth-sprite flag set
// then), and a collision is flagged as the raster passes the pixel where it happens; the CPU's VRAM reads
// and writes wait for the chip's next free access slot (few in the active display of the graphics modes:
// one every 32 dots, about 6 us), and a second access before the first has been served loses the first,
// as on the chip ("ideal" timing serves every access at once, as most emulators do).
//
// The picture includes the borders: 13 dots left of the 256-pixel display and 15 right of it; 27 lines above
// and 24 below at 60 Hz, 51 and 51 at 50 Hz. Pixels are 0xAARRGGBB from the palette set (palette()).
class Tms9918 {
public:
  enum class Model : std::uint8_t { Tms9918A, Tms9928A, Tms9929A, Tms9918 };
  enum class Palette : std::uint8_t { Datasheet, Memu, Monochrome };

  static constexpr int kLineDots = 342;
  static constexpr int kLeftBorder = 13;
  static constexpr int kActiveWidth = 256;
  static constexpr int kRightBorder = 15;
  static constexpr int kVisibleWidth = kLeftBorder + kActiveWidth + kRightBorder;  // 284
  static constexpr int kActiveLines = 192;
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  // Dots between a CPU access and the first slot that can serve it.
  static constexpr int kAccessLead = 4;
  // Where in its line (the last active line) the frame flag F is raised.
  static constexpr int kFrameFlagDot = 300;
  // Where in the line before a display line its sprites are looked up (after its own display).
  static constexpr int kSpriteDot = 280;

  explicit Tms9918(Model model = Model::Tms9929A, int vram_size = 16384);

  [[nodiscard]] Model model() const { return model_; }
  [[nodiscard]] bool pal() const { return model_ == Model::Tms9929A; }
  [[nodiscard]] int lines() const { return pal() ? 313 : 262; }
  [[nodiscard]] int top_border() const { return pal() ? 51 : 27; }
  [[nodiscard]] int bottom_border() const { return pal() ? 51 : 24; }
  [[nodiscard]] int visible_lines() const { return top_border() + kActiveLines + bottom_border(); }
  [[nodiscard]] std::int64_t frame_dots() const { return static_cast<std::int64_t>(lines()) * kLineDots; }

  // /RESET: the registers cleared (the display blanked, interrupts off), the port latch reset. VRAM keeps
  // what it holds; a power-on (power_on) fills it with a fixed pattern.
  void reset();
  void power_on();

  // Whether CPU accesses wait for the chip's access slots (the chip's own behaviour) or are served at once.
  void set_ideal_timing(bool ideal) { ideal_ = ideal; }

  // The CPU's port accesses, at dot `dot`: MODE 0 (data, VRAM) and MODE 1 (control: address and registers
  // written, status read).
  void write_data(std::uint8_t value, std::int64_t dot);
  void write_control(std::uint8_t value, std::int64_t dot);
  [[nodiscard]] std::uint8_t read_data(std::int64_t dot);
  [[nodiscard]] std::uint8_t read_status(std::int64_t dot);

  void run_to(std::int64_t dot);
  // The next dot at which something the machine sees can change (the interrupt line, an access served).
  [[nodiscard]] std::int64_t next_event() const;
  // /INT: the frame flag with interrupts enabled.
  [[nodiscard]] bool interrupt() const { return (status_ & 0x80) != 0 && (regs_[1] & 0x20) != 0; }

  // The picture: kVisibleWidth x visible_lines(), drawn as the frame goes (complete at its end).
  [[nodiscard]] const std::uint32_t* pixels() const;
  // The same picture as colour numbers (0-15, the backdrop's put in for 0), for a TV's decoder.
  [[nodiscard]] const std::uint8_t* colour_indices() const { return index_.data(); }
  // The dot at which the frame being drawn began (line 0: the first top border line).
  [[nodiscard]] std::int64_t frame_start() const { return frame_base_; }
  void set_palette(Palette p);
  [[nodiscard]] static std::array<std::uint32_t, 16> palette(Palette p);

  // ---- for debuggers and tests (no side effects) ----
  [[nodiscard]] std::uint8_t reg(int r) const { return regs_[static_cast<std::size_t>(r & 7)]; }
  [[nodiscard]] std::uint8_t status() const { return status_; }
  [[nodiscard]] std::uint16_t address() const { return addr_; }
  [[nodiscard]] std::uint8_t peek_vram(std::uint16_t a) const { return vram_[a & vram_mask_]; }
  void poke_vram(std::uint16_t a, std::uint8_t v) { vram_[a & vram_mask_] = v; }
  [[nodiscard]] std::vector<std::uint8_t>& vram() { return vram_; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int line_dot() const { return dot_; }
  // Accesses lost to a second one before they were served (not state: for tests and the log).
  [[nodiscard]] std::uint64_t lost_accesses() const { return lost_; }

  void sync_state(emu::StateArchive& ar);

private:
  enum class Access : std::uint8_t { None, Read, Write };
  enum class SlotTable : std::uint8_t { Off, Graphics, Multicolour, Text };

  // The display mode: bit 0 M1 (text), bit 1 M3 (Graphics II), bit 2 M2 (multicolour).
  [[nodiscard]] int mode() const;
  [[nodiscard]] bool display_on() const { return (regs_[1] & 0x40) != 0; }
  [[nodiscard]] bool sprite_line(int line) const {
    const int y = line + 1 - top_border();
    return y >= 0 && y < kActiveLines;
  }
  [[nodiscard]] SlotTable slot_table(int line) const;
  [[nodiscard]] std::int64_t next_slot(std::int64_t dot) const;
  [[nodiscard]] std::int64_t next_internal_event() const;
  void schedule(Access a, std::int64_t dot);
  void serve_access();
  void set_register(int r, std::uint8_t v);
  void update_tables();
  void draw(int from, int to);  // pixels [from, to) of the current line
  void fetch_column(int y, int column);
  void evaluate_sprites(int y);
  void end_line();

  Model model_;
  std::vector<std::uint8_t> vram_;
  std::uint16_t vram_mask_ = 0x3FFF;
  std::array<std::uint8_t, 8> regs_{};
  std::uint8_t status_ = 0;
  std::uint16_t addr_ = 0;
  std::uint8_t latch_ = 0;     // the first byte of a control pair
  bool second_ = false;        // the next control write is the second
  std::uint8_t buffer_ = 0;    // the read-ahead / write buffer
  Access pending_ = Access::None;
  std::int64_t pending_at_ = kNever;  // the slot that serves it
  bool ideal_ = false;

  // derived from the registers
  std::uint16_t name_ = 0, colour_ = 0, pattern_ = 0, sat_ = 0, spg_ = 0;
  std::uint16_t colour_mask_ = 0x3FFF, pattern_mask_ = 0x3FFF;

  // the raster
  std::int64_t pos_ = 0;        // dots run (absolute)
  std::int64_t frame_base_ = 0; // the current frame's first dot
  int line_ = 0, dot_ = 0;      // where pos_ is in the frame
  bool sprite_done_ = false, flag_done_ = false;  // this line's events, once run
  std::int64_t frame_flag_at_ = -1;  // the last F dot (a status read at it loses F)
  // the column being drawn (its data fetched as the raster reached it)
  int column_ = -1;
  std::uint8_t col_pattern_ = 0, col_fg_ = 0, col_bg_ = 0;
  // the sprites of the line being drawn: each active pixel's colour (0: none), and the first collision's x
  std::array<std::uint8_t, kActiveWidth> sprite_line_{};
  int collision_x_ = -1;

  std::vector<std::uint8_t> index_;        // the picture as colour numbers, drawn as the raster goes
  mutable std::vector<std::uint32_t> frame_;  // and in the palette's colours, made when asked for
  mutable bool dirty_ = true;
  std::array<std::uint32_t, 16> palette_{};
  std::uint64_t lost_ = 0;
};

} // namespace vitrine::devices
