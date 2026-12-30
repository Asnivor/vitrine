// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Paul Leaman
// Copyright (c) Jose Tejada Gomez, Andrea Bogazzi
// Derived from: MAME @ db241df3f0 src/mame/capcom/cps1_v.cpp, src/mame/capcom/cps1.h
// Derived from: jtcores @ b22b813d459f cores/cps1/hdl/{jtcps1_colmix,jtcps1_dma,jtcps1_obj_line_table,jtcps1_pal}.v,
// cores/cps1/hdl/pal_lut.hex
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/cps1/cps1_video.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The CPS-A's registers, as words.
enum : unsigned {
  kSpriteBase = 0,
  kScrollBases = 1, // three of them
  kRowScrollBase = 4,
  kPaletteBase = 5,
  kScrolls = 6, // x and y, three times
  kRowScrollOffset = 0x10,
  kControl = 0x11,
};
enum : unsigned {
  kRowScroll = 0x0001,
  kFlip = 0x8000,
};

constexpr unsigned kClear = 0x0F; // the pen that isn't drawn
constexpr unsigned kColorMask = 0x0FFF;
constexpr unsigned kGroupShift = 12;
constexpr std::uint16_t kBackground = 0xBFF;
constexpr std::uint16_t kNothing = kBackground; // its pen is the clear one
constexpr int kLeft = 64;                       // the first dot that is shown

// How a colour's four bits come out at each of the sixteen brightnesses: measured by jotego on a board.
constexpr std::array<std::array<std::uint8_t, 16>, 16> kLevels = {
    {{0x00, 0x05, 0x0B, 0x10, 0x17, 0x1C, 0x22, 0x27, 0x2E, 0x33, 0x39, 0x3E, 0x45, 0x4A, 0x50, 0x55},
     {0x00, 0x05, 0x0B, 0x11, 0x18, 0x1D, 0x23, 0x29, 0x30, 0x35, 0x3C, 0x41, 0x48, 0x4D, 0x54, 0x59},
     {0x00, 0x05, 0x0C, 0x12, 0x19, 0x1F, 0x25, 0x2B, 0x32, 0x38, 0x3F, 0x44, 0x4C, 0x51, 0x58, 0x5E},
     {0x00, 0x05, 0x0C, 0x12, 0x1A, 0x20, 0x27, 0x2D, 0x35, 0x3B, 0x42, 0x48, 0x50, 0x56, 0x5D, 0x62},
     {0x00, 0x06, 0x0D, 0x14, 0x1C, 0x22, 0x29, 0x30, 0x38, 0x3E, 0x46, 0x4C, 0x54, 0x5A, 0x62, 0x68},
     {0x00, 0x06, 0x0E, 0x15, 0x1D, 0x24, 0x2C, 0x32, 0x3B, 0x42, 0x4A, 0x50, 0x59, 0x60, 0x67, 0x6E},
     {0x00, 0x07, 0x0F, 0x16, 0x1F, 0x26, 0x2F, 0x36, 0x3F, 0x46, 0x4E, 0x55, 0x5F, 0x66, 0x6E, 0x75},
     {0x00, 0x07, 0x10, 0x17, 0x21, 0x29, 0x32, 0x39, 0x43, 0x4B, 0x53, 0x5B, 0x65, 0x6C, 0x75, 0x7D},
     {0x00, 0x07, 0x11, 0x19, 0x23, 0x2B, 0x34, 0x3C, 0x46, 0x4E, 0x58, 0x60, 0x6A, 0x72, 0x7B, 0x83},
     {0x00, 0x08, 0x12, 0x1A, 0x26, 0x2E, 0x38, 0x40, 0x4C, 0x54, 0x5E, 0x66, 0x72, 0x7A, 0x84, 0x8C},
     {0x00, 0x09, 0x13, 0x1D, 0x29, 0x32, 0x3D, 0x46, 0x52, 0x5B, 0x66, 0x6F, 0x7B, 0x84, 0x8F, 0x98},
     {0x00, 0x0A, 0x15, 0x1F, 0x2C, 0x36, 0x42, 0x4C, 0x59, 0x63, 0x6F, 0x79, 0x85, 0x8F, 0x9B, 0xA5},
     {0x00, 0x0B, 0x17, 0x22, 0x31, 0x3C, 0x48, 0x53, 0x62, 0x6D, 0x79, 0x85, 0x93, 0x9E, 0xAB, 0xB6},
     {0x00, 0x0C, 0x1A, 0x26, 0x36, 0x42, 0x50, 0x5C, 0x6C, 0x78, 0x86, 0x92, 0xA2, 0xAE, 0xBC, 0xC8},
     {0x00, 0x0D, 0x1D, 0x2B, 0x3C, 0x4A, 0x5A, 0x67, 0x79, 0x87, 0x97, 0xA4, 0xB6, 0xC3, 0xD3, 0xE1},
     {0x00, 0x0F, 0x21, 0x30, 0x44, 0x54, 0x66, 0x75, 0x89, 0x98, 0xAA, 0xBA, 0xCE, 0xDD, 0xEF, 0xFF}}};

} // namespace

Cps1Video::Cps1Video() : ram_(kRamWords), pixels_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000) {
  power_on();
}

void Cps1Video::set_board(const Registers& registers, const Map& map, std::span<const std::uint8_t> graphics) {
  registers_ = &registers;
  map_ = map;
  graphics_ = graphics;
}

void Cps1Video::power_on() {
  std::ranges::fill(ram_, std::uint16_t{0});
  std::ranges::fill(pixels_, 0xFF000000);
  sprites_.fill(0);
  palette_.fill(0);
  shown_.fill(0xFF000000);
  a_.fill(0);
  b_.fill(0);
  a_[kSpriteBase] = 0x9200;
  a_[kScrollBases] = 0x9000;
  a_[kScrollBases + 1] = 0x9040;
  a_[kScrollBases + 2] = 0x9080;
  a_[kRowScrollBase] = 0x9100;
  palette_waits_ = false;
}

void Cps1Video::write_a(unsigned offset, std::uint16_t value) {
  a_[offset >> 1 & 0x1F] = value;
  palette_waits_ |= (offset >> 1 & 0x1F) == kPaletteBase;
}

void Cps1Video::write_b(unsigned offset, std::uint16_t value, std::uint16_t mask) {
  std::uint16_t& to = b_[offset >> 1 & 0x1F];
  to = static_cast<std::uint16_t>((to & ~mask) | (value & mask));
}

std::uint16_t Cps1Video::read_b(unsigned offset) const {
  if (registers_ == nullptr) {
    return 0xFFFF;
  }
  const auto is = [offset](Register which) { return which >= 0 && (offset & 0x3E) == static_cast<unsigned>(which); };
  if (is(registers_->id)) {
    return registers_->id_value;
  }
  const std::uint32_t product = std::uint32_t{setting(registers_->factors[0])} * setting(registers_->factors[1]);
  if (is(registers_->product[0])) {
    return static_cast<std::uint16_t>(product & 0xFFFF);
  }
  if (is(registers_->product[1])) {
    return static_cast<std::uint16_t>(product >> 16);
  }
  return 0xFFFF;
}

// A table's first word. The registers have the address without its lowest eight bits, of which the chip ignores more.
std::size_t Cps1Video::base(unsigned number, std::size_t alignment) const {
  constexpr std::size_t kWindow = 0x3FFFF;
  return ((std::size_t{a_[number]} << 8 & kWindow) & ~(alignment - 1)) / 2;
}

std::size_t Cps1Video::tile_address(Kind kind, std::uint32_t code) const {
  for (const Range& range : map_.ranges) {
    if ((range.kinds & kind) == 0 || code < range.first || code > range.last) {
      continue;
    }
    std::size_t bank = 0;
    for (std::size_t before = 0; before < range.bank; ++before) {
      bank += map_.banks[before];
    }
    return (bank + (code & (map_.banks[range.bank] - 1))) * 64;
  }
  return kNoTile;
}

unsigned Cps1Video::pen(std::size_t tile, unsigned row_size, unsigned x, unsigned y) const {
  const std::size_t at = tile + std::size_t{y} * row_size + std::size_t{x >> 3} * 4;
  if (at + 4 > graphics_.size()) {
    return kClear;
  }
  const unsigned bit = 7 - (x & 7);
  return (graphics_[at] >> bit & 1U) | (graphics_[at + 1] >> bit & 1U) << 1 | (graphics_[at + 2] >> bit & 1U) << 2 |
         (graphics_[at + 3] >> bit & 1U) << 3;
}

bool Cps1Video::is_on(std::size_t scroll) const {
  // The CPS-A has a switch of its own for the larger two.
  return (setting(registers_->layers) & registers_->enables[scroll]) != 0 &&
         (scroll == 0 || (a_[kControl] >> (scroll + 1) & 1) != 0);
}

// Of the six pages only those that the CPS-B lets through are copied. The ones left out before the first aren't there
// in the RAM either.
void Cps1Video::copy_palette() {
  constexpr std::size_t kPage = 0x200;
  constexpr std::size_t kAlignment = 0x400;
  const unsigned pages = setting(registers_->palette);
  std::size_t from = base(kPaletteBase, kAlignment);
  bool any = false;
  for (std::size_t page = 0; page < kColors / kPage; ++page) {
    if ((pages >> page & 1) != 0) {
      any = true;
      for (std::size_t index = 0; index < kPage; ++index) {
        palette_[page * kPage + index] = word(from + index);
      }
    }
    from += any ? kPage : 0;
  }
  for (std::size_t index = 0; index < kColors; ++index) {
    const std::uint16_t color = palette_[index];
    const auto& levels = kLevels[color >> 12];
    shown_[index] = 0xFF000000U | static_cast<std::uint32_t>(levels[color >> 8 & 15]) << 16 |
                    static_cast<std::uint32_t>(levels[color >> 4 & 15]) << 8 | levels[color & 15];
  }
}

int Cps1Video::begin_line(int line) {
  if (registers_ == nullptr) {
    return 0;
  }
  const int time = dma_time(line);
  if (palette_waits_) {
    copy_palette();
    palette_waits_ = false;
  }
  if (line >= kFirstLine && line < kLastLine) {
    draw_line(line);
  } else if (line == kLastLine) {
    // The sprites of the next picture, up to the entry whose attributes start with FFh
    constexpr std::size_t kAlignment = 0x800;
    const std::size_t from = base(kSpriteBase, kAlignment);
    bool ended = false;
    for (std::size_t entry = 0; entry < kSpriteWords; entry += 4) {
      ended |= (word(from + entry + 3) & 0xFF00) == 0xFF00;
      for (std::size_t part = 0; part < 4; ++part) {
        sprites_[entry + part] = ended ? std::uint16_t{0} : word(from + entry + part);
      }
    }
  }
  return time;
}

// The CPS-A takes the bus from the 68000 in each line for what it needs next: jtcores' sequence, a word in 250 ns.
int Cps1Video::dma_time(int line) const {
  constexpr int kHeader = 72; // 0.60 us
  constexpr int kSpriteEntry = 125;
  constexpr int kRowEntry = 50;
  constexpr int kWord = 30;
  constexpr int kPaletteWords = 6 * 0x200;
  constexpr std::array<int, 3> kTileWords = {100, 98, 30}; // of a row of tiles
  constexpr int kFirstRow = 15;                            // when all three are fetched
  int time = kHeader + kSpriteEntry;
  if ((a_[kControl] & kRowScroll) != 0 && line < kLastLine) {
    time += kRowEntry;
  }
  for (std::size_t scroll = 0; scroll < kTileWords.size(); ++scroll) {
    if ((a_[kControl] >> (scroll + 1) & 1) == 0 || line < kFirstRow || line >= kLastLine - 1) {
      continue;
    }
    const int size = 8 << scroll;
    if (line == kFirstRow || ((a_[kScrolls + scroll * 2 + 1] + line + 1) & (size - 1)) == 0) {
      time += kTileWords[scroll] * kWord;
    }
  }
  return time + (palette_waits_ ? kPaletteWords * kWord : 0);
}

void Cps1Video::draw_line(int line) {
  // Upside down, the picture turns about the middle of 512 dots by 256 lines.
  const bool flipped = (a_[kControl] & kFlip) != 0;
  const int from = flipped ? 255 - line : line;
  for (std::size_t scroll = 0; scroll < 3; ++scroll) {
    if (is_on(scroll)) {
      draw_scroll(scroll, from);
    } else {
      lines_[scroll + 1].fill(kNothing);
    }
  }
  draw_sprites(from);
  mix(line);
  if (flipped) {
    const auto row = std::span(pixels_).subspan(static_cast<std::size_t>(line - kFirstLine) * kWidth, kWidth);
    std::ranges::reverse(row);
  }
}

void Cps1Video::draw_scroll(std::size_t scroll, int line) {
  static constexpr std::array<Kind, 3> kKinds = {kScroll1, kScroll2, kScroll3};
  static constexpr std::array<unsigned, 3> kCodeShifts = {0, 1, 3};
  constexpr std::size_t kMapSize = 0x4000;
  constexpr std::size_t kRowSize = 0x800;
  const auto level = static_cast<unsigned>(scroll);
  const unsigned size_shift = 3 + level;
  const unsigned size = 1U << size_shift;
  const std::size_t map = base(kScrollBases + level, kMapSize);
  const unsigned y = a_[kScrolls + level * 2 + 1] + static_cast<unsigned>(line);
  unsigned x = a_[kScrolls + level * 2] + static_cast<unsigned>(kLeft);
  if (scroll == 1 && (a_[kControl] & kRowScroll) != 0) {
    x += word(base(kRowScrollBase, kRowSize) + ((static_cast<unsigned>(line) + a_[kRowScrollOffset]) & 0x3FF));
  }
  // 64 by 64 tiles, in blocks of a screen's height with one column after the other
  const unsigned row = y >> size_shift & 63;
  const unsigned rows_shift = 5 - level;
  const unsigned block = (row >> rows_shift) << (rows_shift + 6);
  const unsigned in_block = row & ((1U << rows_shift) - 1);
  Line& to = lines_[scroll + 1];

  for (unsigned at = 0; at < kWidth;) {
    const unsigned column = x >> size_shift & 63;
    const std::size_t entry = map + std::size_t{in_block + (column << rows_shift) + block} * 2;
    const unsigned attributes = word(entry + 1);
    std::uint32_t code = word(entry);
    if (scroll == 2) {
      code &= 0x3FFF;
    }
    std::size_t tile = tile_address(kKinds[scroll], code << kCodeShifts[scroll]);
    const unsigned tag = ((attributes & 0x1F) + 0x20 * (level + 1)) << 4 | (attributes >> 7 & 3) << kGroupShift;
    unsigned in_row = y & (size - 1);
    if ((attributes & 0x40) != 0) {
      in_row ^= size - 1;
    }
    // A tile of eight by eight is half of one of sixteen by eight, by the column that it is in.
    if (scroll == 0 && tile != kNoTile) {
      tile += (column & 1) * 4;
    }
    for (unsigned dot = x & (size - 1); dot < size && at < kWidth; ++dot, ++at, ++x) {
      const unsigned in_line = (attributes & 0x20) != 0 ? dot ^ (size - 1) : dot;
      const unsigned value = tile == kNoTile ? kClear : pen(tile, scroll == 2 ? 16 : 8, in_line, in_row);
      to[at] = static_cast<std::uint16_t>(tag | value);
    }
  }
}

// The first in the table is the one on top. An entry is a block of up to sixteen by sixteen; the code's lowest four
// bits go round in a row.
void Cps1Video::draw_sprites(int line) {
  constexpr unsigned kPlaces = 0x1FF;
  constexpr unsigned kSize = 16;
  Line& to = lines_[0];
  to.fill(kNothing);
  for (std::size_t entry = 0; entry < kSpriteWords; entry += 4) {
    const unsigned attributes = sprites_[entry + 3];
    const unsigned rows = (attributes >> 12) + 1;
    const unsigned down = (static_cast<unsigned>(line) - sprites_[entry + 1]) & kPlaces;
    if (down >= rows * kSize) {
      continue;
    }
    const std::uint32_t first = sprites_[entry + 2];
    if (tile_address(kSprites, first << 1) == kNoTile) {
      continue;
    }
    const bool flip_x = (attributes & 0x20) != 0;
    const bool flip_y = (attributes & 0x40) != 0;
    const unsigned columns = (attributes >> 8 & 15) + 1;
    const unsigned row = flip_y ? rows - 1 - down / kSize : down / kSize;
    const unsigned y = flip_y ? kSize - 1 - down % kSize : down % kSize;
    const unsigned tag = (attributes & 0x1F) << 4;
    for (unsigned column = 0; column < columns; ++column) {
      const int left = static_cast<int>((sprites_[entry] + column * kSize) & kPlaces) - kLeft;
      if (left <= -static_cast<int>(kSize) || left >= kWidth) {
        continue;
      }
      const std::uint32_t across = flip_x ? columns - 1 - column : column;
      const std::uint32_t code = (first & ~0xFU) + ((first + across) & 0xF) + row * 16;
      const std::size_t tile = tile_address(kSprites, code << 1);
      if (tile == kNoTile) {
        continue;
      }
      for (unsigned dot = 0; dot < kSize; ++dot) {
        const int x = left + static_cast<int>(dot);
        if (x < 0 || x >= kWidth || (to[static_cast<std::size_t>(x)] & kClear) != kClear) {
          continue;
        }
        to[static_cast<std::size_t>(x)] =
            static_cast<std::uint16_t>(tag | pen(tile, 8, flip_x ? kSize - 1 - dot : dot, y));
      }
    }
  }
}

// The layers' order is in the CPS-B, the one on top in bits 12 and 13. Sprites are hidden by the scroll that is right
// under them where that has a pen named in the register for its tile's group.
void Cps1Video::mix(int line) {
  const unsigned control = setting(registers_->layers);
  std::array<std::size_t, 4> order{};
  for (std::size_t place = 0; place < order.size(); ++place) {
    order[place] = control >> (12 - place * 2) & 3;
  }
  std::array<std::uint16_t, 4> hiding{};
  std::ranges::transform(registers_->priorities, hiding.begin(), [this](Register which) { return setting(which); });
  std::array<bool, 4> can_hide{}; // the place above it
  for (std::size_t place = 1; place < order.size(); ++place) {
    can_hide[place] = order[place - 1] == 0 && order[place] != 0 && is_on(order[place] - 1);
  }

  std::uint32_t* to = pixels_.data() + static_cast<std::size_t>(line - kFirstLine) * kWidth;
  for (std::size_t x = 0; x < kWidth; ++x) {
    unsigned color = kBackground;
    for (std::size_t place = 0; place < order.size(); ++place) {
      const unsigned dot = lines_[order[place]][x];
      if ((dot & kClear) == kClear) {
        continue;
      }
      if (place + 1 < order.size() && can_hide[place + 1]) {
        const unsigned under = lines_[order[place + 1]][x];
        if ((hiding[under >> kGroupShift & 3] >> (under & 15) & 1) != 0) {
          continue;
        }
      }
      color = dot & kColorMask;
      break;
    }
    to[x] = shown_[color];
  }
}

void Cps1Video::sync_state(emu::StateArchive& archive) {
  archive.section("Cps1Video", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("a", std::span(a_));
    archive.sync_array("b", std::span(b_));
    archive.sync_array("sprites", std::span(sprites_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("palette_waits", palette_waits_);
    archive.sync_array("shown", std::span(shown_));
    archive.sync_array("pixels", std::span(pixels_));
  });
}

} // namespace vitrine::devices
