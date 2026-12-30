// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles, Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/devices/video/v9938.cpp (the command engine's timing table and Graphic 7's sprite colours)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/v9938/v9938.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace {

// The palette at reset, as the data book gives it: 0x RGB in octal digits (3 bits each).
constexpr std::array<int, 16> kResetPalette = {0,    0,    0161, 0373, 0117, 0237, 0511, 0267,
                                               0711, 0733, 0661, 0664, 0141, 0625, 0555, 0777};

// The sprites' fixed colours in Graphic 7, where the colour registers aren't used: GRB in 3 bits each (MAME's
// table).
constexpr std::array<int, 16> kGraphic7SpriteGrb = {0,   2, 192, 194, 48, 50, 240, 242,
                                                    482, 7, 448, 455, 56, 63, 504, 511};

// The vertical adjust (R18's top nibble) and horizontal adjust (its bottom nibble): a signed nibble, 7 left or up
// to 8 right or down.
int adjust(int nibble) { return 7 - ((nibble + 7) & 15); }

} // namespace

V9938::V9938(Model model, bool pal, int vram_kb, bool expansion)
    : model_(model), pal_(pal), vram_(vram_kb == 16   ? 0x4000
                                      : vram_kb == 64 ? 0x10000
                                                      : 0x20000),
      expansion_(expansion ? 0x10000 : 0),
      frame_(static_cast<std::size_t>(kWidth) * kMaxLines * 2) {
  power_on();
}

void V9938::power_on(Time frame_start) {
  pos_ = frame_start;
  line_ = 0;
  std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
  std::fill(expansion_.begin(), expansion_.end(), std::uint8_t{0});
  std::fill(frame_.begin(), frame_.end(), 0xFF000000u);
  reset();
}

void V9938::reset() {
  ready_ = pos_;
  regs_.fill(0);
  status_.fill(0);
  status_[0] = 0x1F;                  // (the fifth-sprite number reads 31 with no fifth sprite)
  status_[1] = v9958() ? 0x04 : 0x00; // the ID: 0 the V9938, 2 the V9958 (bits 1-5)
  status_[2] = 0x4C;                  // VR set, the always-one bits 2 and 3
  status_[4] = 0xFE;                  // the unused bits of the collision coordinates and SRCH's result read as ones
  status_[6] = 0xFC;
  status_[9] = 0xFE;
  regs_[9] = pal_ ? 0x02 : 0x00; // NT: the BIOS sets it, but the chip comes up matching the machine
  mouse_x_ = 0;
  mouse_y_ = 0;
  second_ = false;
  palette_second_ = false;
  alternate_ = false;
  address_ = 0;
  blink_ = 0;
  latch_ = 0;
  palette_red_blue_ = 0;
  buffer_ = 0;
  stop_command();
  for (std::size_t i = 0; i < palette_.size(); ++i) {
    const int grb = kResetPalette[i];
    palette_[i] = rgb(grb >> 6, (grb >> 3) & 7, grb & 7);
  }
}

// ---- VRAM as the modes see it ----

int V9938::mode() const {
  return (regs_[0] & 0x0E) | ((regs_[1] & 0x10) != 0 ? kText1 : 0) | ((regs_[1] & 0x08) != 0 ? kMulticolour : 0);
}

std::uint8_t& V9938::bitmap_byte(int mode, int x, int y, bool expansion) {
  const int width = line_width(mode);
  const int address = ((y & 1023) * width + (x & (width - 1))) / pixels_per_byte(mode);
  return expansion ? expansion_at(mode, address) : vram_at(physical(mode, address));
}

int V9938::read_pixel(int mode, int x, int y, bool expansion) {
  return (bitmap_byte(mode, x, y, expansion) >> pixel_shift(mode, x)) & pixel_mask(mode);
}

void V9938::write_pixel(int x, int y, int value) {
  const int mask = pixel_mask(command_mode_);
  const bool expansion = uses_expansion(kDestExpansion);
  const int old = read_pixel(command_mode_, x, y, expansion);
  value &= mask;
  // the T versions of the operations (bit 3) leave a pixel alone when the source is 0
  if ((logical_op_ & 0x08) != 0 && value == 0) {
    return;
  }
  switch (logical_op_ & 7) {
  case 0: // IMP
    break;
  case 1: // AND
    value &= old;
    break;
  case 2: // OR
    value |= old;
    break;
  case 3: // EOR
    value ^= old;
    break;
  case 4: // NOT
    value ^= mask;
    break;
  default: // (5-7: no operation)
    return;
  }
  bitmap_byte(command_mode_, x, y, expansion) ^=
      static_cast<std::uint8_t>((old ^ value) << pixel_shift(command_mode_, x));
}

// ---- the registers ----

int V9938::register_pair(int r) const {
  // the X pairs (R32, R36, R40) are 9 bits; the Y pairs (R34, R38, R42) 10
  const int high_mask = (r & 2) != 0 ? 3 : 1;
  return regs_[static_cast<std::size_t>(r)] + 256 * (regs_[static_cast<std::size_t>(r + 1)] & high_mask);
}

void V9938::set_register_pair(int r, int value) {
  const int high_mask = (r & 2) != 0 ? 3 : 1;
  regs_[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>(value);
  regs_[static_cast<std::size_t>(r + 1)] = static_cast<std::uint8_t>((value >> 8) & high_mask);
}

void V9938::set_register(int r, std::uint8_t value) {
  // R25-R27 are the V9958's alone; past R46 there is nothing
  if (r > 46 || (!v9958() && r >= 25 && r <= 27)) {
    return;
  }
  regs_[static_cast<std::size_t>(r)] = value;
  switch (r) {
  case 13: // the blink periods: the alternate phase starts when its period is set
    alternate_ = (value >> 4) != 0;
    blink_ = 10 * (value >> 4);
    break;
  case 16: // the palette pointer: the pair starts again
    palette_second_ = false;
    break;
  case 44: // the colour register: the CPU's byte for LMMC/HMMC taken
    status_[7] = value;
    status_[2] &= 0x7F;
    break;
  case 46: // the command register
    start_command();
    break;
  default:
    break;
  }
}

// ---- the command engine ----

void V9938::stop_command() {
  command_ = kStop;
  status_[2] &= 0x7E; // TR and CE clear
}

// R46 starts a command. POINT and PSET finish at once; the others go on in the background (step_command, at
// the cost the timing table gives) until done.
void V9938::start_command() {
  stop_command();
  command_mode_ = mode();
  if (!is_command_mode(command_mode_)) {
    if ((regs_[25] & 0x40) == 0) {
      return;
    }
    command_mode_ = kGraphic7; // the V9958's CMD: outside the bitmap modes, Graphic 7's coordinates
  }
  command_ = regs_[46] >> 4;
  logical_op_ = regs_[46] & 0x0F;
  source_x_ = register_pair(32);
  source_y_ = register_pair(34);
  dest_x_ = register_pair(36);
  dest_y_ = register_pair(38);
  size_x_ = register_pair(40);
  size_y_ = register_pair(42);
  step_x_ = (regs_[45] & 0x04) != 0 ? -1 : 1; // DIX
  step_y_ = (regs_[45] & 0x08) != 0 ? -1 : 1; // DIY
  count_ = 0;
  credit_ = 0;
  line_error_ = (size_x_ - 1) / 2;
  if (command_ == kPoint) {
    status_[7] = regs_[44] =
        static_cast<std::uint8_t>(read_pixel(command_mode_, source_x_, source_y_, uses_expansion(kSourceExpansion)));
  }
  if (command_ == kPset) {
    write_pixel(dest_x_, dest_y_, regs_[44]);
  }
  if (command_ < kSrch) {
    stop_command();
    return;
  }
  if (command_ >= kHmmv) {
    // the high-speed commands move whole bytes: X in bytes, aligned to one
    const int per_byte = pixels_per_byte(command_mode_);
    step_x_ *= per_byte;
    size_x_ /= per_byte;
    source_x_ &= ~(per_byte - 1);
    dest_x_ &= ~(per_byte - 1);
  }
  if (command_ != kLine) {
    // a size of 0 is the most there can be (YMMM always runs to the edge)
    if (size_x_ == 0 || command_ == kYmmm) {
      size_x_ = 512;
    }
    if (size_y_ == 0) {
      size_y_ = 1024;
    }
  }
  status_[2] |= 0x01; // CE
}

int V9938::command_cost() const {
  // Dots x 342 / 13662 per pixel or byte, by command (the row) and by the display (BL, R1 bit 6), sprites (SPD,
  // R8 bit 1) and lines (LN, R9 bit 1) settings (the column). From MAME's v9938.cpp.
  static constexpr int kCosts[7][8] = {
      {818, 1025, 818, 830, 696, 854, 696, 684},    {1063, 1259, 1063, 1161, 904, 1026, 904, 953},
      {439, 549, 439, 531, 366, 439, 366, 427},     {873, 1135, 873, 1056, 732, 909, 732, 854},
      {586, 952, 586, 610, 488, 720, 488, 500},     {818, 1111, 818, 854, 684, 879, 684, 708},
      {1160, 1599, 1160, 1172, 964, 1257, 964, 977}};
  // the row each command (SRCH to HMMC) uses
  static constexpr int kRow[10] = {0, 1, 3, 6, 3, 3, 2, 5, 4, 2};
  const int column = ((regs_[1] >> 6) & 1) | (regs_[8] & 2) | ((regs_[9] & 2) << 1);
  return kCosts[kRow[command_ - kSrch]][column];
}

// One pixel, or one byte for the high-speed commands. A CPU-fed command sets TR and waits for the CPU (R44
// written for LMMC/HMMC, S7 read for LMCM) before the next.
void V9938::step_command() {
  const int width = line_width(command_mode_);
  auto outside = [width](int x) { return x < 0 || x >= width; };
  int source_x = source_x_ + step_x_ * count_;
  const int dest_x = dest_x_ + step_x_ * count_;
  const bool from_expansion = uses_expansion(kSourceExpansion), to_expansion = uses_expansion(kDestExpansion);

  if (command_ == kSrch) {
    // along the row for the colour in R44 (EQ, R45 bit 1: or for any other) until found or the edge; its memory is
    // the one MXD names (as MAME has it)
    const int colour = read_pixel(command_mode_, source_x, source_y_, to_expansion);
    const bool found = (colour == (regs_[44] & pixel_mask(command_mode_))) != ((regs_[45] & 0x02) != 0);
    if (found || outside(source_x + step_x_)) {
      if (!found) {
        source_x += step_x_;
      }
      status_[2] = static_cast<std::uint8_t>((status_[2] & ~0x10) | (found ? 0x10 : 0)); // BD: found
      status_[8] = static_cast<std::uint8_t>(source_x);
      status_[9] = static_cast<std::uint8_t>(0xFE | ((source_x >> 8) & 1));
      stop_command();
    } else {
      ++count_;
    }
    return;
  }

  if (command_ == kLine) {
    // NX along the major axis (MAJ, R45 bit 0: Y), NY the minor
    write_pixel(dest_x_, dest_y_, regs_[44]);
    const bool y_major = (regs_[45] & 0x01) != 0;
    if (y_major) {
      dest_y_ += step_y_;
    } else {
      dest_x_ += step_x_;
    }
    line_error_ -= size_y_;
    if (line_error_ < 0) {
      line_error_ += size_x_;
      if (y_major) {
        dest_x_ += step_x_;
      } else {
        dest_y_ += step_y_;
      }
    }
    if (++count_ > size_x_ || outside(dest_x_)) {
      set_register_pair(38, dest_y_);
      stop_command();
    }
    return;
  }

  const bool reads_source = command_ == kLmmm || command_ == kLmcm || command_ == kHmmm || command_ == kYmmm;
  const bool cpu_fed = command_ == kLmcm || command_ == kLmmc || command_ == kHmmc;
  switch (command_) {
  case kLmmv:
  case kLmmc:
    write_pixel(dest_x, dest_y_, regs_[44]);
    break;
  case kLmmm:
    write_pixel(dest_x, dest_y_, read_pixel(command_mode_, source_x, source_y_, from_expansion));
    break;
  case kLmcm:
    status_[7] = regs_[44] =
        static_cast<std::uint8_t>(read_pixel(command_mode_, source_x, source_y_, from_expansion));
    break;
  case kHmmv:
  case kHmmc:
    bitmap_byte(command_mode_, dest_x, dest_y_, to_expansion) = regs_[44];
    break;
  case kHmmm:
    bitmap_byte(command_mode_, dest_x, dest_y_, to_expansion) =
        bitmap_byte(command_mode_, source_x, source_y_, from_expansion);
    break;
  case kYmmm: // copies within the destination's column, and its memory
    bitmap_byte(command_mode_, dest_x, dest_y_, to_expansion) =
        bitmap_byte(command_mode_, dest_x, source_y_, to_expansion);
    break;
  default:
    break;
  }

  // the end of a row: NX done, or the edge
  const bool writes = command_ != kLmcm;
  if (++count_ >= size_x_ || (writes && outside(dest_x + step_x_)) ||
      (reads_source && command_ != kYmmm && outside(source_x + step_x_))) {
    count_ = 0;
    if (reads_source) {
      source_y_ += step_y_;
    }
    if (writes) {
      dest_y_ += step_y_;
    }
    // the end of the command: NY rows, or past the top; the registers left where it stopped
    if (--size_y_ == 0 || (reads_source && source_y_ < 0) || (writes && dest_y_ < 0)) {
      if (reads_source) {
        set_register_pair(34, source_y_);
      }
      if (writes) {
        set_register_pair(38, dest_y_);
      }
      set_register_pair(42, size_y_);
      stop_command();
    }
  }
  if (cpu_fed) {
    status_[2] |= 0x80; // TR: waiting for the CPU
  }
}

// ---- the picture ----

V9938::Pixel V9938::rgb(int red, int green, int blue, int max) {
  auto channel = [max](int level) { return static_cast<Pixel>(std::clamp(level, 0, max) * 255 / max); };
  return 0xFF000000u | (channel(red) << 16) | (channel(green) << 8) | channel(blue);
}

// Graphic 7's byte is the colour itself: GGGRRRBB.
V9938::Pixel V9938::graphic7_colour(int value) { return rgb((value >> 2) & 7, value >> 5, (value & 3) * 7 / 3); }

// A colour register, colour 0 being the backdrop unless TP (R8 bit 5) makes it a colour of its own.
V9938::Pixel V9938::palette_colour(int index) const {
  return palette_[index != 0 || (regs_[8] & 0x20) != 0 ? index : regs_[7] & 15];
}

V9938::Pixel V9938::bitmap_pixel(int mode, int x, int y) {
  const int value = read_pixel(mode, x, y);
  if (value == 0 && (regs_[8] & 0x20) == 0) {
    if (mode == kGraphic5) {
      // Graphic 5's backdrop: R7's two 2-bit colours, alternating
      return palette_[(regs_[7] >> ((x & 1) != 0 ? 0 : 2)) & 3];
    }
    if (mode == kGraphic7 && (regs_[25] & 0x08) == 0) {
      return graphic7_colour(regs_[7]);
    }
  }
  if (mode != kGraphic7) {
    return palette_colour(value);
  }
  // Graphic 7, unless the V9958's YJK (R25 bit 3) is on
  if ((regs_[25] & 0x08) == 0) {
    return graphic7_colour(value);
  }
  // YAE (R25 bit 4): a pixel with A set is a colour register (its top four bits)
  if ((regs_[25] & 0x10) != 0 && (value & 0x08) != 0) {
    return palette_[value >> 4];
  }
  // YJK: four pixels share J and K, each 6 bits signed, spread over their low three bits; Y is each one's top
  // five
  auto chroma = [&](int first) {
    const int raw = (read_pixel(mode, first, y) & 7) + 8 * (read_pixel(mode, first + 1, y) & 7);
    return (raw ^ 32) - 32;
  };
  const int k = chroma(x & ~3);
  const int j = chroma((x & ~3) + 2);
  const int luma = value >> 3;
  return rgb(luma + j, luma + k, (5 * luma - 2 * j - k) / 4, 31);
}

// The colour (0-15) of pixel (x, y) in a pattern mode: Graphic 1-3, multicolour and the text modes.
int V9938::pattern_colour(int mode, int x, int y) {
  int names = (regs_[2] & 0x7F) * 1024;
  int patterns = (regs_[4] & 0x3F) * 2048;
  const int colours = (regs_[10] & 7) * 16384 + regs_[3] * 64;

  if (mode == kText1 || mode == kText2) {
    // 40 or 80 columns of 6-pixel characters, with 8 (or 16) border dots of the backdrop either side
    const bool wide = mode == kText2;
    const int columns = wide ? 80 : 40;
    x -= wide ? 16 : 8;
    if (x < 0 || x >= 6 * columns) {
      return regs_[7] & 15;
    }
    const int index = y / 8 * columns + x / 6;
    const int character = vram_at((wide ? names & ~4095 : names) + index);
    int ink = regs_[7];
    // Text 2's blink: a character whose bit is set in the colour table shows R12's colours in the alternate phase
    if (wide && alternate_ && (vram_at((colours & ~511) + index / 8) & (0x80 >> (index & 7))) != 0) {
      ink = regs_[12];
    }
    return (vram_at(patterns + 8 * character + (y & 7)) & (0x80 >> (x % 6))) != 0 ? ink >> 4 : ink & 15;
  }

  // the V9958's wide horizontal scroll (SP2, R25 bit 0) in Graphic 3: two name tables side by side
  if ((regs_[25] & 0x01) != 0 && mode == kGraphic3) {
    names = (names & ~32768) | ((x & 256) << 7);
  }
  x &= 255;
  const int character = vram_at(names + (y / 8) * 32 + x / 8);
  if (mode == kMulticolour) {
    return (vram_at(patterns + character * 8 + ((y >> 2) & 7)) >> ((x & 4) != 0 ? 0 : 4)) & 15;
  }
  int offset = character * 8 + (y & 7);
  int ink = 0;
  if (mode == kGraphic2 || mode == kGraphic3) {
    // a table a third of the screen, the tables' low address bits masking which third is used
    offset += (y & 192) * 32;
    ink = vram_at((colours & ~8191) + (offset & ((regs_[3] & 0x7F) * 64 + 63)));
    patterns = (patterns & ~8191) + (offset & ((regs_[4] & 3) * 2048 + 2047));
  } else {
    ink = vram_at(colours + character / 8);
    patterns += offset;
  }
  return (vram_at(patterns) & (0x80 >> (x & 7))) != 0 ? ink >> 4 : ink & 15;
}

// The sprites on display line y, drawn over `line` (512 output pixels, two a sprite pixel). Sprite mode 1 in
// Graphic 1, 2 and multicolour (4 a line, one colour a sprite); sprite mode 2 from Graphic 3 up (8 a line, a
// colour a row, the CC bit OR-ing a sprite onto the one before it, IC leaving it out of collisions).
void V9938::draw_sprites(int mode, int y, Pixel* line) {
  const bool mode2 = mode >= kGraphic3;
  const int attributes = (regs_[11] & 3) * 32768 + (regs_[5] & (mode2 ? 0xFC : 0xFF)) * 128;
  auto fetch = [&](int address) { return vram_at(physical(mode, address)); };
  const int size = (regs_[1] & 0x02) != 0 ? 16 : 8;
  const int magnify = 1 + (regs_[1] & 0x01);
  int on_line = 0;
  std::array<std::uint8_t, 256> ink{};   // the colour each pixel has (CC sprites OR-ed in)
  std::array<std::uint8_t, 256> solid{}; // a pixel some colliding sprite has set
  std::array<std::uint8_t, 256> owner{}; // which group (sprite + 1, with its CC followers) owns the pixel
  int group = 0;
  for (int i = 0; i < 32; ++i) {
    const int entry = attributes + 4 * i;
    const int top = fetch(entry);
    // Y 208 (216 in mode 2) ends the list
    if (top == (mode2 ? 216 : 208)) {
      break;
    }
    const int row = ((y - top - 1) & 255) / magnify;
    if (row >= size) {
      continue;
    }
    if (++on_line > (mode2 ? 8 : 4)) {
      // the fifth (ninth) sprite flag and its number, once a frame
      if ((status_[0] & 0x40) == 0) {
        status_[0] = static_cast<std::uint8_t>((status_[0] & 0xA0) | 0x40 | i);
      }
      break;
    }
    // mode 2's colour table sits 512 bytes below the attributes, 16 bytes (a row each) a sprite
    const int colour_index = i & (((regs_[5] & 3) << 3) | 7);
    const int colour = fetch(mode2 ? (attributes & ~1023) + 16 * colour_index + row : entry + 3);
    const int left = fetch(entry + 1) - ((colour & 0x80) != 0 ? 32 : 0); // EC: 32 dots left
    const int pattern = fetch(entry + 2) & (size == 16 ? 0xFC : 0xFF);
    const bool or_with_previous = mode2 && (colour & 0x40) != 0; // CC
    if (!or_with_previous) {
      group = i + 1;
    }
    if (group == 0) {
      continue; // (a CC sprite with nothing before it)
    }
    for (int dot = 0; dot < size * magnify; ++dot) {
      const int x = left + dot;
      const int column = dot / magnify;
      if (x < 0 || x >= 256 ||
          (fetch((regs_[6] & 0x3F) * 2048 + pattern * 8 + row + (column / 8) * 16) & (0x80 >> (column & 7))) == 0) {
        continue;
      }
      // a collision: two colliding sprites' pixels at one place (not CC, not IC in mode 2); its place in S3-S6
      if (!or_with_previous && (!mode2 || (colour & 0x20) == 0)) {
        if (solid[x] != 0 && (status_[0] & 0x20) == 0) {
          status_[0] |= 0x20;
          status_[3] = static_cast<std::uint8_t>(x + 12);
          status_[4] = static_cast<std::uint8_t>(0xFE | ((x + 12) >> 8));
          status_[5] = static_cast<std::uint8_t>(y + 8);
          status_[6] = static_cast<std::uint8_t>(0xFC | ((y + 8) >> 8));
        }
        solid[x] = 1;
      }
      // the first sprite with a colour (or any, with TP) owns the pixel; its CC followers OR into it
      if (owner[x] == 0 && ((colour & 15) != 0 || (regs_[8] & 0x20) != 0)) {
        owner[x] = static_cast<std::uint8_t>(group);
      }
      if (owner[x] == group) {
        ink[x] |= static_cast<std::uint8_t>(colour & 15);
      }
    }
  }
  for (int x = 0; x < 256; ++x) {
    if (owner[x] == 0) {
      continue;
    }
    if (mode == kGraphic7) {
      const int grb = kGraphic7SpriteGrb[ink[x]];
      line[2 * x] = line[2 * x + 1] = rgb((grb >> 3) & 7, grb >> 6, grb & 7);
      continue;
    }
    // Graphic 5's two output pixels take a sprite colour's two halves
    line[2 * x] = palette_[mode == kGraphic5 ? ink[x] >> 2 : ink[x]];
    line[2 * x + 1] = palette_[mode == kGraphic5 ? ink[x] & 3 : ink[x]];
  }
}

// The end of a line: its flags, and the line drawn.
void V9938::end_line() {
  const int height = (regs_[9] & 0x80) != 0 ? 212 : 192; // LN
  const int row = line_ - (visible_lines() / 2 - height / 2 + adjust(regs_[18] >> 4));
  if (row == 0) {
    status_[2] &= 0xBF; // VR: the display starts
  }
  if (row == height) {
    status_[0] |= 0x80; // F: the frame flag
    status_[2] |= 0x40; // VR
  }
  // the line interrupt (FH) at the line R19 names, counted with the vertical scroll (R23). The
  // count goes on below the picture, through the border and into the retrace.
  constexpr int kLastRow = 255;
  if (row >= 0 && row <= kLastRow && static_cast<std::uint8_t>(row + regs_[23]) == regs_[19]) {
    status_[1] |= 0x01;
  } else if ((regs_[0] & 0x10) == 0) {
    status_[1] &= 0xFE;
  }
  if (line_ >= visible_lines()) {
    return;
  }

  const int mode = this->mode();
  Pixel* out = frame_.data() + static_cast<std::size_t>(line_) * 2 * kWidth;
  const Pixel backdrop = mode == kGraphic7 ? graphic7_colour(regs_[7]) : palette_[regs_[7] & 15];
  const bool interlace = (regs_[9] & 0x08) != 0; // IL
  if (interlace && (status_[2] & 0x02) != 0) {
    out += kWidth; // the odd field's row
  }
  std::fill_n(out, kWidth, backdrop);
  if (mode == kGraphic5) {
    for (int x = 0; x < kWidth; ++x) {
      out[x] = palette_[(regs_[7] >> ((x & 1) != 0 ? 0 : 2)) & 3];
    }
  }
  if (row >= 0 && row < height && (regs_[1] & 0x40) != 0) { // BL: the display on
    std::array<Pixel, 512> active{};
    const int y = (row + regs_[23]) & 255;
    const bool bitmap = is_bitmap(mode);
    // the page shown (R2), the other one in the blink's alternate phase or the odd field of EO
    const int page_step = is_interleaved(mode) ? 2 : 1;
    int page = is_interleaved(mode) ? ((regs_[2] >> 4) & 2) : ((regs_[2] >> 5) & 3);
    if (((regs_[9] & 0x04) != 0 && (status_[2] & 0x02) == 0) || alternate_) {
      page &= ~page_step;
    }
    const int scale = (line_width(mode) == 512 || mode == kText2) ? 1 : 2;
    // the V9958's horizontal scroll (R26, R27); none in the text modes
    const int scroll = is_text(mode) ? 0 : ((regs_[26] & 0x3F) * 8 - (regs_[27] & 7));
    for (int i = 0; i < 512; i += scale) {
      const int x = (i + 2 * scroll) & 1023;
      int shown = page;
      if ((regs_[25] & 0x01) != 0) { // SP2: two pages side by side
        shown = (shown & ~page_step) | ((x >> 9) * page_step);
      }
      const int bitmap_y = (y & (((regs_[2] & 0x1F) << 3) | 7)) + shown * (is_interleaved(mode) ? 128 : 256);
      const Pixel pixel =
          bitmap ? bitmap_pixel(mode, (x & 511) / scale, bitmap_y) : palette_colour(pattern_colour(mode, x / scale, y));
      active[static_cast<std::size_t>(i)] = pixel;
      if (scale == 2) {
        active[static_cast<std::size_t>(i + 1)] = pixel;
      }
    }
    if (!is_text(mode) && (regs_[8] & 0x02) == 0) { // SPD: sprites on
      draw_sprites(mode, y, active.data());
    }
    if ((regs_[25] & 0x02) != 0) { // MSK: the left 8 dots masked
      std::fill_n(active.begin(), 16, backdrop);
    }
    std::copy(active.begin(), active.end(), out + 26 + 2 * adjust(regs_[18]));
  }
  if (!interlace) {
    std::copy_n(out, kWidth, out + kWidth);
  }
}

// ---- time ----

void V9938::run_to(Time t) {
  while (pos_ < t) {
    const Time boundary = next_event();
    const Time end = std::min(t, boundary);
    if (command_ != kStop && (status_[2] & 0x80) == 0) {
      // a dot is worth 13662 units of credit, a step 342 x its cost
      credit_ += static_cast<int>(end - pos_) * 13662;
      while (command_ != kStop && (status_[2] & 0x80) == 0 && credit_ >= 342 * command_cost()) {
        credit_ -= 342 * command_cost();
        step_command();
      }
      if ((status_[2] & 0x80) != 0) {
        credit_ = 0; // (waiting for the CPU: nothing carried over)
      }
    }
    pos_ = end;
    if (pos_ != boundary) {
      continue;
    }
    end_line();
    if (++line_ < lines()) {
      continue;
    }
    // a new frame: the field flips (EO, S2 bit 1) and the blink counts down
    line_ = 0;
    status_[2] ^= 0x02;
    if (--blink_ <= 0) {
      alternate_ = !alternate_;
      if ((regs_[13] >> 4) == 0) {
        alternate_ = false; // no on time: never the alternate phase
      } else if ((regs_[13] & 15) == 0) {
        alternate_ = true; // no off time: always it
      }
      blink_ = 10 * (alternate_ ? regs_[13] >> 4 : regs_[13] & 15);
    }
  }
}

// ---- the ports ----

std::uint8_t& V9938::port_access() {
  // the V9958's WTE: the next access waits until this one's VRAM slot (an estimate: 24 dots in the active
  // display, 8 in the blanking)
  ready_ = pos_ + ((regs_[1] & 0x40) != 0 && (status_[2] & 0x40) == 0 ? 24 : 8);
  const int address = address_ + ((regs_[14] & 7) << 14);
  address_ = (address_ + 1) & 0x3FFF;
  // R14 counts on in the modes with more than 16K (any but Graphic 1, 2, multicolour and Text 1)
  if (address_ == 0 && (regs_[0] & 0x0C) != 0) {
    regs_[14] = static_cast<std::uint8_t>((regs_[14] + 1) & 7);
  }
  return uses_expansion(kPortExpansion) ? expansion_at(mode(), address) : vram_at(physical(mode(), address));
}

void V9938::write_control(std::uint8_t value, Time t) {
  run_to(t);
  second_ = !second_;
  if (second_) {
    latch_ = value;
    return;
  }
  if ((value & 0x80) != 0) {
    // a register write (bit 6 must be clear)
    if ((value & 0x40) == 0) {
      set_register(value & 0x3F, latch_);
    }
  } else {
    // the VRAM address; a read address (bit 6 clear) reads ahead
    address_ = (value & 0x3F) * 256 + latch_;
    if ((value & 0x40) == 0) {
      buffer_ = port_access();
    }
  }
}

void V9938::write_data(std::uint8_t value, Time t) {
  run_to(t);
  second_ = false;
  port_access() = buffer_ = value;
}

std::uint8_t V9938::read_data(Time t) {
  run_to(t);
  second_ = false;
  const std::uint8_t result = buffer_;
  buffer_ = port_access();
  return result;
}

void V9938::write_palette(std::uint8_t value, Time t) {
  run_to(t);
  palette_second_ = !palette_second_;
  if (palette_second_) {
    palette_red_blue_ = value; // 0RRR0BBB
    return;
  }
  palette_[regs_[16] & 15] = rgb((palette_red_blue_ >> 4) & 7, value & 7, palette_red_blue_ & 7);
  regs_[16] = static_cast<std::uint8_t>((regs_[16] + 1) & 15);
}

void V9938::write_indirect(std::uint8_t value, Time t) {
  run_to(t);
  const int r = regs_[17] & 0x3F;
  if (r != 17) { // (R17 can't be written through itself)
    set_register(r, value);
  }
  if ((regs_[17] & 0x80) == 0) { // AII clear: the pointer counts on
    regs_[17] = static_cast<std::uint8_t>((r + 1) & 0x3F);
  }
}

void V9938::move_mouse(int dx, int dy) {
  constexpr int kMost = 127;
  if (mouse_mode()) {
    mouse_x_ = std::clamp(mouse_x_ + dx, -kMost, kMost);
    mouse_y_ = std::clamp(mouse_y_ + dy, -kMost, kMost);
  }
}

void V9938::set_mouse_switches(bool first, bool second) {
  mouse_switches_ = static_cast<std::uint8_t>((first ? 0x40 : 0) | (second ? 0x80 : 0));
}

std::uint8_t V9938::read_status(Time t) {
  run_to(t);
  second_ = false;
  const int r = regs_[15] & 15;
  std::uint8_t result = status_[static_cast<std::size_t>(r)];
  switch (r) {
  case 0: // F, 5S and C clear when read
    status_[0] &= 0x1F;
    break;
  case 1: // FH too
    status_[1] &= 0xFE;
    if (mouse_mode()) {
      result |= mouse_switches_;
    }
    break;
  case 2: // HR: the horizontal blanking
    if (pos_ % kLineDots >= 256) {
      result |= 0x20;
    }
    break;
  case 3:
    if (mouse_mode()) {
      return static_cast<std::uint8_t>(std::exchange(mouse_x_, 0));
    }
    break;
  case 5: // reading S5 clears the collision coordinates
    if (mouse_mode()) {
      return static_cast<std::uint8_t>(std::exchange(mouse_y_, 0));
    }
    status_[3] = 0;
    status_[5] = 0;
    status_[4] = 0xFE;
    status_[6] = 0xFC;
    break;
  case 7: // LMCM's byte taken
    status_[2] &= 0x7F;
    break;
  default:
    break;
  }
  return r > 9 ? 0xFF : result;
}

void V9938::sync_state(emu::StateArchive& ar) {
  ar.section("v9938", 2, [&] {
    ar.sync_array("vram", std::span(vram_));
    if (!expansion_.empty()) {
      ar.sync_array("expansion", std::span(expansion_));
    }
    ar.sync_array("frame", std::span(frame_));
    ar.sync_array("regs", std::span(regs_));
    ar.sync_array("status", std::span(status_));
    ar.sync_array("palette", std::span(palette_));
    ar.sync("address", address_);
    ar.sync("latch", latch_);
    ar.sync("second", second_);
    ar.sync("buffer", buffer_);
    ar.sync("palette_red_blue", palette_red_blue_);
    ar.sync("palette_second", palette_second_);
    ar.sync("pos", pos_);
    ar.sync("ready", ready_);
    ar.sync("line", line_);
    ar.sync("blink", blink_);
    ar.sync("alternate", alternate_);
    ar.sync("command", command_);
    ar.sync("logical_op", logical_op_);
    ar.sync("source_x", source_x_);
    ar.sync("source_y", source_y_);
    ar.sync("dest_x", dest_x_);
    ar.sync("dest_y", dest_y_);
    ar.sync("size_x", size_x_);
    ar.sync("size_y", size_y_);
    ar.sync("step_x", step_x_);
    ar.sync("step_y", step_y_);
    ar.sync("count", count_);
    ar.sync("line_error", line_error_);
    ar.sync("credit", credit_);
    ar.sync("command_mode", command_mode_);
    if (ar.section_version() >= 2) {
      ar.sync("mouse_x", mouse_x_);
      ar.sync("mouse_y", mouse_y_);
      ar.sync("mouse_switches", mouse_switches_);
    }
    if (ar.is_reading() && (line_ < 0 || line_ >= lines() || pos_ < 0 || command_ < kStop || command_ > kHmmc ||
                            (command_ != kStop && command_ < kSrch))) {
      throw emu::StateError("V9938: the raster or the command in the state is out of range");
    }
  });
}

} // namespace vitrine::devices
