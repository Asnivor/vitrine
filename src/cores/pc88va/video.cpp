// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc88va_v.cpp (the registers, the screen tables and the processors' commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/video.h"

#include <algorithm>

namespace vitrine::cores::pc88va {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kGraphicsMask = 0x3FFFF;

// The dot clocks. The 24.8 kHz one is the PC-9801's.
constexpr std::int64_t kFastDotHz = 21'052'600;
constexpr std::int64_t kSlowDotHz = 14'318'180;

// The registers, by their ports.
constexpr int kScreenControl = 0x100;
constexpr int kGraphicsControl = 0x102;
constexpr int kPalettePriorities = 0x106;
constexpr int kDirectPriorities = 0x108;
constexpr int kMaskMode = 0x10A;
constexpr int kColourMode = 0x10C;
constexpr int kBackdrop = 0x10E;
constexpr int kPlaneMask = 0x110;
constexpr int kColourCode = 0x111;
constexpr int kGraphicsTransparent = 0x124;
constexpr int kTextTransparent = 0x12E;
constexpr int kMaskLeft = 0x130;
constexpr int kMaskRight = 0x132;
constexpr int kMaskTop = 0x134;
constexpr int kMaskBottom = 0x136;
constexpr int kTextControl = 0x148;
constexpr int kStrips = 0x200;
constexpr int kStripBytes = 0x20;
constexpr int kPalette = 0x300;
constexpr std::size_t kBackdropColour = 32;

// Port 100.
constexpr int kGraphicsOn = 0x8000;
constexpr int kTwoScreens = 0x0800;
constexpr int kSinglePlane = 0x0400;
constexpr int kInterlace = 0x0080;

// The display processor's commands.
enum Command {
  kSync = 0x10,
  kDisplayOn = 0x12,
  kDisplayOff = 0x13,
  kDefineDisplay = 0x14,
  kDefineCursor = 0x15,
  kSpriteWrite = 0x84,
  kSpriteSwitch = 0x85,
  kSpritesOn = 0x82,
  kSpritesOff = 0x83,
};

constexpr int kSpriteBytes = 8;
constexpr int kSpriteTableBytes = 0x100;
constexpr int kSpriteShown = 0x0200;

int parameters_of(int command) {
  switch (command) {
  case kSync:
    return 14;
  case kDisplayOn:
  case kSpritesOn:
    return 3;
  case kDefineDisplay:
    return 6;
  case kDefineCursor:
  case kSpriteSwitch:
    return 1;
  default: // the cursor's place, the 3301's emulation and the light pen's have no effect here
    return 0;
  }
}

constexpr bool bit(int value, int number) { return (value >> number & 1) != 0; }

std::uint32_t rgb(int red, int green, int blue) {
  return kBlack | static_cast<std::uint32_t>(red << 16 | green << 8 | blue);
}

// Six bits of green, five of red and five of blue.
std::uint32_t colour_of(int value) {
  const int green = value >> 10 & 63;
  const int red = value >> 5 & 31;
  const int blue = value & 31;
  return rgb(red << 3 | red >> 2, green << 2 | green >> 4, blue << 3 | blue >> 2);
}

// Three bits of green, three of red and two of blue.
std::uint32_t colour_of_byte(int value) {
  const int green = value >> 5 & 7;
  const int red = value >> 2 & 7;
  return rgb(red << 5 | red << 2 | red >> 1, green << 5 | green << 2 | green >> 1, (value & 3) * 0x55);
}

} // namespace

Video::Video(std::span<std::uint8_t> text, std::span<const std::uint8_t> graphics, std::span<const std::uint8_t> font,
             std::span<const std::uint8_t> user_characters)
    : text_(text), graphics_(graphics), font_(font), user_characters_(user_characters) {}

void Video::reset(std::int64_t time, bool high_scan) {
  registers_.fill(0);
  registers_[kTextTransparent - kScreenControl] = 1;
  strip_registers_.fill(0);
  // The PC-8801's eight colours, bright and then half as bright.
  static constexpr std::array<int, 16> kColours{0x0000, 0x001F, 0x03E0, 0x03FF, 0xFC00, 0xFC1F, 0xFFE0, 0xFFFF,
                                                0x7DEF, 0x0015, 0x02A0, 0x02B5, 0xAC00, 0xAC15, 0xAEA0, 0xAEB5};
  for (int number = 0; number < 32; ++number) {
    const int value = kColours[static_cast<std::size_t>(number & 15)];
    palette_[static_cast<std::size_t>(number * 2)] = static_cast<std::uint8_t>(value);
    palette_[static_cast<std::size_t>(number * 2 + 1)] = static_cast<std::uint8_t>(value >> 8);
    set_colour(number);
  }
  colours_[kBackdropColour] = kBlack;
  text_control_ = 0;
  command_ = 0;
  parameter_count_ = 0;
  parameters_.fill(0);
  // What the BIOS asks for on each of the two monitors.
  static constexpr std::array<std::uint8_t, 14> kHigh{0x01, 0x57, 0x10, 0x00, 0x9F, 0x00, 0x10,
                                                      0x0F, 0x19, 0x00, 0x90, 0x40, 0x07, 0x08};
  static constexpr std::array<std::uint8_t, 14> kLow{0xC1, 0x57, 0x1C, 0x00, 0x9F, 0x00, 0x10,
                                                     0x0F, 0x25, 0x00, 0xC8, 0x00, 0x0F, 0x08};
  sync_ = high_scan ? kHigh : kLow;
  display_on_ = false;
  sprites_on_ = false;
  sprites_doubled_ = false;
  table_ = 0;
  attributes_ = 0;
  row_height_ = 16;
  middle_line_ = 0;
  blink_ = 0x100;
  sprite_table_ = 0;
  cursor_ = 0;
  cursor_blinks_ = false;
  sprite_address_next_ = false;
  sprite_address_ = 0;
  character_.fill(0);
  retrace_ = false;
  apply_sync();
  line_ = lines_ - 1;
  next_line_ = time;
}

// ---- the beam ----

// The SYNC command's 14 bytes: the raster mode, the clock, then the widths and heights of the borders, the blanks and
// the syncs, the widths in steps of four dots less one.
void Video::apply_sync() {
  const auto part = [&](std::size_t index) { return sync_[index] & 0x3F; };
  const int across = (part(2) + part(3) + part(5) + part(6) + part(7) + 5 + sync_[4] + 1) * 4;
  const int shown = sync_[10] | (sync_[11] & 0x40) << 2;
  const int total = part(8) + part(9) + part(11) + part(12) + part(13) + shown;
  if (shown < 8 || total <= shown + 1 || across < 400) {
    return; // not a picture that a monitor could show
  }
  const std::int64_t dot_rate = (sync_[0] & 0x40) != 0 ? kSlowDotHz : kFastDotHz;
  line_ticks_ = across * kTicksPerSecond / dot_rate;
  lines_ = total;
  interlaced_ = (word(kScreenControl) & kInterlace) != 0;
  shown_lines_ = std::min(shown, interlaced_ ? kMaxHeight / 2 : kMaxHeight);
  retrace_line_ = shown + part(11) + part(12);
  height_ = interlaced_ ? shown_lines_ * 2 : shown_lines_;
  text_doubled_ = (sync_[0] & 0xC0) == 0x80;
}

void Video::start_field() { apply_sync(); }

void Video::run_to(std::int64_t time) {
  while (time >= next_line_) {
    ++line_;
    if (line_ >= lines_) {
      line_ = 0;
      start_field();
    }
    if (line_ < shown_lines_) {
      if (interlaced_) {
        // Both fields' lines, so that a still picture doesn't flicker.
        draw_line(line_ * 2);
        draw_line(line_ * 2 + 1);
      } else {
        draw_line(line_);
      }
    } else if (line_ == shown_lines_) {
      ++fields_;
    }
    if (line_ == retrace_line_) {
      retrace_ = true;
    }
    next_line_ += line_ticks_;
  }
}

bool Video::take_retrace() {
  const bool retrace = retrace_;
  retrace_ = false;
  return retrace;
}

// ---- registers ----

int Video::word(int port) const {
  const auto index = static_cast<std::size_t>(port - kScreenControl);
  return registers_[index] | registers_[index + 1] << 8;
}

int Video::text_word(std::uint32_t address) const {
  return text_[address & 0xFFFE] | text_[(address & 0xFFFE) + 1] << 8;
}

void Video::set_colour(int number) {
  const auto index = static_cast<std::size_t>(number);
  colours_[index] = colour_of(palette_[index * 2] | palette_[index * 2 + 1] << 8);
}

bool Video::has_port(int port) {
  return (port >= kScreenControl && port < kScreenControl + 0x40) || port == kTextControl ||
         (port >= kStrips && port < kStrips + 4 * kStripBytes) || (port >= kPalette && port < kPalette + 0x40);
}

std::uint8_t Video::read_port(int port) const {
  if (port >= kPalette) {
    return palette_[static_cast<std::size_t>(port - kPalette)];
  }
  if (port >= kStrips) {
    return strip_registers_[static_cast<std::size_t>(port - kStrips)];
  }
  // The rest can only be written.
  return port < kPalettePriorities ? registers_[static_cast<std::size_t>(port - kScreenControl)] : std::uint8_t{0xFF};
}

void Video::write_port(int port, std::uint8_t value) {
  if (port >= kPalette) {
    palette_[static_cast<std::size_t>(port - kPalette)] = value;
    set_colour((port - kPalette) / 2);
    return;
  }
  if (port >= kStrips) {
    strip_registers_[static_cast<std::size_t>(port - kStrips)] = value;
    return;
  }
  if (port == kTextControl) {
    text_control_ = value;
    return;
  }
  // Colour 0 of the text and the sprites is always clear.
  registers_[static_cast<std::size_t>(port - kScreenControl)] =
      port == kTextTransparent ? static_cast<std::uint8_t>(value | 1) : value;
  if (port == kBackdrop || port == kBackdrop + 1) {
    const int colour = word(kBackdrop);
    colours_[kBackdropColour] = rgb((colour >> 6 & 15) * 0x11, (colour >> 12 & 15) * 0x11, (colour >> 1 & 15) * 0x11);
  }
}

// ---- the display processor ----

void Video::command(std::uint8_t value) {
  command_ = value;
  parameter_count_ = 0;
  if (value == kDisplayOff) {
    display_on_ = false;
  } else if (value == kSpritesOff) {
    sprites_on_ = false;
  } else if (value == kSpriteWrite) {
    sprite_address_next_ = true;
  }
}

void Video::parameter(std::uint8_t value) {
  if (command_ == kSpriteWrite) {
    // Where in the sprites' table, and then as many bytes as follow.
    if (sprite_address_next_) {
      sprite_address_next_ = false;
      sprite_address_ = value;
    } else {
      text_[static_cast<std::size_t>((sprite_table_ + sprite_address_) & 0xFFFF)] = value;
      ++sprite_address_;
    }
    return;
  }
  const int wanted = parameters_of(command_);
  if (parameter_count_ < wanted) {
    parameters_[static_cast<std::size_t>(parameter_count_)] = value;
    ++parameter_count_;
    if (parameter_count_ == wanted) {
      parameter_count_ = 0;
      run_command();
    }
  }
}

void Video::run_command() {
  switch (command_) {
  case kSync:
    std::copy_n(parameters_.begin(), sync_.size(), sync_.begin());
    break;
  case kDisplayOn:
    table_ = parameters_[0] << 8;
    display_on_ = true;
    break;
  case kDefineDisplay:
    attributes_ = parameters_[0] | parameters_[1] << 8;
    row_height_ = (parameters_[3] & 0x1F) + 1;
    middle_line_ = parameters_[4] & 0x1F;
    blink_ = (parameters_[5] & 0xF8) != 0 ? parameters_[5] & 0xF8 : 0x100;
    break;
  case kDefineCursor:
    cursor_ = parameters_[0] & 0xF8;
    cursor_blinks_ = bit(parameters_[0], 0);
    switch_sprite(cursor_, bit(parameters_[0], 1));
    break;
  case kSpritesOn:
    sprite_table_ = parameters_[0] << 8;
    sprites_doubled_ = bit(parameters_[2], 1);
    sprites_on_ = true;
    break;
  case kSpriteSwitch:
    switch_sprite(parameters_[0] & 0xF8, bit(parameters_[0], 1));
    break;
  default:
    break;
  }
}

void Video::switch_sprite(int address, bool on) {
  std::uint8_t& high = text_[static_cast<std::size_t>((sprite_table_ + address + 1) & 0xFFFF)];
  high = static_cast<std::uint8_t>((high & ~(kSpriteShown >> 8)) | (on ? kSpriteShown >> 8 : 0));
}

// ---- characters ----

// Where a kanji is in its ROM: `first` is the JIS code's high byte.
std::uint32_t Video::kanji_address(int first, int second) {
  int address = (second & 0x1F) << 5;
  if (first < 0x30) {
    address += (second & 0x60) << 8 | (first & 0x07) << 10 | (first & 0x08) << 15;
  } else if (first < 0x40) {
    address += (second & 0x60) << 10 | (first & 0x0F) << 10;
  } else if (first < 0x50) {
    address += 0x4000 + ((second & 0x60) << 10 | (first & 0x0F) << 10);
  } else {
    return 0; // the second level isn't where the ROM's other codes would have it
  }
  return static_cast<std::uint32_t>(address);
}

namespace {

// The user's characters leave a hole after every 32.
std::size_t user_character(int code) { return static_cast<std::size_t>(((code & 0x1F) + ((code & 0x60) << 1)) * 32); }

constexpr int kUserCharacters = 0x56;
constexpr std::size_t kTallFont = 0x40000;
constexpr std::size_t kShortFont = 0x41000;

} // namespace

// Eight dots of a cell. A code whose high byte is 0 is an 8-dot character; otherwise the low byte is JIS's first less
// 20 hex, and the high byte its second with bit 7 for the right half.
int Video::glyph_line(int code, int raster) const {
  const int low = code & 0xFF;
  const int high = code >> 8;
  const auto line = static_cast<std::size_t>(raster);
  if (high == 0) {
    const auto character = static_cast<std::size_t>(low);
    const bool is_short = (text_control_ & 4) == 0 && row_height_ < 16;
    if (is_short) {
      return raster < 8 ? font_[kShortFont + character * 8 + line] : 0;
    }
    return raster < 16 ? font_[kTallFont + character * 16 + line] : 0;
  }
  if (raster >= 16) {
    return 0;
  }
  const std::size_t half = high >> 7;
  if (low == kUserCharacters) {
    return user_characters_[user_character(high) + line * 2 + half];
  }
  return font_[kanji_address((low & 0x7F) + 0x20, high & 0x7F) + line * 2 + half];
}

void Video::select_character(int port, std::uint8_t value) {
  switch (port) {
  case 0x14C:
    character_[0] = value;
    break;
  case 0x14D:
    character_[1] = value;
    break;
  case 0x14F:
    character_[2] = value;
    break;
  default:
    break;
  }
}

std::uint8_t Video::read_character() const {
  const auto line = static_cast<std::size_t>(character_[2] & 15);
  const std::size_t half = bit(character_[2], 5) ? 0 : 1;
  if (character_[1] == 0) {
    return font_[kTallFont + character_[0] * std::size_t{16} + line];
  }
  if (character_[0] == kUserCharacters) {
    return user_characters_[user_character(character_[1]) + line * 2 + half];
  }
  return font_[kanji_address((character_[0] & 0x7F) + 0x20, character_[1] & 0x7F) + line * 2 + half];
}

// ---- drawing ----

int Video::palette_bank(Layer layer) const {
  const int mode = word(kColourMode);
  const int banks = mode >> 6 & 7;
  const int chosen = mode >> 4 & 3;
  if (!bit(banks, 1)) {
    return (banks & 1) << 4;
  }
  if (banks == 7) {
    return 0; // all 32 colours together
  }
  // The text and the sprites go together when either is chosen: Olteus chooses one, Hatisora the other (MAME).
  if (layer < kGraphics0 && chosen < kGraphics0) {
    return 16;
  }
  return chosen == layer ? 16 : 0;
}

void Video::draw_line(int y) {
  std::uint32_t* const target = &pixels_[static_cast<std::size_t>(y) * kWidth];
  std::fill_n(target, kWidth, colours_[kBackdropColour]);
  if (!display_on_) {
    return;
  }

  // The mask is a rectangle: its lines are counted in twos on a screen of 400.
  const int doubled = height_ >= 400 ? 1 : 0;
  const int left = word(kMaskLeft) & 0x3FF;
  const int right = word(kMaskRight) & 0x3FF;
  const int top = (word(kMaskTop) & 0xFF) << doubled;
  const int bottom = (word(kMaskBottom) & 0xFF) << doubled | doubled;
  const bool crosses = y >= top && y <= bottom;
  const int mode = registers_[kMaskMode - kScreenControl];
  const int place = (mode >> 4 & 3) + 1;
  // Which priorities a mask applies to.
  const auto masks = [&](int how, int priority) {
    switch (how) {
    case 1:
      return priority == place;
    case 2:
      return priority < place;
    case 3:
      return priority >= place;
    default:
      return false;
    }
  };

  // Six priorities, 0 in front. The last two are for the graphics in direct colour.
  const int palette_layers = word(kPalettePriorities);
  const int direct_layers = registers_[kDirectPriorities - kScreenControl];
  Line line;
  for (int priority = 5; priority >= 0; --priority) {
    const int choice = priority >= 4 ? direct_layers >> ((priority - 4) * 4) & 15 : palette_layers >> (priority * 4) & 15;
    if ((choice & 8) == 0) {
      continue;
    }
    const bool inside_only = masks(mode >> 2 & 3, priority);
    const bool outside_only = masks(mode & 3, priority);
    if (inside_only && !crosses) {
      continue;
    }
    line.fill(0);
    draw_layer(priority >= 4 ? kGraphics0 + (choice & 1) : choice & 3, y, line);
    const auto show = [&](int from, int to) {
      const std::uint32_t* const above = line.data();
      const int end = std::min(to, kWidth);
      for (int x = std::max(from, 0); x < end; ++x) {
        target[x] = above[x] != 0 ? above[x] : target[x];
      }
    };
    if (!crosses || left > right) { // nothing of the line is inside
      if (!inside_only) {
        show(0, kWidth);
      }
      continue;
    }
    if (!inside_only) {
      show(0, left);
      show(right + 1, kWidth);
    }
    if (!outside_only) {
      show(left, right + 1);
    }
  }
}

void Video::draw_layer(int layer, int y, Line& line) const {
  switch (layer) {
  case kText:
    if (!bit(text_control_, 7)) {
      draw_text(text_doubled_ ? y / 2 : y, line);
    }
    break;
  case kSprites:
    if (sprites_on_) {
      draw_sprites(y, line);
    }
    break;
  default:
    draw_graphics(layer - kGraphics0, y, line);
    break;
  }
}

Video::Look Video::look(int mode, int colours, int attribute) const {
  Look look;
  const auto from_screen = [&] {
    look.ink = colours >> 12 & 15;
    look.paper = colours >> 8 & 15;
    look.under_line = bit(attribute, 5);
    look.middle_line = bit(attribute, 4);
    look.reversed = bit(attribute, 2);
    look.blinks = bit(attribute, 1);
    look.hidden = bit(attribute, 0);
  };
  switch (mode) {
  case 0:
    look.ink = attribute & 15;
    look.paper = attribute >> 4;
    break;
  case 1:
    look.ink = attribute >> 4;
    look.paper = colours >> 8 & 15;
    look.middle_line = bit(attribute, 3);
    look.reversed = bit(attribute, 2);
    look.blinks = bit(attribute, 1);
    look.hidden = bit(attribute, 0);
    break;
  case 2:
    from_screen();
    break;
  case 3:
    if (bit(attribute, 3)) {
      look.ink = attribute >> 4;
      look.paper = attribute & 7;
    } else {
      from_screen();
    }
    break;
  case 4:
  case 5:
    look.ink = attribute & 15;
    look.paper = attribute >> 4 & 7;
    look.blinks = bit(attribute, 7);
    look.middle_line = mode == 5 && (attribute & 7) == 1;
    break;
  default:
    look.hidden = true;
    break;
  }
  return look;
}

// The text is up to four strips, one under another, each with a table of 32 bytes: the buffer's address, rows and bytes
// to a row, how to read the attributes, and the part of the buffer that is seen where.
void Video::draw_text(int y, Line& line) const {
  if (row_height_ < 8) {
    return;
  }
  const int bank = palette_bank(kText);
  const int transparent = word(kTextTransparent);
  const bool blinked_out = static_cast<int>(fields_ % static_cast<std::uint32_t>(blink_ * 4)) >= blink_ * 3;
  const int text_height = text_doubled_ ? height_ / 2 : height_;
  int above = 0;
  for (int number = 0; number < 4; ++number) {
    const auto table = static_cast<std::uint32_t>(table_ + number * 0x20);
    const int rows = text_word(table + 0x04) & 0x7FF;
    const int columns = (text_word(table + 0x08) & 0x3FF) / 2;
    const int height = text_word(table + 0x14);
    if (rows == 0 || columns == 0 || above >= text_height) {
      continue;
    }
    above += height;
    const int top = text_word(table + 0x18);
    const int left = text_word(table + 0x1A);
    if (y < top || y >= top + height) {
      continue;
    }
    const int from_top = y - top + (text_word(table + 0x0C) >> 8 & 0x1F);
    const int row = from_top / row_height_;
    const int raster = from_top % row_height_;
    if (row >= rows) {
      continue;
    }
    const int colours = text_word(table + 0x0A);
    const int start = text_word(table) & 0xFFFE;
    const int end = start + rows * columns * 2;
    int address = (text_word(table + 0x10) & 0xFFFE) + row * columns * 2;
    const int right = std::min(left + text_word(table + 0x16), kWidth);
    for (int column = 0; column < columns; ++column) {
      const int x = left + column * 8;
      if (x >= right) {
        break;
      }
      // The buffer goes round.
      const int cell = address >= end && address - rows * columns * 2 >= start ? address - rows * columns * 2 : address;
      address += 2;
      const Look cell_look =
          look(colours & 0x1F, colours, text_word(static_cast<std::uint32_t>(cell + attributes_)) & 0xFF);
      int dots = glyph_line(text_word(static_cast<std::uint32_t>(cell)), raster);
      if (cell_look.blinks && blinked_out) {
        dots = 0;
      }
      if ((cell_look.middle_line && raster == middle_line_) || (cell_look.under_line && raster == row_height_ - 1)) {
        dots = 0xFF;
      }
      if (cell_look.reversed) {
        dots ^= 0xFF;
      }
      for (int dot = 0; dot < 8 && x + dot < right; ++dot) {
        const int pen = cell_look.hidden ? 0 : bit(dots, 7 - dot) ? cell_look.ink : cell_look.paper;
        if (!bit(transparent, pen)) {
          line[static_cast<std::size_t>(x + dot)] = colours_[static_cast<std::size_t>(pen + bank)];
        }
      }
    }
  }
}

// 32 sprites of eight bytes, the first in front.
void Video::draw_sprites(int y, Line& line) const {
  const int bank = palette_bank(kSprites);
  const int transparent = word(kTextTransparent);
  const int sprite_y = sprites_doubled_ ? y / 2 : y;
  const bool cursor_out = cursor_blinks_ && static_cast<int>(fields_ % static_cast<std::uint32_t>(blink_ * 2)) >= blink_;
  for (int entry = kSpriteTableBytes - kSpriteBytes; entry >= 0; entry -= kSpriteBytes) {
    const auto table = static_cast<std::uint32_t>(sprite_table_ + entry);
    const int first = text_word(table);
    if ((first & kSpriteShown) == 0 || (cursor_out && entry == cursor_)) {
      continue;
    }
    int height = ((first >> 10) + 1) * 4;
    int top = first & 0x1FF;
    // One that goes over the end is moved to the top instead: Famista and Hatisora count on it (MAME).
    if (top + height > 511) {
      height -= 512 - top;
      top = 0;
    }
    const int row = sprite_y - top;
    if (row < 0 || row >= height) {
      continue;
    }
    const int second = text_word(table + 2);
    const bool one_bit = bit(second, 10);
    const int left = second & 0x3FF;
    const int cells = (second >> 11) + 1;
    const int width = cells * (one_bit ? 32 : 8);
    // The dots' address is in words, and the second half's are 4000 lower than they say.
    int address = text_word(table + 4);
    if (address >= 0x8000) {
      address -= 0x4000;
    }
    const std::uint32_t dots = static_cast<std::uint32_t>(address * 2 + row * cells * 4);
    const int colours = text_word(table + 6);
    const int ink = colours >> 4 & 15;
    const int paper = bit(colours, 3) ? 8 : 0;
    for (int x = 0; x < width; ++x) {
      const int at = (left + x) & 0x3FF;
      if (at >= kWidth) {
        continue;
      }
      int pen = 0;
      if (one_bit) {
        pen = bit(text_[(dots + static_cast<std::uint32_t>(x / 8)) & 0xFFFF], ~x & 7) ? ink : paper;
        if (pen == 0) {
          continue;
        }
      } else {
        pen = text_[(dots + static_cast<std::uint32_t>(x / 2)) & 0xFFFF] >> ((~x & 1) * 4) & 15;
        if (bit(transparent, pen)) {
          continue;
        }
      }
      line[static_cast<std::size_t>(at)] = colours_[static_cast<std::size_t>(pen + bank)];
    }
  }
}

// ---- the graphics ----

Video::Strip Video::strip(int number, bool fixed) const {
  const auto at = [&](int offset) {
    const auto index = static_cast<std::size_t>(number * kStripBytes + offset);
    return strip_registers_[index] | strip_registers_[index + 1] << 8;
  };
  Strip strip;
  strip.start = static_cast<std::uint32_t>((at(0x00) & 0xFFFC) | (at(0x02) & 3) << 16);
  strip.width = at(0x04) & 0x7FC;
  strip.lines = (at(0x06) & 0x3FF) + 1;
  if (strip.lines == 1) {
    strip.lines = 0x400; // Shinra Bansho counts on it (MAME)
  }
  strip.dots = at(0x08) & 0x1F;
  strip.across = fixed ? 0 : at(0x0A) & 0x7FC;
  strip.down = fixed ? 0 : at(0x0C) & 0x3FF;
  strip.shown = static_cast<std::uint32_t>((at(0x0E) & 0xFFFC) | (at(0x10) & 3) << 16);
  strip.height = at(0x12) & 0x1FF;
  strip.top = at(0x16) & 0x1FF;
  return strip;
}

// Screen 1 is one of the strips, always from the memory's upper half, and screen 0 the other three.
void Video::draw_graphics(int screen, int y, Line& line) const {
  const int control = word(kScreenControl);
  const bool five_bits = (word(kColourMode) >> 6 & 7) == 7;
  if ((control & kGraphicsOn) == 0 || (screen == 1 && ((control & kTwoScreens) == 0 || five_bits))) {
    return;
  }
  static constexpr std::array<int, 4> kHeights{400, 408, 200, 204};
  const int graphics_y = y * kHeights[static_cast<std::size_t>(control & 3)] / height_;
  const int fixed_strip = five_bits ? 2 : 1;
  for (int number = 3; number >= 0; --number) {
    const bool fixed = number == fixed_strip;
    if (fixed != (screen == 1)) {
      continue;
    }
    const Strip shown = strip(number, fixed);
    const int row = graphics_y - shown.top;
    if (shown.width == 0 || row < 0 || row >= shown.height || row >= shown.lines) {
      continue;
    }
    if ((control & kSinglePlane) != 0) {
      draw_strip(shown, screen, row, fixed, five_bits && number == 1, line);
    } else {
      draw_planes(shown, screen, row, fixed, line);
    }
  }
}

void Video::draw_strip(const Strip& strip, int screen, int y, bool fixed, bool five_bits, Line& line) const {
  const int control = word(kGraphicsControl) >> (screen * 8);
  const int depth = control & 3;
  const bool wide_dots = bit(control, 4);
  const int transparent = word(kGraphicsTransparent + screen * 2);
  const int bank = palette_bank(screen == 0 ? kGraphics0 : kGraphics1);

  // From where it is scrolled to; and, past the buffer's end, from its beginning again.
  int start = static_cast<int>(strip.shown) + y * strip.width;
  const int before_end = strip.lines - strip.down;
  if (before_end > 0 && y >= before_end) {
    start = static_cast<int>(strip.start) + strip.across + (y - before_end) * strip.width;
  }
  const int bytes_across = strip.width - strip.across;
  const std::uint32_t mask = fixed ? kGraphicsMask >> 1 : kGraphicsMask;
  const std::uint32_t base = fixed ? 0x20000 : 0;
  const auto byte = [&](int offset) {
    if (bytes_across > 0 && offset >= bytes_across) {
      offset -= strip.width;
    }
    return static_cast<int>(graphics_[(static_cast<std::uint32_t>(start + offset) & mask) | base]);
  };

  // The fine scroll's bits that count depend on how many dots a word has.
  int scrolled = 0;
  switch (depth) {
  case 0:
    scrolled = strip.dots;
    break;
  case 1:
    scrolled = (strip.dots >> 2 & 4) | (strip.dots & 3);
    break;
  case 2:
    scrolled = (strip.dots >> 3 & 2) | (strip.dots & 1);
    break;
  default:
    scrolled = strip.dots >> 4;
    break;
  }

  for (int x = 0; x < kWidth; ++x) {
    const int dot = (wide_dots ? x / 2 : x) + scrolled;
    std::uint32_t colour = 0;
    switch (depth) {
    case 0:
      if (bit(byte(dot >> 3), ~dot & 7)) {
        colour = colours_[static_cast<std::size_t>((registers_[kColourCode - kScreenControl] & 15) + bank)];
      }
      break;
    case 1: {
      const int pen = byte(dot >> 1) >> ((~dot & 1) * 4) & 15;
      if (!bit(transparent, pen)) {
        colour = colours_[static_cast<std::size_t>(pen + bank)];
      }
      break;
    }
    case 2: {
      const int value = byte(dot);
      if (five_bits) {
        colour = (value & 31) != 0 ? colours_[static_cast<std::size_t>(value & 31)] : 0;
      } else {
        colour = value != 0 ? colour_of_byte(value) : 0;
      }
      break;
    }
    default:
      colour = colour_of(byte(dot * 2) | byte(dot * 2 + 1) << 8);
      break;
    }
    if (colour != 0) {
      line[static_cast<std::size_t>(x)] = colour;
    }
  }
}

// The four planes are 64 KB apart, and all the addresses are for one of them.
void Video::draw_planes(const Strip& strip, int screen, int y, bool fixed, Line& line) const {
  const int control = word(kGraphicsControl) >> (screen * 8);
  const int depth = control & 3;
  if (depth > 1) {
    return;
  }
  const bool wide_dots = bit(control, 4);
  const int transparent = word(kGraphicsTransparent + screen * 2);
  const int bank = palette_bank(screen == 0 ? kGraphics0 : kGraphics1);
  const int width = strip.width / 4;
  int start = static_cast<int>(strip.shown / 4) + y * width;
  const int before_end = strip.lines - strip.down;
  if (before_end > 0 && y >= before_end) {
    start = static_cast<int>(strip.start / 4) + (y - before_end) * width;
  }
  const std::uint32_t mask = fixed ? 0x3FFF : 0x7FFF;
  const std::uint32_t base = strip.start / 4 & 0x8000;
  const int plane_mask = registers_[kPlaneMask - kScreenControl];
  const int planes = bit(plane_mask, 7) ? 4 : 3;
  // What each pen draws, 0 for nothing. With a depth of 0 it is one colour, where any of the planes that are switched
  // on has a dot.
  std::array<std::uint32_t, 16> inks{};
  for (int pen = 0; pen < 16; ++pen) {
    const int shown = pen & ((1 << planes) - 1);
    const int ink = depth == 0 ? registers_[kColourCode - kScreenControl] & 15 : shown;
    if (depth == 0 ? (pen & plane_mask) != 0 : !bit(transparent, shown)) {
      inks[static_cast<std::size_t>(pen)] = colours_[static_cast<std::size_t>(ink + bank)];
    }
  }
  const int each = wide_dots ? 2 : 1;
  int dot = strip.dots & 7;
  for (int x = 0; x < kWidth;) {
    // The dots of one byte of each plane
    const std::uint32_t address = (static_cast<std::uint32_t>(start + (dot >> 3)) & mask) | base;
    std::uint32_t bits = 0;
    for (std::uint32_t plane = 0; plane < 4; ++plane) {
      bits |= std::uint32_t{graphics_[address + plane * 0x10000]} << (plane * 8);
    }
    const int end = std::min(kWidth, x + (8 - (dot & 7)) * each);
    if (bits == 0 && inks[0] == 0) {
      dot = (dot | 7) + 1;
      x = end;
      continue;
    }
    for (; x < end; ++dot) {
      const std::uint32_t here = bits >> (~dot & 7) & 0x01010101U;
      const std::uint32_t ink = inks[(here * 0x10204080U >> 28) & 15];
      for (int twice = 0; twice < each && x < end; ++twice, ++x) {
        line[static_cast<std::size_t>(x)] = ink != 0 ? ink : line[static_cast<std::size_t>(x)];
      }
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("strip_registers", std::span(strip_registers_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync("text_control", text_control_);
    archive.sync("command", command_);
    archive.sync("parameter_count", parameter_count_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync_array("sync", std::span(sync_));
    archive.sync("display_on", display_on_);
    archive.sync("sprites_on", sprites_on_);
    archive.sync("sprites_doubled", sprites_doubled_);
    archive.sync("table", table_);
    archive.sync("attributes", attributes_);
    archive.sync("row_height", row_height_);
    archive.sync("middle_line", middle_line_);
    archive.sync("blink", blink_);
    archive.sync("sprite_table", sprite_table_);
    archive.sync("cursor", cursor_);
    archive.sync("cursor_blinks", cursor_blinks_);
    archive.sync("sprite_address_next", sprite_address_next_);
    archive.sync("sprite_address", sprite_address_);
    archive.sync_array("character", std::span(character_));
    archive.sync("next_line", next_line_);
    archive.sync("line_ticks", line_ticks_);
    archive.sync("line", line_);
    archive.sync("lines", lines_);
    archive.sync("shown_lines", shown_lines_);
    archive.sync("retrace_line", retrace_line_);
    archive.sync("height", height_);
    archive.sync("interlaced", interlaced_);
    archive.sync("text_doubled", text_doubled_);
    archive.sync("retrace", retrace_);
    archive.sync("fields", fields_);
    archive.sync_array("pixels", std::span(pixels_));
  });
}

} // namespace vitrine::cores::pc88va
