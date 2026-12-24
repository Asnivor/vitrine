// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The CSG 4567, the VIC-III of the Commodore 65: the VIC-II's modes and sprites, 80 columns and 640 dots, character
// attributes, eight bitplanes up to 1280x400, a palette of 256 colours out of 4096, and the sharing of the memory
// between the picture and the processor. Written from the "C64DX System Specification" (Commodore, 1991), section 2.4.
//
// Time runs in memory cycles, four periods of the 14.3 MHz clock (14.2 MHz in PAL): 227.5 of them a line. A line is
// counted here from the point where the raster number changes (the specification's VINC, horizontal count 370), so the
// horizontal retrace and the sprites' fetches come first and the picture after them.
//
// - Sprites are fetched at counts 372 to 482, four cycles each, and the refresh takes six more. The picture's cells
//   take none to four of the four cycles that each lasts. The processor has the others.
// - At the C64's speed the processor has 65 cycles a line, one every eight counts. The 40-column modes cost it
//   nothing (there are no "bad lines"), the 80-column ones forty, and a sprite two.
// - The picture is drawn a character cell at a time, its colours looked up a memory cycle at a time.
class Vic3 {
public:
  static constexpr int kWidth = 736;  // half dots: a C64's dot is two of them
  static constexpr int kMaxRows = 292;
  static constexpr int kClocksPerCycle = 4;

  // What the chip fetches from. The colour RAM is the last 2K of bank 1.
  struct Bus {
    const std::uint8_t* bank0 = nullptr;
    const std::uint8_t* bank1 = nullptr;
    const std::uint8_t* characters = nullptr;  // 4K of ROM, seen at $1000 of video banks 0 and 2
    const std::uint8_t* cartridge = nullptr;   // a C64 cartridge's ROMH in the "Ultimax" map, or null
  };

  explicit Vic3(bool pal);

  // As reset(), with the palette's RAM empty.
  void power_on();
  void reset();
  void set_bus(const Bus& bus) { bus_ = bus; }
  void set_bank(int bank) { bank_ = bank & 3; }

  // One memory cycle.
  void tick();
  // Whether the processor may use the cycle that tick() has just run.
  [[nodiscard]] bool cpu_cycle(bool fast) const { return fast ? fast_cycle_ : slow_cycle_; }

  // ---- registers ----
  // $D000-$D07F, as seen in the mode (the C64's or the C65's) that the key register sets.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);
  void write_palette(int component, int index, std::uint8_t value);  // 0 red, 1 green, 2 blue
  [[nodiscard]] bool new_mode() const { return new_mode_; }
  [[nodiscard]] std::uint8_t control_a() const { return registers_[kControlA]; }
  [[nodiscard]] bool fast() const { return (registers_[kControlB] & kFast) != 0; }
  // The display address translator: where in the RAM (17 bits) the bitplane's byte at BPX and BPY is.
  [[nodiscard]] std::uint32_t translated_address(int plane) const;

  [[nodiscard]] bool irq() const { return (interrupts_ & registers_[kInterruptMask] & 0x0F) != 0; }
  // The light pen's line, low while it is lit (joystick port 1's fire button too).
  void set_light_pen(bool high);

  // ---- timing ----
  [[nodiscard]] bool pal() const { return pal_; }
  [[nodiscard]] int clocks_per_line() const { return pal_ ? 908 : 910; }
  [[nodiscard]] int lines_per_field() const { return pal_ ? 312 : 262; }
  [[nodiscard]] bool interlaced() const { return interlaced_; }
  [[nodiscard]] int raster() const { return raster_; }

  // ---- the picture ----
  // True once at the end of each field.
  bool take_frame_done() {
    const bool done = frame_done_;
    frame_done_ = false;
    return done;
  }
  [[nodiscard]] int rows() const { return pal_ ? kMaxRows : 242; }
  // The last picture: with interlace the two fields' rows go by turns; with 1280 dots each half dot has an early and
  // a late colour. Colours are 12 bits, red on top.
  [[nodiscard]] bool shown_interlaced() const { return shown_interlaced_; }
  [[nodiscard]] bool shown_1280() const { return shown_1280_; }
  [[nodiscard]] std::span<const std::uint16_t> row(int field, int row, bool late) const {
    const auto& buffer = late ? late_ : early_;
    return std::span(buffer).subspan(row_offset(field, row), kWidth);
  }

  void sync_state(emu::StateArchive& ar);

private:
  enum Register {
    kControl1 = 0x11,
    kRaster = 0x12,
    kSpriteEnable = 0x15,
    kControl2 = 0x16,
    kSpriteExpandY = 0x17,
    kMemory = 0x18,
    kInterrupts = 0x19,
    kInterruptMask = 0x1A,
    kSpritePriority = 0x1B,
    kSpriteMulticolour = 0x1C,
    kSpriteExpandX = 0x1D,
    kSpriteCollision = 0x1E,
    kDataCollision = 0x1F,
    kBorder = 0x20,
    kBackground0 = 0x21,
    kSpriteMulticolour0 = 0x25,
    kSpriteMulticolour1 = 0x26,
    kSpriteColour = 0x27,
    kKey = 0x2F,
    kControlA = 0x30,
    kControlB = 0x31,
    kPlaneEnable = 0x32,
    kPlaneAddress = 0x33,
    kPlaneComplement = 0x3B,
    kPlaneX = 0x3C,
    kPlaneY = 0x3D,
    kHorizontalPosition = 0x3E,
    kVerticalPosition = 0x3F,
  };
  // control register B
  static constexpr std::uint8_t kH640 = 0x80, kFast = 0x40, kAttributes = 0x20, kBitplanes = 0x10, kV400 = 0x08,
                                kH1280 = 0x04, kMono = 0x02, kInterlace = 0x01;
  static constexpr std::uint8_t kPaletteRam = 0x04;  // control register A's PAL
  static constexpr std::uint8_t kDisplayEnable = 0x10, kBitmap = 0x20, kExtendedColour = 0x40, kMulticolour = 0x10,
                                k25Rows = 0x08, k40Columns = 0x08;
  static constexpr std::uint8_t kRasterInterrupt = 0x01, kDataInterrupt = 0x02, kSpriteInterrupt = 0x04,
                                kPenInterrupt = 0x08;

  // A half dot before its colour is looked up: a palette index, or the number of the register that has it.
  static constexpr std::uint16_t kFromRegister = 0x1000, kHighlighted = 0x2000, kMultiplexed = 0x4000,
                                 kForeground = 0x8000;

  enum class Event : std::uint8_t { None, LineStart, SpriteFetch, SpritesInRetrace, Group, LineEnd };
  // What a memory cycle of the line is for.
  struct Slot {
    Event event = Event::None;
    std::uint8_t argument = 0;
    std::int8_t sprite = -1;      // fetched in this cycle
    std::int8_t cell_cycle = -1;  // 0-3: which of a picture cell's cycles
    bool refresh = false;
    std::int8_t slow_sprite = -1;  // the sprite that takes this cycle from the slow processor
    bool slow = false;             // one of the slow processor's 65
    bool slow_in_picture = false;  // ... during the picture's fetches
  };
  struct Sprite {
    bool dma = false, expand_flip = true;
    bool armed = false, wide = false;
    std::uint8_t row = 0;        // the counter's base: 0-63
    std::uint32_t data = 0;      // the line's 24 bits
    std::uint8_t remaining = 0;  // dots still to come
  };
  // A character's image once its attributes have been applied.
  struct Image {
    std::uint8_t bits = 0;
    std::uint16_t highlight = 0;
  };

  void build_slots();
  void line_start();
  void line_end();
  void fetch_sprite(int number);
  void group(int number);
  void sprite_dots(int first_count, std::array<std::uint8_t, 8>& masks, std::array<std::uint16_t, 8>& colours);
  void vertical_border();
  void fetch_cell(int number);
  void draw_characters(int cell, int half_dot);
  void draw_bitplanes(int cell, int half_dot);
  void draw_byte(int half_dot, int step, std::uint8_t bits, std::uint16_t on, std::uint16_t off);
  void draw_pairs(int half_dot, int step, std::uint8_t bits, const std::array<std::uint16_t, 4>& colours);
  [[nodiscard]] Image attributed(std::uint8_t bits, std::uint8_t attributes) const;
  [[nodiscard]] std::uint8_t fetch(unsigned address) const;
  [[nodiscard]] unsigned matrix_address() const;
  [[nodiscard]] unsigned plane_base(int plane, bool odd, bool wide) const;
  [[nodiscard]] bool bad_line() const;
  void latch_modes();
  void end_field();
  void output(int cycle);
  void rebuild_colours();
  void raise(std::uint8_t interrupt) { interrupts_ |= interrupt; }
  void collide(std::uint8_t& latch, std::uint8_t mask, std::uint8_t interrupt);
  [[nodiscard]] int fetches_per_cell() const;
  [[nodiscard]] int raster_compare() const {
    return registers_[kRaster] | (registers_[kControl1] & 0x80) << 1;
  }
  [[nodiscard]] std::size_t row_offset(int field, int row) const {
    return static_cast<std::size_t>(field * kMaxRows + row) * kWidth;
  }

  const bool pal_;
  Bus bus_;
  int bank_ = 0;
  std::array<Slot, 228> slots_{};

  // ---- registers ----
  std::array<std::uint8_t, 0x40> registers_{};
  std::uint8_t interrupts_ = 0, sprite_collision_ = 0, data_collision_ = 0, pen_x_ = 0, pen_y_ = 0;
  bool pen_high_ = true, pen_taken_ = false;
  bool new_mode_ = false, key_first_ = false;
  std::array<std::uint16_t, 256> palette_{};  // the RAM
  std::array<std::uint16_t, 256> colours_{};  // as the picture has them now

  // ---- the beam ----
  int clock_ = 0;  // into the line, 0-909
  int raster_ = 0;
  int row_ = -1;  // of the picture, or -1
  int field_ = 0;
  int first_raster_ = 0, last_raster_ = 0;  // the picture's first line, and the one after its last
  int shift_ = 0;                           // the horizontal position's, in half dots
  bool interlaced_ = false, frame_done_ = false;
  bool fast_cycle_ = false, slow_cycle_ = false;
  std::uint8_t blink_fields_ = 0;
  bool blink_on_ = true;

  // ---- the modes in force: a new one waits for the end of a character row ----
  std::uint8_t mode_ = 0;
  bool palette_ram_ = false;

  // ---- the picture's counters ----
  bool enabled_ = false;  // the display was on in line $30
  bool display_ = false;
  std::uint8_t cell_row_ = 7;
  std::uint16_t cell_base_ = 0;
  bool border_ = true, border_vertical_ = true;
  std::array<Sprite, 8> sprites_{};

  std::array<std::uint16_t, kWidth + 32> line_{};
  std::array<std::uint16_t, 16> group_{};

  std::vector<std::uint16_t> early_, late_;
  bool used_1280_ = false, shown_1280_ = false, shown_interlaced_ = false;
};

} // namespace vitrine::devices
