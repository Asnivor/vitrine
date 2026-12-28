// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C)2016-2026 LGB (Gábor Lénárt) <lgblgblgb@gmail.com>
// Copyright (C)2020-2022 Hernán Di Pietro <hernan.di.pietro@gmail.com>
// Derived from: Xemu (as of 2026-12-26) targets/mega65/vic4.c and vic4_palette.c (how a raster is put together, and where the "hot"
// registers put the borders and the text)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The VIC-IV, the MEGA65's video chip: the VIC-II's and the VIC-III's registers, and its own at $D048-$D07F, which say
// to the pixel where the borders and the text are, where in 28 bits the screen, the colours and the characters come
// from, and how wide and high a character is. Written from the MEGA65 Book's appendix "VIC-IV Video Interface
// Controller" and from Xemu's vic4.c, whose way of drawing a raster this follows.
//
// Time is the machine's: it calls end_raster() when a physical raster has passed, and the chip draws that raster from
// the registers as they are then. A change in the middle of a raster therefore shows from that raster's start.
//
// - A frame has 624 rasters in PAL and 526 in NTSC, of 800 dots; the VIC-II's raster number is half the physical one.
// - With the "hot" registers on (the reset state), a write to $D011, $D016, $D018 or $D031, or a change of the video
//   bank, sets the VIC-IV's own registers to what a VIC-II or VIC-III would show.
// - Which registers there are depends on the key written to $D02F: the C64's, the C65's or the MEGA65's.
//
// Not there yet: the raster rewrite buffer's double height, alpha blending, and the debug registers.
class Vic4 {
public:
  static constexpr int kWidth = 800;
  static constexpr std::uint32_t kChipRamMask = 0x7FFFF;   // the memory the chip fetches from wraps at 512K
  static constexpr std::uint32_t kColourRamMask = 0x7FFF;  // 32K

  // What the chip fetches from.
  struct Memory {
    const std::uint8_t* chip = nullptr;        // 512K, the machine's first banks
    const std::uint8_t* colour = nullptr;      // 32K
    const std::uint8_t* characters = nullptr;  // the 4K that hold the characters when they are "in ROM"
  };
  // Which registers show at $D000-$D07F and $D100-$D3FF.
  enum class Personality : std::uint8_t { C64, C65, Ethernet, Mega65 };

  explicit Vic4(bool pal);

  void set_memory(const Memory& memory) { memory_ = memory; }
  // The palettes too.
  void power_on();
  void reset();
  // CIA 2's video bank, 0 to 3.
  void set_bank(int bank);

  // ---- registers ----
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);
  // $D100-$D3FF: 0 red, 1 green, 2 blue, of the palette that $D070 maps.
  [[nodiscard]] std::uint8_t read_palette(int component, int index) const;
  void write_palette(int component, int index, std::uint8_t value);

  [[nodiscard]] Personality personality() const { return personality_; }
  // The hypervisor sets it without the key.
  void set_personality(Personality personality);
  [[nodiscard]] std::uint8_t control_a() const { return registers_[kControlA]; }
  [[nodiscard]] bool fast() const { return (registers_[kControlB] & 0x40) != 0; }       // FAST: 3.5 MHz
  [[nodiscard]] bool very_fast() const { return (registers_[kControlC] & 0x40) != 0; }  // VFAST: 40 MHz
  // The C128's 2 MHz bit, which a C64 program finds at $D030.
  [[nodiscard]] bool c128_fast() const { return c128_fast_; }
  [[nodiscard]] bool irq() const { return (interrupts_ & registers_[kInterruptMask] & 0x0F) != 0; }

  // ---- timing ----
  [[nodiscard]] bool pal() const { return pal_; }
  [[nodiscard]] int rasters() const { return pal_ ? 624 : 526; }
  [[nodiscard]] int raster() const { return raster_; }
  // The raster that has just passed is drawn, and the next one begins. True at the end of a frame.
  bool end_raster();

  // ---- the picture ----
  [[nodiscard]] int rows() const { return pal_ ? 576 : 480; }
  [[nodiscard]] std::span<const std::uint32_t> row(int y) const {
    return std::span(frame_).subspan(static_cast<std::size_t>(y) * kWidth, kWidth);
  }
  // The text screen as the chip is set to show it: for a test or a loader that waits for a prompt.
  [[nodiscard]] std::uint32_t screen_address() const;
  [[nodiscard]] int columns() const;
  [[nodiscard]] int text_rows() const { return row_count_ + 1; }
  [[nodiscard]] bool wide_characters() const { return (registers_[kControlC] & 0x01) != 0; }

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
    kSpriteColour = 0x27,
    kKey = 0x2F,
    kControlA = 0x30,
    kControlB = 0x31,
    kPlaneEnable = 0x32,
    kPlaneAddress = 0x33,
    kPlaneComplement = 0x3B,
    kTopBorder = 0x48,       // TBDRPOS, twelve bits
    kBottomBorder = 0x4A,    // BBDRPOS
    kTextX = 0x4C,           // TEXTXPOS
    kTextY = 0x4E,           // TEXTYPOS
    kXPosition = 0x50,
    kRasterRewrite = 0x51,
    kPhysicalRaster = 0x52,
    kControlC = 0x54,
    kSpriteTall = 0x55,      // SPRHGTEN
    kSpriteHeight = 0x56,    // SPRHGHT
    kSpriteWide = 0x57,      // SPRX64EN
    kLineStep = 0x58,        // LINESTEP, sixteen bits
    kCharXScale = 0x5A,      // CHRXSCL
    kCharYScale = 0x5B,      // CHRYSCL
    kSideBorder = 0x5C,      // SDBDRWD, fourteen bits, and HOTREG
    kCharCount = 0x5E,       // CHRCOUNT
    kSpriteXHigh = 0x5F,     // SPRXSMSBS
    kScreenPointer = 0x60,   // SCRNPTR, 28 bits, with more of CHRCOUNT, FCOLMCM and EXGLYPH
    kColourPointer = 0x64,   // COLPTR
    kCharPointer = 0x68,     // CHARPTR, 24 bits
    kSprite16Colours = 0x6B, // SPR16EN
    kSpritePointer = 0x6C,   // SPRPTRADR
    kStandard = 0x6F,        // RASLINE0 and PALNTSC
    kPaletteSelect = 0x70,
    kSpriteYAdjust = 0x72,   // SPRYADJ
    kSpriteV400 = 0x76,      // SPRENV400
    kSpriteYHigh = 0x77,     // SPRYMSBS, and SPRYSMSBS after it
    kRasterCompare = 0x79,   // RASCMP
    kControlD = 0x7A,
    kDisplayRows = 0x7B,
    kPlaneBank = 0x7C,       // BITPBANK
  };
  static constexpr std::uint8_t kDisplayEnable = 0x10, kBitmap = 0x20, kExtendedColour = 0x40, kMulticolour = 0x10,
                                k25Rows = 0x08, k40Columns = 0x08;
  static constexpr std::uint8_t kH640 = 0x80, kAttributes = 0x20, kBitplanes = 0x10, kV400 = 0x08;
  static constexpr std::uint8_t kChar16 = 0x01, kFullColourLow = 0x02, kFullColourHigh = 0x04;  // control register C
  static constexpr std::uint8_t kHotRegisters = 0x80;                                          // $D05D
  static constexpr std::uint8_t kRasterInterrupt = 0x01, kDataInterrupt = 0x02, kSpriteInterrupt = 0x04;
  static constexpr int kPaletteEntries = 0x400;  // four palettes of 256

  [[nodiscard]] int word(int reg, int high_mask) const {
    return registers_[static_cast<std::size_t>(reg)] | (registers_[static_cast<std::size_t>(reg) + 1] & high_mask) << 8;
  }
  void set_word(int reg, int high_mask, int value);
  [[nodiscard]] bool visible(int reg) const;
  [[nodiscard]] std::uint8_t colour_mask() const { return personality_ == Personality::C64 ? 0x0F : 0xFF; }
  [[nodiscard]] bool effective_v400() const;
  void apply_hot_registers();
  void update_side_borders();
  void update_vertical();
  void rebuild_colour(int entry);
  [[nodiscard]] const std::uint32_t* palette(int select) const;
  // Where the dots of the characters, or of the VIC-II's bitmap, are fetched from.
  struct Glyphs {
    const std::uint8_t* base = nullptr;
    std::uint32_t offset = 0, mask = 0;
    [[nodiscard]] std::uint8_t at(std::uint32_t index) const { return base[(offset + index) & mask]; }
  };
  [[nodiscard]] Glyphs glyph_source(bool second_half) const;
  void draw_raster(std::uint32_t* out);
  void draw_text(std::uint32_t* out, bool counts);
  void draw_bitplanes(std::uint32_t* out);
  void draw_sprites(std::uint32_t* out);
  [[nodiscard]] int text_top() const;
  void count_row();

  const bool pal_;
  Memory memory_;
  int bank_ = 0;

  std::array<std::uint8_t, 0x80> registers_{};
  std::array<std::array<std::uint8_t, kPaletteEntries>, 3> palette_bytes_{};
  std::array<std::uint32_t, kPaletteEntries> colours_{};      // as the picture has them
  std::array<std::uint32_t, 256> rom_colours_{};              // palette 0 with the C65's sixteen fixed colours
  Personality personality_ = Personality::C64;
  std::uint8_t interrupts_ = 0;
  std::uint8_t sprite_collision_ = 0, data_collision_ = 0;  // $D01E and $D01F, until they are read
  std::uint8_t screen_nibble_ = 0;  // $D018's upper half, kept for the hot registers
  bool c128_fast_ = false;          // $D030 as the C64's registers have it
  int compare_ = 0;                 // the raster that interrupts
  bool compare_physical_ = false;   // ... counted in physical rasters

  int raster_ = 0;       // the physical one
  int char_row_ = 0;     // 0-7, the row of a character's dots
  int display_row_ = 0;  // the row of text
  int row_count_ = 24;   // the last row of text
  int border_left_ = 80, border_right_ = 719;
  std::uint8_t blink_frames_ = 0;
  bool blink_on_ = false;

  std::vector<std::uint32_t> frame_;
  std::array<std::uint32_t, kWidth> line_{};
  std::array<std::uint8_t, kWidth> foreground_{};  // the raster's dots that sprites can be behind, and hit
  std::array<std::uint8_t, kWidth> sprite_dots_{};  // which sprites have a dot there
};

} // namespace vitrine::devices
