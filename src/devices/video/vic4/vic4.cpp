// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C)2016-2026 LGB (Gábor Lénárt) <lgblgblgb@gmail.com>
// Copyright (C)2020-2022 Hernán Di Pietro <hernan.di.pietro@gmail.com>
// Derived from: Xemu (as of 2026-12-26) targets/mega65/vic4.c and vic4_palette.c (how a raster is put together, where the "hot"
// registers put the borders and the text, and the registers as the hypervisor leaves them)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/vic4/vic4.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>

namespace vitrine::devices {

namespace {

// ---- the frame ----
constexpr int kRasterCorrection = 3;   // the chip's own pipeline, in rasters
constexpr int kFrameMargin = 21;       // rasters of a frame that are never the picture's
constexpr int kTextHeight = 400;       // 25 rows of 8 dots, two rasters each
constexpr int kFirstRasterNtsc = 7;    // RASLINE0: the VIC-II's first raster, which moves the picture up
constexpr int kFirstRowPal = 16, kFirstRowNtsc = 1;  // the first raster of the picture that is given out
constexpr int kBlinkFrames = 30;
constexpr int kMaxSideBorder = Vic4::kWidth / 2;

// the 38 and 78-column borders: how far in they come
constexpr int kNarrowLeft40 = 14, kNarrowLeft80 = 15, kNarrowRight = 18;
// The VIC-III drew its 80 columns two dots to the left, and programs count on it (the "errata level" 0).
constexpr int kVic3TextShift = 2;

// ---- the words of the 16-bit character mode ("super extended attributes") ----
// the colour RAM's word
constexpr unsigned kFlipVertical = 0x8000, kFlipHorizontal = 0x4000, kGotoX = 0x1000, kNibbleColour = 0x0800,
                   kTrimBit3 = 0x0400;
// a GOTOX's screen word
constexpr unsigned kGotoPosition = 0x03FF, kRowOffsetSign = 0x1000;
constexpr int kRowOffsetShift = 13;
// attributes in a colour byte: the VIC-III's in the upper half
constexpr unsigned kBlink = 0x10, kReverse = 0x20, kBold = 0x40, kUnderline = 0x80;

constexpr unsigned kCharacterMask = 0x1FFF;  // 8192 characters at most

// The C65's sixteen colours, four bits a part: what a program that sets no palette expects.
constexpr std::array<std::uint8_t, 48> kDefaultColours{
    0,  0,  0,  15, 15, 15, 15, 0,  0,  0, 15, 15, 15, 0,  15, 0, 15, 0,  0, 0, 15, 15, 15, 0,
    15, 6,  0,  10, 4,  0,  15, 7,  7,  5, 5,  5,  8,  8,  8,  9, 15, 9,  9, 9, 15, 11, 11, 11,
};

// The registers once the hypervisor and a ROM have started: BASIC's 80 columns. (Xemu's table; $D02F is left out.)
constexpr std::array<std::uint8_t, 0x80> kStartValues{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1B, 0xFF, 0x00, 0x00, 0x00, 0xC9, 0x00, 0x24, 0xE1, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x06, 0x06, 0x01, 0x02, 0x03, 0x01, 0x02, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x53,
    0x64, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x68, 0x00, 0xF8, 0x01, 0x50, 0x00, 0x68, 0x00,
    0x00, 0x81, 0x00, 0x00, 0x40, 0x00, 0x15, 0x00, 0x50, 0x00, 0x78, 0x01, 0x50, 0xC0, 0x50, 0x00,
    0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x00, 0x10, 0x00, 0x00, 0xF8, 0x0F, 0x00, 0x00,
    0xFF, 0x00, 0x00, 0x11, 0x00, 0x80, 0x00, 0x00, 0x00, 0xFF, 0x88, 0x18, 0xD2, 0x00, 0x00, 0x7F,
};

[[nodiscard]] constexpr std::uint8_t swap_nibbles(std::uint8_t value) {
  return static_cast<std::uint8_t>(value << 4 | value >> 4);
}

[[nodiscard]] constexpr std::uint8_t reversed(std::uint8_t value) {
  std::uint8_t result = 0;
  for (int bit = 0; bit < 8; ++bit) {
    result = static_cast<std::uint8_t>(result << 1 | ((value >> bit) & 1));
  }
  return result;
}

} // namespace

Vic4::Vic4(bool pal) : pal_(pal) {
  frame_.resize(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(rows()), 0xFF000000u);
  power_on();
}

void Vic4::power_on() {
  for (int entry = 0; entry < kPaletteEntries; ++entry) {
    const std::size_t colour = static_cast<std::size_t>(entry & 0x0F) * 3;
    for (std::size_t part = 0; part < 3; ++part) {
      // (a register has the upper half of a part in its lower half: both halves the same give $00 to $FF)
      const std::uint8_t value = kDefaultColours[colour + part];
      palette_bytes_[part][static_cast<std::size_t>(entry)] = static_cast<std::uint8_t>(value << 4 | value);
    }
    palette_bytes_[0][static_cast<std::size_t>(entry)] &= 0xEF;
    rebuild_colour(entry);
  }
  reset();
}

// The chip as the hypervisor hands it to a ROM: the MEGA65's registers showing, and the values of a started machine.
void Vic4::reset() {
  registers_.fill(0);
  personality_ = Personality::Mega65;
  interrupts_ = 0;
  sprite_collision_ = 0;
  data_collision_ = 0;
  c128_fast_ = false;
  compare_ = 0;
  compare_physical_ = false;
  raster_ = 0;
  char_row_ = 0;
  display_row_ = 0;
  blink_frames_ = 0;
  blink_on_ = false;
  registers_[kSideBorder + 1] = kHotRegisters;
  for (int reg = 0x7F; reg >= 0; --reg) {
    if (reg != kKey) {
      write(reg, kStartValues[static_cast<std::size_t>(reg)]);
    }
  }
  registers_[kStandard] = static_cast<std::uint8_t>((registers_[kStandard] & 0x7F) | (pal_ ? 0x00 : 0x80));
  apply_hot_registers();
}

void Vic4::set_personality(Personality personality) { personality_ = personality; }

void Vic4::set_bank(int bank) {
  if (bank_ == (bank & 3)) {
    return;
  }
  bank_ = bank & 3;
  if ((registers_[kSideBorder + 1] & kHotRegisters) != 0) {
    apply_hot_registers();
  }
}

void Vic4::set_word(int reg, int high_mask, int value) {
  const auto at = static_cast<std::size_t>(reg);
  registers_[at] = static_cast<std::uint8_t>(value);
  registers_[at + 1] = static_cast<std::uint8_t>((registers_[at + 1] & ~high_mask) | ((value >> 8) & high_mask));
}

bool Vic4::effective_v400() const {
  // (V400 with one raster a row and the rewrite buffer at half height shows 200 lines)
  const bool halved = registers_[kCharYScale] == 0 && (registers_[kRasterRewrite] & 0x40) != 0;
  return (registers_[kControlB] & kV400) != 0 && !halved;
}

// SDBDRWD, CSEL and H640 give the dots where the side borders end and begin.
void Vic4::update_side_borders() {
  const int side = std::min(word(kSideBorder, 0x3F), kMaxSideBorder);
  const bool wide = (registers_[kControlB] & kH640) != 0;
  if ((registers_[kControl2] & k40Columns) != 0) {
    border_left_ = side;
    border_right_ = kWidth - side - (wide ? 0 : 1);
  } else {
    border_left_ = side + (wide ? kNarrowLeft80 : kNarrowLeft40);
    border_right_ = kWidth - side - kNarrowRight;
  }
}

// The VIC-II's RSEL, YSCROLL and XSCROLL, as the VIC-IV's border and text positions.
void Vic4::update_vertical() {
  const int display_height = rasters() - kFrameMargin;
  const int top = (display_height - kTextHeight) / 2;
  const int first = 2 * (pal_ ? 0 : kFirstRasterNtsc);
  const int scroll_x = registers_[kControl2] & 7, scroll_y = registers_[kControl1] & 7;
  const bool wide = (registers_[kControlB] & kH640) != 0;
  set_word(kTextX, 0x0F, word(kSideBorder, 0x3F) + 2 * scroll_x - (wide ? kVic3TextShift : 0));
  registers_[kDisplayRows] = effective_v400() ? 49 : 24; // the last row: a program may write any other
  if ((registers_[kControl1] & k25Rows) != 0) {
    set_word(kTopBorder, 0x0F, kRasterCorrection + top - first);
    set_word(kBottomBorder, 0x0F, kRasterCorrection + display_height - top - first - 1);
  } else {
    set_word(kTopBorder, 0x0F, kRasterCorrection + top - first + 8);
    set_word(kBottomBorder, 0x0F, kRasterCorrection + display_height - top - first - 7);
  }
  set_word(kTextY, 0x0F, kRasterCorrection + top - first - 6 + 2 * scroll_y);
}

// What a write to a VIC-II or VIC-III register does to the VIC-IV's own, while HOTREG is set.
void Vic4::apply_hot_registers() {
  update_side_borders();
  update_vertical();
  const bool wide = (registers_[kControlB] & kH640) != 0;
  const int width = wide ? 80 : 40;
  registers_[kCharCount] = static_cast<std::uint8_t>(width);
  registers_[kScreenPointer + 3] &= 0xC0;  // no megabyte, and none of CHRCOUNT's upper bits
  set_word(kLineStep, 0xFF, width);
  const auto bank = static_cast<std::uint8_t>(bank_ << 6);
  // the screen is at a multiple of 1K, of 2K with 80 columns
  registers_[kScreenPointer] = 0;
  registers_[kScreenPointer + 1] =
      static_cast<std::uint8_t>(bank | (wide ? (screen_nibble_ & 0x0E) << 2 : screen_nibble_ << 2));
  registers_[kScreenPointer + 2] = 0;
  // the sprites' pointers are the last eight bytes of the screen's 1K, or of its 2K
  std::uint8_t sprites = static_cast<std::uint8_t>(screen_nibble_ << 2 | 0x03);
  if (wide || effective_v400()) {
    sprites |= 0x04;
  }
  registers_[kSpritePointer] = 0xF8;
  registers_[kSpritePointer + 1] = static_cast<std::uint8_t>(bank | (sprites & 0x3F));
  registers_[kSpritePointer + 2] &= 0x80;
  registers_[kCharPointer + 1] = static_cast<std::uint8_t>(bank | (registers_[kCharPointer + 1] & 0x3F));
  set_word(kColourPointer, 0xFF, 0);
}

// ---- registers ----

bool Vic4::visible(int reg) const {
  switch (personality_) {
  case Personality::C64: return reg <= kControlA;
  case Personality::C65: return reg < kTopBorder;
  default: return true;
  }
}

std::uint8_t Vic4::peek(int reg) const {
  reg &= 0x7F;
  if (!visible(reg)) {
    return 0xFF;
  }
  const std::uint8_t value = registers_[static_cast<std::size_t>(reg)];
  const int vic2_raster = raster_ >> 1;
  switch (reg) {
  case kControl1: return static_cast<std::uint8_t>((value & 0x7F) | (vic2_raster & 0x100) >> 1);
  case kRaster: return static_cast<std::uint8_t>(vic2_raster);
  case kControl2: return static_cast<std::uint8_t>(value | 0xC0);
  case kMemory:  // from where the screen and the characters are now
    return static_cast<std::uint8_t>(((registers_[kScreenPointer + 1] << 2) & 0xF0) |
                                     ((registers_[kCharPointer + 1] >> 2) & 0x0F));
  case kInterrupts: return static_cast<std::uint8_t>(interrupts_ | 0x70 | (irq() ? 0x80 : 0));
  case kInterruptMask: return static_cast<std::uint8_t>(value | 0xF0);
  case kSpriteCollision: return sprite_collision_;
  case kDataCollision: return data_collision_;
  case kControlA:
    return personality_ == Personality::C64 ? static_cast<std::uint8_t>(0xFE | (c128_fast_ ? 1 : 0)) : value;
  case kXPosition: return 0;
  case kPhysicalRaster: return static_cast<std::uint8_t>(raster_);
  case kPhysicalRaster + 1: return static_cast<std::uint8_t>((value & 0xF8) | (raster_ >> 8 & 7));
  case kRasterCompare: return static_cast<std::uint8_t>(compare_);
  case kControlD:  // FNRST!CMP reads as the source of the compare
    return static_cast<std::uint8_t>((value & 0x78) | (compare_physical_ ? (compare_ >> 8 & 7) : 0x80));
  default: break;
  }
  if (reg >= kBorder && reg < kKey && personality_ == Personality::C64) {
    return static_cast<std::uint8_t>(value | 0xF0);
  }
  return value;
}

std::uint8_t Vic4::read(int reg) {
  const std::uint8_t value = peek(reg);
  if (visible(reg & 0x7F)) {  // the collisions are forgotten once they have been read
    if ((reg & 0x7F) == kSpriteCollision) {
      sprite_collision_ = 0;
    } else if ((reg & 0x7F) == kDataCollision) {
      data_collision_ = 0;
    }
  }
  return value;
}

void Vic4::write(int reg, std::uint8_t value) {
  reg &= 0x7F;
  if (!visible(reg)) {
    return;
  }
  const auto at = static_cast<std::size_t>(reg);
  bool hot = false, borders = false;
  switch (reg) {
  case kControl1:
    hot = registers_[at] != value;
    compare_ = (compare_ & 0xFF) | (value & 0x80) << 1;  // RST8
    compare_physical_ = false;
    break;
  case kRaster:
    compare_ = (compare_ & 0x100) | value;
    compare_physical_ = false;
    break;
  case kControl2: hot = registers_[at] != value; break;
  case kMemory:
    // VM13-VM10 and CB13-CB11: the characters' place straight away, the screen's through the hot registers
    registers_[kCharPointer] = 0;
    registers_[kCharPointer + 1] = static_cast<std::uint8_t>((value & 0x0E) << 2);
    registers_[kCharPointer + 2] = 0;
    registers_[kScreenPointer + 2] &= 0xF0;
    screen_nibble_ = static_cast<std::uint8_t>(value >> 4);
    hot = true;
    break;
  case kInterrupts:  // a set bit clears that interrupt
    interrupts_ = static_cast<std::uint8_t>(interrupts_ & ~value & 0x0F);
    return;
  case kInterruptMask: value &= 0x0F; break;
  case kSpriteCollision:
  case kDataCollision: return;  // read only
  case kKey: {
    const unsigned key = static_cast<unsigned>(registers_[at]) << 8 | value;
    personality_ = key == 0xA596   ? Personality::C65
                   : key == 0x4753 ? Personality::Mega65
                   : key == 0x4554 ? Personality::Ethernet
                                   : Personality::C64;
    break;
  }
  case kControlA:
    if (personality_ == Personality::C64) {  // the C128's 2 MHz bit is all that a C64 program finds here
      c128_fast_ = (value & 0x01) != 0;
      return;
    }
    break;
  case kControlB: hot = true; break;
  case kXPosition:
  case kPhysicalRaster: return;  // read only
  case kRasterRewrite: value = static_cast<std::uint8_t>((value & 0xC0) | (registers_[at] & 0x3F)); break;
  case kPhysicalRaster + 1: value &= 0xF8; break;
  case kSideBorder: borders = true; break;
  case kSideBorder + 1: borders = ((registers_[at] ^ value) & 0x3F) != 0; break;
  case kStandard:  // PALNTSC stays as the machine was built
    value = static_cast<std::uint8_t>((value & 0x7F) | (registers_[at] & 0x80));
    break;
  case kRasterCompare: compare_ = (compare_ & 0x700) | value; break;
  case kControlD:
    compare_physical_ = (value & 0x80) == 0;
    if (compare_physical_) {
      compare_ = (compare_ & 0xFF) | (value & 0x07) << 8;
    }
    break;
  default:
    if (reg >= 0x40 && reg < kTopBorder) {
      return;  // the display address translator's ports: not there
    }
    if (reg >= kBorder && reg < kKey) {
      value &= colour_mask();
    }
    break;
  }
  registers_[at] = value;
  if (hot && (registers_[kSideBorder + 1] & kHotRegisters) != 0) {
    apply_hot_registers();
  } else if (borders) {
    update_side_borders();
  }
}

std::uint8_t Vic4::read_palette(int component, int index) const {
  const auto entry = static_cast<std::size_t>((index & 0xFF) | (registers_[kPaletteSelect] & 0xC0) << 2);
  return palette_bytes_[static_cast<std::size_t>(component)][entry];
}

void Vic4::write_palette(int component, int index, std::uint8_t value) {
  if (personality_ == Personality::C65) {  // the VIC-III's palette has four bits a part, and red's FGBG bit
    value &= component == 0 ? 0x1F : 0x0F;
  }
  const int entry = (index & 0xFF) | (registers_[kPaletteSelect] & 0xC0) << 2;
  palette_bytes_[static_cast<std::size_t>(component)][static_cast<std::size_t>(entry)] = value;
  rebuild_colour(entry);
}

void Vic4::rebuild_colour(int entry) {
  const auto at = static_cast<std::size_t>(entry);
  const std::uint32_t red = swap_nibbles(static_cast<std::uint8_t>(palette_bytes_[0][at] & 0xEF));
  const std::uint32_t green = swap_nibbles(palette_bytes_[1][at]);
  const std::uint32_t blue = swap_nibbles(palette_bytes_[2][at]);
  colours_[at] = 0xFF000000u | red << 16 | green << 8 | blue;
  // without $D030's PAL bit, colours 0 to 15 of palette 0 are fixed: the hypervisor keeps them in palette 3
  constexpr int kFixedPalette = 0x300;
  if (entry >= kFixedPalette && entry < kFixedPalette + 16) {
    rom_colours_[at - kFixedPalette] = colours_[at];
  } else if (entry >= 16 && entry < 256) {
    rom_colours_[at] = colours_[at];
  }
}

const std::uint32_t* Vic4::palette(int select) const {
  constexpr std::uint8_t kPaletteRam = 0x04;  // $D030's PAL
  if (select == 0 && (registers_[kControlA] & kPaletteRam) == 0) {
    return rom_colours_.data();
  }
  return colours_.data() + static_cast<std::size_t>(select & 3) * 256;
}

std::uint32_t Vic4::screen_address() const {
  return static_cast<std::uint32_t>(registers_[kScreenPointer]) |
         static_cast<std::uint32_t>(registers_[kScreenPointer + 1]) << 8 |
         static_cast<std::uint32_t>(registers_[kScreenPointer + 2]) << 16 |
         static_cast<std::uint32_t>(registers_[kScreenPointer + 3] & 0x0F) << 24;
}

int Vic4::columns() const { return registers_[kCharCount] | (registers_[kScreenPointer + 3] & 0x30) << 4; }

// ---- the picture ----

// Where the characters' dots are: the 4K "in ROM" when a C64's program points at them, else the RAM.
Vic4::Glyphs Vic4::glyph_source(bool second_half) const {
  constexpr std::uint32_t kRomMask = 0xFFF;
  constexpr std::uint8_t kC65Characters = 0x40;  // $D030's CROM9
  constexpr std::uint32_t kC65Font = 0x29000;
  const std::uint32_t address = static_cast<std::uint32_t>(registers_[kCharPointer]) |
                                static_cast<std::uint32_t>(registers_[kCharPointer + 1]) << 8 |
                                static_cast<std::uint32_t>(registers_[kCharPointer + 2]) << 16;
  const std::uint32_t offset = second_half ? 0x800 : 0;
  if ((registers_[kControl1] & kBitmap) != 0) {
    return {memory_.chip, address & 0xFFE000, kChipRamMask};  // the bitmap starts on 8K
  }
  if (address == 0x1000 || address == 0x1800 || address == 0x9000 || address == 0x9800) {
    if ((registers_[kControlA] & kC65Characters) != 0) {
      return {memory_.chip + kC65Font, address + offset, kRomMask};
    }
    return {memory_.characters, address + offset, kRomMask};
  }
  return {memory_.chip, address + offset, kChipRamMask};
}

void Vic4::count_row() {
  if (++char_row_ > 7) {
    char_row_ = 0;
    ++display_row_;
  }
}

// A raster of the text or of the VIC-II's bitmap, from where the text begins to the right border.
void Vic4::draw_text(std::uint32_t* out, bool counts) {
  const std::uint8_t control1 = registers_[kControl1], control2 = registers_[kControl2];
  const std::uint8_t control_b = registers_[kControlB], control_c = registers_[kControlC];
  const bool bitmap = (control1 & kBitmap) != 0, extended = (control1 & kExtendedColour) != 0;
  const bool multicolour = (control2 & kMulticolour) != 0;
  const bool wide = (control_b & kH640) != 0, attributes = (control_b & kAttributes) != 0;
  const bool words = (control_c & kChar16) != 0;
  const bool full_multicolour = (registers_[kScreenPointer + 3] & 0x40) != 0;  // FCOLMCM
  const std::uint8_t select = registers_[kPaletteSelect];
  const std::uint32_t* const main_palette = palette(select >> 4 & 3);
  const std::uint32_t* const alternate_palette = palette(select & 3);
  const std::uint32_t* colours = main_palette;
  const std::uint8_t* const chip = memory_.chip;
  const std::uint8_t background = registers_[kBackground0];
  const int right = border_right_;
  const int text_x = std::clamp(word(kTextX, 0x0F), 0, kWidth);
  // how far into a character one dot of the 800 goes, sixteen bits of fraction: CHRXSCL is in 120ths
  const std::uint32_t step = (static_cast<std::uint32_t>(registers_[kCharXScale]) << 16) / 120u / (wide ? 1u : 2u);
  const int line_step = word(kLineStep, 0xFF);
  const int count = columns();

  for (int x = border_left_; x < text_x; ++x) {
    out[x] = colours[background];
  }
  int x = text_x;
  if (display_row_ <= registers_[kDisplayRows]) {
    const bool chary16 = (registers_[kControlD] & 0x10) != 0 && (control_b & kBitplanes) == 0 && !effective_v400();
    const Glyphs glyphs = glyph_source(chary16 && (raster_ & 1) != 0);
    std::uint32_t colour_at = static_cast<std::uint32_t>(word(kColourPointer, 0xFF) + display_row_ * line_step);
    std::uint32_t screen_at = screen_address() + static_cast<std::uint32_t>(display_row_ * line_step);
    const int text_start = x;
    int row_offset = 0;         // a GOTOX's: which row of the characters after it
    bool paint_background = true;
    std::uint8_t mask = 0xFF;   // a GOTOX's row mask
    for (int column = 0; column < count; ++column) {
      unsigned colour_word = memory_.colour[colour_at++ & kColourRamMask];
      unsigned screen_word = chip[screen_at++ & kChipRamMask];
      if (words) {
        colour_word = colour_word << 8 | memory_.colour[colour_at++ & kColourRamMask];
        screen_word |= static_cast<unsigned>(chip[screen_at++ & kChipRamMask]) << 8;
        if ((colour_word & kGotoX) != 0) {
          // not a character: the place on the raster where the next one goes, counted from the text's start
          const int range = wide ? 0x400 : 0x800;
          const int position = static_cast<int>(screen_word & kGotoPosition) * (wide ? 1 : 2);
          x = range - position <= text_start ? text_start - (range - position) : position + text_start;
          x = std::min(x, kWidth);
          row_offset = static_cast<int>(screen_word >> kRowOffsetShift & 7);
          if ((screen_word & kRowOffsetSign) != 0) {
            row_offset = -row_offset;
          }
          paint_background = (colour_word & kFlipVertical) == 0;
          if ((colour_word & kNibbleColour) != 0) {
            mask = (colour_word & (1u << char_row_)) != 0 ? 0xFF : 0x00;
          } else {
            mask = 0xFF;
            const bool alternate = (colour_word & kBold) != 0 && (colour_word & kReverse) != 0 && !attributes;
            colours = alternate ? alternate_palette : main_palette;
          }
          continue;
        }
      }
      const unsigned character = extended ? screen_word & 0x3F : screen_word & kCharacterMask;
      const std::uint8_t cell_background = extended ? registers_[kBackground0 + (screen_word >> 6 & 3)] : background;
      const bool nibbles = (colour_word & kNibbleColour) != 0;
      const int trim = static_cast<int>(screen_word >> 13) + ((colour_word & kTrimBit3) != 0 && nibbles ? 8 : 0);
      const int glyph_row = (colour_word & kFlipVertical) != 0 ? 7 - char_row_ : char_row_;
      const bool flip = (colour_word & kFlipHorizontal) != 0;
      const bool full_colour =
          (character < 0x100 ? (control_c & kFullColourLow) != 0 : (control_c & kFullColourHigh) != 0) && !bitmap;
      if (nibbles || full_colour) {
        // eight bytes a row from anywhere in the RAM, a colour each or (NCM) two
        const std::uint32_t data =
            static_cast<std::uint32_t>(static_cast<int>(character) * 64 + (glyph_row + row_offset) * 8);
        const int width = (nibbles ? 16 : 8) - trim;
        const std::uint32_t* const from =
            !nibbles && attributes && (colour_word & (kBold | kReverse)) == (kBold | kReverse) ? alternate_palette
                                                                                              : colours;
        const std::uint32_t foreground = from[colour_word & 0xFF];
        for (std::uint32_t at = 0; static_cast<int>(at >> 16) < width && x < right; at += step, ++x) {
          const int dot = static_cast<int>(at >> 16);
          std::uint8_t value = 0;
          if (nibbles) {
            const int place = flip ? width - 1 - dot : dot;
            const std::uint8_t pair = chip[(data + static_cast<std::uint32_t>(place / 2)) & kChipRamMask];
            value = static_cast<std::uint8_t>((place & 1) != 0 ? pair >> 4 : pair & 0x0F);
          } else {
            value = chip[(data + static_cast<std::uint32_t>(flip ? width - 1 - dot : dot)) & kChipRamMask];
          }
          value &= mask;
          foreground_[static_cast<std::size_t>(x)] = value;
          if (value == (nibbles ? 0x0F : 0xFF)) {
            out[x] = foreground;
          } else if (value != 0) {
            out[x] = nibbles ? from[(colour_word & 0xF0) | value] : from[value];
          } else if (paint_background) {
            out[x] = from[cell_background];
          }
        }
        continue;
      }
      const std::uint32_t cell = bitmap ? static_cast<std::uint32_t>(display_row_ * line_step + column) : character;
      std::uint8_t bits = glyphs.at(cell * 8 + static_cast<std::uint32_t>(glyph_row));
      if (flip) {
        bits = reversed(bits);
      }
      const int width = 8 - trim;
      if (multicolour && (bitmap || full_multicolour || (colour_word & 0x08) != 0)) {
        std::array<std::uint8_t, 4> sources{background, 0, 0, 0};
        if (bitmap) {
          sources[1] = static_cast<std::uint8_t>(screen_word >> 4 & 0x0F);
          sources[2] = static_cast<std::uint8_t>(screen_word & 0x0F);
          sources[3] = static_cast<std::uint8_t>(full_multicolour ? colour_word : colour_word & 0x0F);
        } else {
          sources[1] = registers_[kBackground0 + 1];
          sources[2] = registers_[kBackground0 + 2];
          sources[3] = static_cast<std::uint8_t>(full_multicolour ? colour_word : colour_word & 0x07);
        }
        bits &= mask;
        for (std::uint32_t at = 0; static_cast<int>(at >> 16) < width && x < right; at += step, ++x) {
          const int pair = (bits >> (6 - (static_cast<int>(at >> 16) & 6))) & 3;
          foreground_[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(pair & 2);
          if (pair != 0 || paint_background) {
            out[x] = colours[sources[static_cast<std::size_t>(pair)]];
          }
        }
        continue;
      }
      std::uint8_t on = static_cast<std::uint8_t>(bitmap ? screen_word >> 4 & 0x0F : colour_word & 0x0F);
      const std::uint8_t off = bitmap ? static_cast<std::uint8_t>(screen_word & 0x0F) : cell_background;
      const std::uint32_t* from = colours;
      if (attributes && !multicolour && (colour_word & 0xF0) != 0) {
        // the VIC-III's attributes: a blinking character shows them every other half second, and one that only
        // blinks is hidden in between
        if ((colour_word & kBlink) == 0 || blink_on_) {
          if ((colour_word & kBold) != 0 && (colour_word & kReverse) != 0) {
            from = alternate_palette;
          } else if ((colour_word & kReverse) != 0) {
            bits = static_cast<std::uint8_t>(~bits);
          }
          if ((colour_word & kBold) != 0) {
            on |= 0x10;
          }
          if (char_row_ == 7 && (colour_word & kUnderline) != 0) {
            bits = 0xFF;
          }
        } else if ((colour_word & 0xF0) == kBlink) {
          bits = 0;
        }
      }
      bits &= mask;
      const std::uint32_t on_colour = from[on], off_colour = from[off];
      for (std::uint32_t at = 0; static_cast<int>(at >> 16) < width && x < right; at += step, ++x) {
        if ((bits & (0x80 >> (at >> 16))) != 0) {
          foreground_[static_cast<std::size_t>(x)] = 1;
          out[x] = on_colour;
        } else if (paint_background) {
          out[x] = off_colour;
        }
      }
    }
  }
  if (counts) {
    count_row();
  }
  for (; x < right; ++x) {
    out[x] = main_palette[background];
  }
}

void Vic4::draw_raster(std::uint32_t* out) {
  const int top = word(kTopBorder, 0x0F), bottom = word(kBottomBorder, 0x0F), text_y = word(kTextY, 0x0F);
  const std::uint32_t* const colours = palette(registers_[kPaletteSelect] >> 4 & 3);
  const std::uint32_t border = colours[registers_[kBorder]];
  const bool in_text = raster_ >= text_y && raster_ < bottom;
  const bool bitplanes = (registers_[kControlB] & kBitplanes) != 0;
  const bool chary16 = (registers_[kControlD] & 0x10) != 0 && !bitplanes && !effective_v400();
  if (!effective_v400() && (raster_ & 1) != 0 && !chary16) {
    return;  // with 200 lines the second raster of a pair is the first again: `out` still has it
  }
  if (raster_ < top || raster_ >= bottom || (registers_[kControl1] & kDisplayEnable) == 0) {
    if (in_text) {
      count_row();
    }
    std::fill_n(out, kWidth, border);
    return;
  }
  const int left = std::clamp(border_left_, 0, kWidth), right = std::clamp(border_right_, left, kWidth);
  foreground_.fill(0);
  if (in_text && !bitplanes) {
    draw_text(out, true);
  } else if (in_text) {
    draw_bitplanes(out);
  } else {
    std::fill(out + left, out + right, colours[registers_[kBackground0]]);
  }
  std::fill(out, out + left, border);
  std::fill(out + right, out + kWidth, border);
  draw_sprites(out);
}

// The raster where the text begins with the VIC-II's YSCROLL at 3: a sprite at Y 50 has its first line there.
int Vic4::text_top() const {
  const int display_height = rasters() - kFrameMargin;
  return kRasterCorrection + (display_height - kTextHeight) / 2 - 2 * (pal_ ? 0 : kFirstRasterNtsc);
}

// The VIC-III's bitplanes: up to eight bits of colour for a dot, each from a plane of its own. A plane is laid out as
// the VIC-II's bitmap is, eight bytes to a cell; the odd planes are in the bank's second 64K.
void Vic4::draw_bitplanes(std::uint32_t* out) {
  const bool wide = (registers_[kControlB] & kH640) != 0;
  const bool v400 = effective_v400();
  const std::uint32_t* const colours = palette(registers_[kPaletteSelect] >> 4 & 3);
  // with 400 lines the odd rasters take a plane's address from the register's upper half
  const bool upper = v400 && (raster_ & 1) != 0;
  const unsigned address_mask = (wide ? 0x0Cu : 0x0Eu) << (upper ? 4 : 0);
  const unsigned bank = std::min<unsigned>(registers_[kPlaneBank] & 7u, 2u) << 17;
  std::array<std::uint32_t, 8> planes{};
  for (std::size_t plane = 0; plane < planes.size(); ++plane) {
    planes[plane] = bank + ((registers_[kPlaneAddress + plane] & address_mask) << (upper ? 8 : 12)) +
                    ((plane & 1) != 0 ? 0x10000u : 0u);
  }
  const std::uint8_t enabled = registers_[kPlaneEnable], complement = registers_[kPlaneComplement];
  const std::uint32_t step = (static_cast<std::uint32_t>(registers_[kCharXScale]) << 16) / 120u / (wide ? 1u : 2u);
  const int count = columns();
  const int right = border_right_;
  std::uint32_t offset = static_cast<std::uint32_t>(display_row_ * count * 8 + char_row_);
  int x = std::clamp(border_left_, 0, kWidth);
  for (int column = 0; column < count; ++column, offset += 8) {
    std::array<std::uint8_t, 8> bytes{};
    for (std::size_t plane = 0; plane < planes.size(); ++plane) {
      bytes[plane] = memory_.chip[(planes[plane] + offset) & kChipRamMask];
    }
    for (std::uint32_t at = 0; (at >> 16) < 8 && x < right; at += step, ++x) {
      const unsigned bit = 7 - (at >> 16);
      unsigned index = 0;
      for (std::size_t plane = 0; plane < planes.size(); ++plane) {
        index |= (bytes[plane] >> bit & 1u) << plane;
      }
      out[x] = colours[(index & enabled) ^ complement];
      foreground_[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(bytes[2] >> bit & 1u);
    }
  }
  if (!v400 || (raster_ & 1) != 0) {
    count_row();
  }
  for (; x < right; ++x) {
    out[x] = colours[registers_[kBackground0]];
  }
}

// The eight sprites over the raster, the last first so that sprite 0 is on top. A sprite is the VIC-II's 24 by 21
// dots, or 64 wide (SPRX64EN), of any height (SPRHGTEN), of sixteen colours with four bits a dot (SPR16EN), at the
// 640's dots (SPR!H640); its picture is where the pointer says, in 64-byte steps over all the RAM with SPR!PTR16.
void Vic4::draw_sprites(std::uint32_t* out) {
  const std::uint8_t enabled = registers_[kSpriteEnable];
  if (enabled == 0) {
    return;
  }
  constexpr int kFirstX = 31, kVic2Height = 21, kVic2Top = 50;
  sprite_dots_.fill(0);
  const std::uint32_t* const colours = palette(registers_[kPaletteSelect] >> 2 & 3);
  const std::uint8_t mask = colour_mask();
  const bool fine = (registers_[kControlC] & 0x10) != 0;  // SPR!H640
  const bool pointers16 = (registers_[kSpritePointer + 2] & 0x80) != 0;
  const std::uint32_t pointers = static_cast<std::uint32_t>(registers_[kSpritePointer]) |
                                 static_cast<std::uint32_t>(registers_[kSpritePointer + 1]) << 8 |
                                 static_cast<std::uint32_t>(registers_[kSpritePointer + 2] & 0x7F) << 16;
  const std::uint8_t planes_modified =
      static_cast<std::uint8_t>(registers_[kTopBorder + 1] >> 4 | (registers_[kBottomBorder + 1] & 0xF0));
  const int left = border_left_, right = std::min(border_right_, kWidth);
  std::uint8_t sprite_hits = 0, data_hits = 0;
  for (int number = 7; number >= 0; --number) {
    const auto bit = static_cast<std::uint8_t>(1 << number);
    if ((enabled & bit) == 0) {
      continue;
    }
    const auto index = static_cast<std::size_t>(number);
    const bool v400 = (registers_[kSpriteV400] & bit) != 0;
    const bool sixteen = (registers_[kSprite16Colours] & bit) != 0;
    const bool multicolour = (registers_[kSpriteMulticolour] & bit) != 0;
    const bool behind = (registers_[kSpritePriority] & bit) != 0;
    const int height = (registers_[kSpriteTall] & bit) != 0 ? registers_[kSpriteHeight] : kVic2Height;
    const int width_bytes = sixteen || (registers_[kSpriteWide] & bit) != 0 ? 8 : 3;
    const int y = registers_[2 * index + 1] | ((registers_[kSpriteYHigh] & bit) != 0 ? 0x100 : 0) |
                  ((registers_[kSpriteYHigh + 1] & bit) != 0 ? 0x200 : 0);
    const int top = v400 ? y : text_top() + 2 * (y - kVic2Top - registers_[kSpriteYAdjust]);
    int sprite_row = raster_ - top;
    if (sprite_row < 0) {
      continue;
    }
    sprite_row >>= (v400 ? 0 : 1) + ((registers_[kSpriteExpandY] & bit) != 0 ? 1 : 0);
    if (sprite_row >= height) {
      continue;
    }
    const int x_register = registers_[2 * index] | ((registers_[0x10] & bit) != 0 ? 0x100 : 0) |
                           ((registers_[kSpriteXHigh] & bit) != 0 ? 0x200 : 0);
    int x = fine ? x_register + 1 : 2 * x_register + kFirstX;
    const int scale = (fine ? 1 : 2) * ((registers_[kSpriteExpandX] & bit) != 0 ? 2 : 1);
    const std::uint8_t* const chip = memory_.chip;
    std::uint32_t data = 0;
    if (pointers16) {
      const std::uint32_t at = pointers + 2 * static_cast<std::uint32_t>(number);
      data = 64u * (chip[at & kChipRamMask] | static_cast<std::uint32_t>(chip[(at + 1) & kChipRamMask]) << 8);
    } else {
      data = 64u * chip[(pointers + static_cast<std::uint32_t>(number)) & kChipRamMask] | (pointers & 0xC000);
    }
    data += static_cast<std::uint32_t>(width_bytes * sprite_row);
    const bool tiled =
        ((registers_[kTextX + 1] >> 4 | (registers_[kTextY + 1] & 0xF0)) & bit) != 0;  // SPRTILEN
    // one dot of the sprite, `scale` dots of the raster wide; `solid` says whether it can collide
    const auto put = [&](std::uint32_t colour, bool solid) {
      for (int i = 0; i < scale && x < right; ++i, ++x) {
        const auto place = static_cast<std::size_t>(x);
        if (x < left || x < 0 || (behind && foreground_[place] != 0)) {
          continue;
        }
        out[place] = colour;
        if (solid) {
          sprite_dots_[place] |= bit;
          if (sprite_dots_[place] != bit) {
            sprite_hits |= sprite_dots_[place];
          }
          if (foreground_[place] != 0) {
            data_hits |= bit;
          }
        }
      }
    };
    const auto skip = [&] { x += scale; };
    const std::uint8_t own = registers_[kSpriteColour + index] & mask;
    do {
      for (int byte = 0; byte < width_bytes && x < right; ++byte) {
        const std::uint8_t value = chip[(data + static_cast<std::uint32_t>(byte)) & kChipRamMask];
        if (multicolour) {
          const std::array<std::uint8_t, 4> sources{0, static_cast<std::uint8_t>(registers_[kSpriteMulticolour0] & mask),
                                                    own,
                                                    static_cast<std::uint8_t>(registers_[kSpriteMulticolour0 + 1] & mask)};
          for (int shift = 6; shift >= 0; shift -= 2) {
            const int pair = value >> shift & 3;
            for (int half = 0; half < 2; ++half) {
              if (pair != 0) {
                put(colours[sources[static_cast<std::size_t>(pair)]], (pair & 2) != 0);
              } else {
                skip();
              }
            }
          }
        } else if (sixteen) {
          // the sprite's own colour is the one that isn't drawn; the others come from its sixteen of the palette
          const std::uint32_t* const sixteen_colours =
              colours + ((number * 16 + ((planes_modified & bit) != 0 ? 128 : 0)) & 0xF0);
          for (const int nibble : {value >> 4, value & 0x0F}) {
            if (nibble != (own & 0x0F)) {
              put(sixteen_colours[nibble], true);
            } else {
              skip();
            }
          }
        } else {
          for (int dot = 7; dot >= 0; --dot) {
            if ((value >> dot & 1) != 0) {
              put(colours[own], true);
            } else {
              skip();
            }
          }
        }
      }
    } while (tiled && x < right && scale > 0);
  }
  if (sprite_hits != 0) {
    if (sprite_collision_ == 0) {
      interrupts_ |= kSpriteInterrupt;
    }
    sprite_collision_ |= sprite_hits;
  }
  if (data_hits != 0) {
    if (data_collision_ == 0) {
      interrupts_ |= kDataInterrupt;
    }
    data_collision_ |= data_hits;
  }
}

bool Vic4::end_raster() {
  draw_raster(line_.data());
  const int picture_row = raster_ - (pal_ ? kFirstRowPal : kFirstRowNtsc);
  if (picture_row >= 0 && picture_row < rows()) {
    std::copy(line_.begin(), line_.end(), frame_.begin() + static_cast<std::ptrdiff_t>(picture_row) * kWidth);
  }
  bool frame_done = false;
  if (++raster_ >= rasters()) {
    raster_ = 0;
    char_row_ = 0;
    display_row_ = 0;
    if (++blink_frames_ >= kBlinkFrames) {
      blink_frames_ = 0;
      blink_on_ = !blink_on_;
    }
    frame_done = true;
  }
  if (compare_physical_ ? raster_ == compare_ : (raster_ & 1) == 0 && (raster_ >> 1) == compare_) {
    interrupts_ |= kRasterInterrupt;
  }
  return frame_done;
}

void Vic4::sync_state(emu::StateArchive& ar) {
  ar.section("Vic4", 2, [&] {
    ar.sync_array("Registers", std::span(registers_));
    ar.sync_array("Red", std::span(palette_bytes_[0]));
    ar.sync_array("Green", std::span(palette_bytes_[1]));
    ar.sync_array("Blue", std::span(palette_bytes_[2]));
    ar.sync("Personality", personality_);
    ar.sync("Interrupts", interrupts_);
    ar.sync("Sprite collision", sprite_collision_);
    ar.sync("Data collision", data_collision_);
    ar.sync("Screen nibble", screen_nibble_);
    ar.sync("C128 fast", c128_fast_);
    ar.sync("Compare", compare_);
    ar.sync("Compare physical", compare_physical_);
    ar.sync("Bank", bank_);
    ar.sync("Raster", raster_);
    ar.sync("Character row", char_row_);
    ar.sync("Display row", display_row_);
    if (ar.section_version() < 2) {
      int row_count = registers_[kDisplayRows];
      ar.sync("Row count", row_count);
      registers_[kDisplayRows] = static_cast<std::uint8_t>(row_count);
    }
    ar.sync("Blink frames", blink_frames_);
    ar.sync("Blink on", blink_on_);
    ar.sync_array("Line", std::span(line_));
  });
  if (ar.is_reading()) {
    for (int entry = 0; entry < kPaletteEntries; ++entry) {
      rebuild_colour(entry);
    }
    update_side_borders();
  }
}

} // namespace vitrine::devices
