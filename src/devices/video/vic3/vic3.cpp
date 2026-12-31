// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vic3/vic3.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// ---- the line, in horizontal counts (the specification's "Horizontal DMA Counter Events") ----
constexpr int kCounts = 520;
constexpr int kLineChange = 370;   // VINC
constexpr int kSpriteFetch = 372;  // and thirty-two memory cycles from there
constexpr int kDotsPerCell = 8;
constexpr int kDisplayLeft = 24;  // the picture's first dot; the cells' fetches are eight dots ahead
constexpr int kLeft40 = 24, kLeft38 = 31, kRight40 = 344, kRight38 = 335;
constexpr int kColumns = 40;
constexpr int kGroups = 46;  // of eight dots, up to the horizontal blanking at 367
constexpr int kFirstPictureSlot = 42;
constexpr int kFirstFetchGroup = 2;
constexpr int kSlotsPerGroup = 4;
constexpr int kSlowCycles = kCounts / kDotsPerCell;
constexpr int kFirstSpriteSlowCycle = 46;
constexpr int kLineEndSlot = 221;  // count 358 (SPR GO)
constexpr int kRetraceSpritesSlot = 41;
constexpr int kFirstRetraceGroup = 61, kLastRetraceGroup = 64;  // counts 488 to 519: the sprites' clocks run again

// ---- the frame ----
constexpr int kDisplayEnableLine = 0x30, kLastBadLine = 0xF7;
constexpr int kTop25 = 51, kBottom25 = 251, kTop24 = 55, kBottom24 = 247;
constexpr int kNtscFirstRaster = 28, kNtscLastRaster = 8;  // VBLANK's end and start
constexpr int kPalFirstRaster = 3, kPalLastRaster = 295;

constexpr std::uint8_t kSpriteRowEnd = 63;

// The sixteen colours in ROM ("Color Palette ROM Programming"), 12 bits.
constexpr std::array<std::uint16_t, 16> kRomColours{0x000, 0xFFF, 0xF00, 0x0FF, 0xF0F, 0x0F0, 0x00F, 0xFF0,
                                                    0xF60, 0xA40, 0xF77, 0x555, 0x888, 0x9F9, 0x99F, 0xBBB};

// The colour memory's attribute bits.
constexpr std::uint8_t kBlink = 0x10, kReverse = 0x20, kHighlight = 0x40, kUnderline = 0x80;

// The bits of a VIC-II's registers that do not exist, which read as ones.
std::uint8_t unused_bits(int reg) {
  switch (reg) {
  case 0x16: return 0xC0;
  case 0x18: return 0x01;
  case 0x19: return 0x70;
  case 0x1A: return 0xF0;
  default: return reg >= 0x20 && reg <= 0x2E ? 0xF0 : 0x00;
  }
}

} // namespace

Vic3::Vic3(bool pal)
    : pal_(pal), early_(2 * static_cast<std::size_t>(kMaxRows) * kWidth),
      late_(2 * static_cast<std::size_t>(kMaxRows) * kWidth) {
  build_slots();
  reset();
}

// The memory cycles of a line. The first 390 counts (388 in PAL) last two clocks and the others one, so in memory
// cycles a cell lasts four in the picture and two in the retrace.
void Vic3::build_slots() {
  const int slow_counts = pal_ ? 388 : 390;
  // the memory cycle, from the start of our line, in which a count ends
  const auto slot_of = [&](int count) {
    const int from_line_change = (count - kLineChange + kCounts) % kCounts;
    const int before_fast = slow_counts - kLineChange;
    const int fast = kCounts - slow_counts;
    int clocks = 0;
    if (from_line_change < before_fast) {
      clocks = from_line_change * 2;
    } else if (from_line_change < before_fast + fast) {
      clocks = before_fast * 2 + (from_line_change - before_fast);
    } else {
      clocks = before_fast * 2 + fast + (from_line_change - before_fast - fast) * 2;
    }
    return clocks / kClocksPerCycle;
  };
  slots_[0].event = Event::LineStart;
  const int first_sprite_slot = slot_of(kSpriteFetch);
  for (int sprite = 0; sprite < 8; ++sprite) {
    const auto first = static_cast<std::size_t>(first_sprite_slot + 4 * sprite);
    slots_[first].event = Event::SpriteFetch;
    slots_[first].argument = static_cast<std::uint8_t>(sprite);
    for (std::size_t i = 0; i < 4; ++i) {
      slots_[first + i].sprite = static_cast<std::int8_t>(sprite);
    }
  }
  constexpr std::size_t kRefreshCycles = 6;
  for (std::size_t i = 0; i < kRefreshCycles; ++i) {
    slots_[static_cast<std::size_t>(first_sprite_slot) + 32 + i].refresh = true;
  }
  slots_[kRetraceSpritesSlot].event = Event::SpritesInRetrace;
  for (int number = 0; number < kGroups; ++number) {
    auto& slot = slots_[static_cast<std::size_t>(kFirstPictureSlot + kSlotsPerGroup * number)];
    slot.event = Event::Group;
    slot.argument = static_cast<std::uint8_t>(number);
  }
  for (int cycle = 0; cycle < kColumns * kSlotsPerGroup; ++cycle) {
    slots_[static_cast<std::size_t>(kFirstPictureSlot + kSlotsPerGroup * kFirstFetchGroup + cycle)].cell_cycle =
        static_cast<std::int8_t>(cycle % kSlotsPerGroup);
  }
  slots_[kLineEndSlot].event = Event::LineEnd;
  for (int number = 0; number < kSlowCycles; ++number) {
    auto& slot = slots_[static_cast<std::size_t>(slot_of(number * kDotsPerCell + kDotsPerCell - 1))];
    slot.slow = true;
    slot.slow_in_picture = number >= kFirstFetchGroup && number < kFirstFetchGroup + kColumns;
    const int sprite = (number - kFirstSpriteSlowCycle) / 2;
    slot.slow_sprite = static_cast<std::int8_t>(number >= kFirstSpriteSlowCycle && sprite < 8 ? sprite : -1);
  }
}

void Vic3::power_on() {
  palette_.fill(0);
  reset();
}

void Vic3::reset() {
  registers_.fill(0);
  registers_[kKey] = 0xFF;
  interrupts_ = sprite_collision_ = data_collision_ = pen_x_ = pen_y_ = 0;
  pen_taken_ = false;
  new_mode_ = key_first_ = false;
  clock_ = 0;
  raster_ = 0;
  row_ = -1;
  field_ = 0;
  frame_done_ = false;
  interlaced_ = false;
  used_1280_ = false;
  blink_fields_ = 0;
  blink_on_ = true;
  enabled_ = display_ = false;
  cell_row_ = 7;
  cell_base_ = 0;
  border_ = border_vertical_ = true;
  sprites_ = {};
  line_.fill(0);
  group_.fill(0);
  latch_modes();
  first_raster_ = pal_ ? kPalFirstRaster : kNtscFirstRaster;
  last_raster_ = pal_ ? kPalLastRaster : kNtscLastRaster;
  shift_ = 0;
  rebuild_colours();
}

// ---- colours ----

void Vic3::rebuild_colours() {
  for (std::size_t i = 0; i < colours_.size(); ++i) {
    std::uint16_t colour = i < kRomColours.size() && !palette_ram_ ? kRomColours[i] : palette_[i];
    if ((mode_ & kMono) != 0) {
      const int luma = (30 * (colour >> 8) + 59 * ((colour >> 4) & 15) + 11 * (colour & 15) + 50) / 100;
      colour = static_cast<std::uint16_t>(luma * 0x111);
    }
    colours_[i] = colour;
  }
}

void Vic3::write_palette(int component, int index, std::uint8_t value) {
  const int shift = 8 - 4 * component;
  auto& colour = palette_[static_cast<std::size_t>(index & 0xFF)];
  colour = static_cast<std::uint16_t>((colour & ~(0x0F << shift)) | (value & 0x0F) << shift);
  rebuild_colours();
}

void Vic3::latch_modes() {
  const bool palette_ram = (registers_[kControlA] & kPaletteRam) != 0;
  if (mode_ != registers_[kControlB] || palette_ram_ != palette_ram) {
    mode_ = registers_[kControlB];
    palette_ram_ = palette_ram;
    rebuild_colours();
  }
}

// ---- the clock ----

void Vic3::tick() {
  const Slot& slot = slots_[static_cast<std::size_t>(clock_ / kClocksPerCycle)];
  switch (slot.event) {
  case Event::None: break;
  case Event::LineStart: line_start(); break;
  case Event::SpriteFetch: fetch_sprite(slot.argument); break;
  case Event::SpritesInRetrace:
    for (int number = kFirstRetraceGroup; number <= kLastRetraceGroup; ++number) {
      std::array<std::uint8_t, 8> masks{};
      std::array<std::uint16_t, 8> colours{};
      sprite_dots(number * kDotsPerCell, masks, colours);
    }
    break;
  case Event::Group: group(slot.argument); break;
  case Event::LineEnd: line_end(); break;
  }
  const int cell_cycle = slot.cell_cycle;
  const int fetches = cell_cycle >= 0 || slot.slow_in_picture ? fetches_per_cell() : 0;
  fast_cycle_ = !slot.refresh && (slot.sprite < 0 || !sprites_[static_cast<std::size_t>(slot.sprite)].dma) &&
                (cell_cycle < 0 || cell_cycle >= fetches);
  // two of a cell's four cycles are enough for the slow processor
  slow_cycle_ = slot.slow &&
                (slot.slow_sprite < 0 || !sprites_[static_cast<std::size_t>(slot.slow_sprite)].dma) &&
                (!slot.slow_in_picture || fetches <= 2);
  const int cycle = clock_ / kClocksPerCycle - kFirstPictureSlot;
  if (row_ >= 0 && cycle >= 0 && cycle < kGroups * kSlotsPerGroup) {
    output(cycle);
  }
  clock_ += kClocksPerCycle;
  if (clock_ >= clocks_per_line()) {
    clock_ -= clocks_per_line();
  }
}

// How many of a cell's four cycles the picture takes.
int Vic3::fetches_per_cell() const {
  if (!display_) {
    return 0;
  }
  const bool wide = (mode_ & kH640) != 0;
  if ((mode_ & kBitplanes) == 0) {
    return wide ? 4 : 2;
  }
  const std::uint8_t planes = registers_[kPlaneEnable];
  int pairs = 0;
  for (int pair = 0; pair < (wide ? 2 : 4); ++pair) {
    pairs += (planes >> (2 * pair) & 3) != 0 ? 1 : 0;
  }
  return wide ? 2 * pairs : pairs;
}

bool Vic3::bad_line() const {
  return enabled_ && raster_ >= kDisplayEnableLine && raster_ <= kLastBadLine &&
         (raster_ & 7) == (registers_[kControl1] & 7);
}

void Vic3::line_start() {
  const int lines = lines_per_field() + (interlaced_ ? field_ : 0);
  ++raster_;
  if (raster_ >= lines) {
    raster_ = 0;
    cell_base_ = 0;
    pen_taken_ = false;
  }
  if (raster_ == last_raster_) {
    end_field();
  }
  const int row = (raster_ - first_raster_ + lines_per_field()) % lines_per_field();
  row_ = row < rows() && raster_ < lines_per_field() ? row : -1;
  if (raster_ == raster_compare()) {
    raise(kRasterInterrupt);
  }
  if (raster_ == kDisplayEnableLine) {
    enabled_ = (registers_[kControl1] & kDisplayEnable) != 0;
  }
  vertical_border();
  line_.fill(kFromRegister | kBackground0);
  if (row_ >= 0 && shift_ != 0) {
    std::ranges::fill(std::span(early_).subspan(row_offset(field_, row_), kWidth), std::uint16_t{0});
    std::ranges::fill(std::span(late_).subspan(row_offset(field_, row_), kWidth), std::uint16_t{0});
  }
}

void Vic3::end_field() {
  frame_done_ = true;
  shown_interlaced_ = interlaced_;
  shown_1280_ = used_1280_;
  used_1280_ = false;
  interlaced_ = (registers_[kControlB] & kInterlace) != 0;
  field_ = interlaced_ ? field_ ^ 1 : 0;
  // The position registers move the sync pulses, so the picture goes the other way.
  const int lines = lines_per_field();
  const int down = static_cast<std::int8_t>(registers_[kVerticalPosition]);
  first_raster_ = ((pal_ ? kPalFirstRaster : kNtscFirstRaster) + down + lines) % lines;
  last_raster_ = ((pal_ ? kPalLastRaster : kNtscLastRaster) + down + lines) % lines;
  shift_ = 2 * static_cast<std::int8_t>(registers_[kHorizontalPosition]);
  constexpr int kBlinkFields = 30;  // about one flash a second
  if (++blink_fields_ >= kBlinkFields) {
    blink_fields_ = 0;
    blink_on_ = !blink_on_;
  }
}

void Vic3::vertical_border() {
  const bool rows25 = (registers_[kControl1] & k25Rows) != 0;
  if (raster_ == (rows25 ? kBottom25 : kBottom24)) {
    border_vertical_ = true;
  } else if (raster_ == (rows25 ? kTop25 : kTop24) && (registers_[kControl1] & kDisplayEnable) != 0) {
    border_vertical_ = false;
  }
}

void Vic3::line_end() {
  const bool bad = bad_line();
  if (cell_row_ == 7) {
    if (display_) {
      cell_base_ = static_cast<std::uint16_t>(cell_base_ + ((mode_ & kH640) != 0 ? 2 * kColumns : kColumns));
    }
    display_ = bad;
    latch_modes();
  }
  if (display_) {
    cell_row_ = static_cast<std::uint8_t>((cell_row_ + 1) & 7);
  }
  // the sprites that start on the next line
  for (std::size_t i = 0; i < sprites_.size(); ++i) {
    auto& sprite = sprites_[i];
    const int bit = 1 << i;
    const bool expanded = (registers_[kSpriteExpandY] & bit) != 0;
    if (!expanded) {
      sprite.expand_flip = true;
    } else if (sprite.dma) {
      sprite.expand_flip = !sprite.expand_flip;
    }
    if (!sprite.dma && (registers_[kSpriteEnable] & bit) != 0 && registers_[2 * i + 1] == (raster_ & 0xFF)) {
      sprite.dma = true;
      sprite.row = 0;
      sprite.expand_flip = !expanded;
    }
  }
}

// ---- memory ----

// The video bank's 16K, with the character ROM where the C64 has it.
std::uint8_t Vic3::fetch(unsigned address) const {
  const unsigned full = static_cast<unsigned>(bank_) << 14 | (address & 0x3FFF);
  if (bus_.cartridge != nullptr) {
    if ((full & 0x3000) == 0x3000) {
      return bus_.cartridge[0x1000 | (full & 0x0FFF)];
    }
  } else if ((full & 0x7000) == 0x1000) {
    return bus_.characters[full & 0x0FFF];
  }
  return bus_.bank0[full];
}

unsigned Vic3::matrix_address() const {
  const unsigned pointer = registers_[kMemory] >> 4;
  return (mode_ & kH640) != 0 ? (pointer & ~1u) << 10 : pointer << 10;
}

// ---- sprites ----

void Vic3::fetch_sprite(int number) {
  auto& sprite = sprites_[static_cast<std::size_t>(number)];
  sprite.armed = false;
  sprite.remaining = 0;
  if (!sprite.dma) {
    return;
  }
  const unsigned pointers = matrix_address() + ((mode_ & kH640) != 0 ? 0x7F8u : 0x3F8u);
  const unsigned block = static_cast<unsigned>(fetch(pointers + static_cast<unsigned>(number))) << 6;
  sprite.data = static_cast<std::uint32_t>(fetch(block | sprite.row) << 16 | fetch(block | (sprite.row + 1u)) << 8 |
                                           fetch(block | (sprite.row + 2u)));
  sprite.armed = true;
}

// Eight dots of the sprites from a horizontal count: which sprites have a dot at each, and the front one's colour.
void Vic3::sprite_dots(int first_count, std::array<std::uint8_t, 8>& masks, std::array<std::uint16_t, 8>& colours) {
  for (std::size_t i = sprites_.size(); i-- > 0;) {  // sprite 0 last, in front
    auto& sprite = sprites_[i];
    if (!sprite.armed && sprite.remaining == 0) {
      continue;
    }
    const int bit = 1 << i;
    const int left = registers_[2 * i] | ((registers_[0x10] & bit) != 0 ? 0x100 : 0);
    const bool multicolour = (registers_[kSpriteMulticolour] & bit) != 0;
    for (int dot = 0; dot < kDotsPerCell; ++dot) {
      if (sprite.armed && first_count + dot == left) {
        sprite.armed = false;
        sprite.wide = (registers_[kSpriteExpandX] & bit) != 0;
        sprite.remaining = sprite.wide ? 48 : 24;
      }
      if (sprite.remaining == 0) {
        continue;
      }
      const int position = sprite.wide ? (48 - sprite.remaining) / 2 : 24 - sprite.remaining;
      --sprite.remaining;
      int source = 0;  // the register with the colour
      if (multicolour) {
        switch (sprite.data >> (22 - (position & ~1)) & 3) {
        case 0: break;
        case 1: source = kSpriteMulticolour0; break;
        case 2: source = kSpriteColour + static_cast<int>(i); break;
        default: source = kSpriteMulticolour1; break;
        }
      } else if ((sprite.data >> (23 - position) & 1) != 0) {
        source = kSpriteColour + static_cast<int>(i);
      }
      if (source != 0) {
        const auto at = static_cast<std::size_t>(dot);
        masks[at] = static_cast<std::uint8_t>(masks[at] | bit);
        colours[at] = static_cast<std::uint16_t>(kFromRegister | source);
      }
    }
  }
}

void Vic3::collide(std::uint8_t& latch, std::uint8_t mask, std::uint8_t interrupt) {
  if (latch == 0) {
    raise(interrupt);
  }
  latch = static_cast<std::uint8_t>(latch | mask);
}

// ---- the picture ----

// Eight dots: the cell drawn into the line some time ago, the sprites and the border.
void Vic3::group(int number) {
  const int first_count = number * kDotsPerCell;
  if (number == kFirstFetchGroup) {
    if (bad_line()) {
      cell_row_ = 0;
      display_ = true;
    }
    for (auto& sprite : sprites_) {
      if (sprite.dma && sprite.expand_flip) {
        sprite.row = static_cast<std::uint8_t>(sprite.row + 3);
        if (sprite.row >= kSpriteRowEnd) {
          sprite.dma = false;
        }
      }
    }
  }
  std::copy_n(line_.begin() + 2 * first_count, group_.size(), group_.begin());

  std::array<std::uint8_t, 8> masks{};
  std::array<std::uint16_t, 8> colours{};
  sprite_dots(first_count, masks, colours);
  for (std::size_t dot = 0; dot < masks.size(); ++dot) {
    const std::uint8_t mask = masks[dot];
    if (mask == 0) {
      continue;
    }
    if ((mask & (mask - 1)) != 0) {
      collide(sprite_collision_, mask, kSpriteInterrupt);
    }
    auto* half_dots = &group_[2 * dot];
    if (((half_dots[0] | half_dots[1]) & kForeground) != 0) {
      collide(data_collision_, mask, kDataInterrupt);
    }
    const bool behind = (registers_[kSpritePriority] & mask & -mask) != 0;
    for (int half = 0; half < 2; ++half) {
      if (!behind || (half_dots[half] & kForeground) == 0) {
        half_dots[half] = colours[dot];
      }
    }
  }

  const bool columns40 = (registers_[kControl2] & k40Columns) != 0;
  const int left = columns40 ? kLeft40 : kLeft38;
  const int right = columns40 ? kRight40 : kRight38;
  for (int dot = 0; dot < kDotsPerCell; ++dot) {
    if (first_count + dot == right) {
      border_ = true;
    } else if (first_count + dot == left) {
      vertical_border();
      if (!border_vertical_) {
        border_ = false;
      }
    }
    if (border_) {
      const auto at = static_cast<std::size_t>(2 * dot);
      group_[at] = group_[at + 1] = kFromRegister | kBorder;
    }
  }
  const int cell = number - kFirstFetchGroup;
  if (cell >= 0 && cell < kColumns && !border_vertical_) {
    fetch_cell(cell);
  }
}

// Four half dots of the picture: their colours as the registers and the palette are at this moment.
void Vic3::output(int cycle) {
  const std::size_t offset = row_offset(field_, row_);
  const auto from = static_cast<std::size_t>(cycle % kSlotsPerGroup * kClocksPerCycle);
  int last = -1; // the code before, with its colours
  bool multiplexed = false;
  auto early = colours_[0], late = colours_[0];
  for (int i = 0; i < kClocksPerCycle; ++i) {
    const std::uint16_t code = group_[from + static_cast<std::size_t>(i)];
    if (code != last) {
      last = code;
      int index = (code & kFromRegister) != 0 ? registers_[static_cast<std::size_t>(code & 0x3F)] & 0x0F : code & 0xFF;
      if ((code & kHighlighted) != 0) {
        index += 16;
      }
      multiplexed = (code & kMultiplexed) != 0;
      early = colours_[static_cast<std::size_t>(multiplexed ? index & 0x7F : index)];
      late = multiplexed ? colours_[static_cast<std::size_t>(index | 0x80)] : early;
    }
    const int x = cycle * kClocksPerCycle + i - shift_;
    if (x < 0 || x >= kWidth) {
      continue;
    }
    const std::size_t at = offset + static_cast<std::size_t>(x);
    early_[at] = early;
    late_[at] = late;
    used_1280_ = used_1280_ || multiplexed;
  }
}

void Vic3::fetch_cell(int number) {
  // 80 columns come a dot early: every ROM adds 1 to the scroll with them, and takes it off again for 40.
  const int early = (mode_ & kH640) != 0 ? 1 : 0;
  const int half_dot = 2 * (kDisplayLeft - early + kDotsPerCell * number + (registers_[kControl2] & 7));
  if ((mode_ & kBitplanes) != 0) {
    draw_bitplanes(number, half_dot);
  } else {
    draw_characters(number, half_dot);
  }
}

// A byte's eight dots, each `step` half dots wide.
void Vic3::draw_byte(int half_dot, int step, std::uint8_t bits, std::uint16_t on, std::uint16_t off) {
  auto* out = line_.data() + half_dot;
  const auto draw = [&](auto width) { // the usual widths known to the compiler
    for (int bit = 7; bit >= 0; --bit) {
      out = std::fill_n(out, static_cast<int>(width), (bits >> bit & 1) != 0 ? on : off);
    }
  };
  switch (step) {
  case 1: draw(std::integral_constant<int, 1>{}); break;
  case 2: draw(std::integral_constant<int, 2>{}); break;
  case 4: draw(std::integral_constant<int, 4>{}); break;
  default: draw(step); break;
  }
}

void Vic3::draw_pairs(int half_dot, int step, std::uint8_t bits, const std::array<std::uint16_t, 4>& colours) {
  auto out = line_.begin() + half_dot;
  for (int shift = 6; shift >= 0; shift -= 2) {
    const auto pair = static_cast<std::size_t>(bits >> shift & 3);
    out = std::fill_n(out, 2 * step,
                      static_cast<std::uint16_t>(colours[pair] | (pair >= 2 ? kForeground : std::uint16_t{0})));
  }
}

// Blink works on the other attributes if there are any, and on the image itself if there are none.
Vic3::Image Vic3::attributed(std::uint8_t bits, std::uint8_t attributes) const {
  Image image{bits, 0};
  if ((attributes & kBlink) != 0 && !blink_on_) {
    if ((attributes & (kReverse | kHighlight | kUnderline)) == 0) {
      image.bits = 0;
    }
    return image;
  }
  if ((attributes & kUnderline) != 0 && cell_row_ == 7) {
    image.bits = 0xFF;
  }
  if ((attributes & kReverse) != 0) {
    image.bits = static_cast<std::uint8_t>(~image.bits);
  }
  if ((attributes & kHighlight) != 0) {
    image.highlight = kHighlighted;
  }
  return image;
}

// The VIC-II's modes, one character a cell or, in 80 columns, two half as wide.
void Vic3::draw_characters(int cell, int half_dot) {
  const bool wide = (mode_ & kH640) != 0;
  const bool attributes = (mode_ & kAttributes) != 0;
  const bool bitmap = (registers_[kControl1] & kBitmap) != 0;
  const bool extended = (registers_[kControl1] & kExtendedColour) != 0;
  const bool multicolour = (registers_[kControl2] & kMulticolour) != 0;
  const int step = wide ? 1 : 2;
  const std::uint8_t memory = registers_[kMemory];
  for (int part = 0; part < (wide ? 2 : 1); ++part, half_dot += 8) {
    const unsigned character = (cell_base_ + static_cast<unsigned>(wide ? 2 * cell + part : cell)) & (wide ? 0x7FF : 0x3FF);
    std::uint8_t matrix = 0;
    std::uint8_t colour = 0;
    std::uint8_t bits = 0;
    if (!display_) {
      bits = fetch(extended ? 0x39FF : 0x3FFF);
    } else {
      matrix = fetch(matrix_address() | character);
      colour = bus_.bank1[0xF800 | character];
      if (bitmap) {
        const unsigned offset = character * 8 + cell_row_;
        if (wide) {
          // 32K video banks: the character base's top bit is the half
          bits = bus_.bank0[static_cast<unsigned>(bank_ & 2) << 14 | static_cast<unsigned>(memory & 0x08) << 11 |
                            (offset & 0x3FFF)];
        } else {
          bits = fetch(static_cast<unsigned>(memory & 0x08) << 10 | (offset & 0x1FFF));
        }
      } else {
        bits = fetch(static_cast<unsigned>(memory & 0x0E) << 10 |
                     static_cast<unsigned>(extended ? matrix & 0x3F : matrix) << 3 | cell_row_);
      }
    }
    Image image{bits, 0};
    if (attributes && display_) {
      image = attributed(bits, colour);
    }
    const auto with_highlight = [&](int code) { return static_cast<std::uint16_t>(code | image.highlight); };
    const auto from_register = [&](int reg) { return with_highlight(kFromRegister | reg); };
    if (extended && (bitmap || multicolour)) {  // no such mode: black, though its dots still collide
      if (multicolour) {
        draw_pairs(half_dot, step, image.bits, {});
      } else {
        draw_byte(half_dot, step, image.bits, kForeground, 0);
      }
    } else if (bitmap && multicolour) {
      draw_pairs(half_dot, step, image.bits,
                 {from_register(kBackground0), with_highlight(matrix >> 4), with_highlight(matrix & 15),
                  with_highlight(colour & 15)});
    } else if (bitmap) {
      draw_byte(half_dot, step, image.bits, static_cast<std::uint16_t>(with_highlight(matrix >> 4) | kForeground),
                with_highlight(matrix & 15));
    } else if (multicolour && (colour & 8) != 0) {
      draw_pairs(half_dot, step, image.bits,
                 {from_register(kBackground0), from_register(kBackground0 + 1), from_register(kBackground0 + 2),
                  with_highlight(colour & 7)});
    } else {
      const int background = kBackground0 + (extended ? matrix >> 6 : 0);
      const int foreground = multicolour ? colour & 7 : colour & 15;
      draw_byte(half_dot, step, image.bits, static_cast<std::uint16_t>(with_highlight(foreground) | kForeground),
                from_register(background));
    }
  }
}

// Where in its bank a bitplane starts, for the even or the odd field's lines.
unsigned Vic3::plane_base(int plane, bool odd, bool wide) const {
  const std::uint8_t pointers = registers_[static_cast<std::size_t>(kPlaneAddress + plane)];
  const unsigned pages = (odd ? pointers >> 5 : pointers >> 1) & 7u;
  return (wide ? pages & 6u : pages) << 13;
}

void Vic3::draw_bitplanes(int cell, int half_dot) {
  const bool wide = (mode_ & kH640) != 0;
  const bool odd = interlaced_ && (mode_ & kV400) != 0 && field_ == 1;
  const bool attributes = (mode_ & kAttributes) != 0;
  const int planes = wide ? 4 : 8;
  const int step = wide ? 1 : 2;
  const auto multiplexed = static_cast<std::uint16_t>((mode_ & kH1280) != 0 ? kMultiplexed : 0);
  const std::uint8_t enabled = registers_[kPlaneEnable];
  const std::uint8_t complement = registers_[kPlaneComplement];
  for (int part = 0; part < (wide ? 2 : 1); ++part, half_dot += 8) {
    const unsigned character = cell_base_ + static_cast<unsigned>(wide ? 2 * cell + part : cell);
    const unsigned offset = (character * 8 + cell_row_) & (wide ? 0x3FFF : 0x1FFF);
    std::array<std::uint8_t, 8> bytes{};
    if (display_) {
      const auto plane_byte = [&](int plane) {
        return ((plane & 1) != 0 ? bus_.bank1 : bus_.bank0)[plane_base(plane, odd, wide) | offset];
      };
      for (int plane = 0; plane < planes; ++plane) {
        if ((enabled & (1 << plane)) != 0) {
          bytes[static_cast<std::size_t>(plane)] = plane_byte(plane);
        }
      }
      if (attributes) {  // bitplane 3's cells are bitplane 2's attributes
        bytes[2] = attributed(bytes[2], plane_byte(3)).bits;
      }
    }
    auto out = line_.begin() + half_dot;
    for (int bit = 7; bit >= 0; --bit) {
      int index = 0;
      for (int plane = 0; plane < planes; ++plane) {
        index |= (bytes[static_cast<std::size_t>(plane)] >> bit & 1) << plane;
      }
      index ^= complement;
      constexpr int kForegroundPlane = 0x04;
      const int code = index | multiplexed | ((index & kForegroundPlane) != 0 ? kForeground : 0);
      out = std::fill_n(out, step, static_cast<std::uint16_t>(code));
    }
  }
}

std::uint32_t Vic3::translated_address(int plane) const {
  const bool wide = (mode_ & kH640) != 0;
  const bool lines400 = (mode_ & kV400) != 0;
  const unsigned x = registers_[kPlaneX] & 0x7F;
  const unsigned full_y = registers_[kPlaneY] | static_cast<unsigned>(registers_[kPlaneX] & 0x80) << 1;
  const bool odd = lines400 && (full_y & 1) != 0;
  const unsigned y = lines400 ? full_y >> 1 : full_y & 0xFF;
  const unsigned offset = ((y >> 3) * (wide ? 80 : 40) + x) * 8 + (y & 7);
  return static_cast<std::uint32_t>(plane & 1) << 16 | plane_base(plane, odd, wide) |
         (offset & (wide ? 0x3FFF : 0x1FFF));
}

// ---- registers ----

std::uint8_t Vic3::peek(int reg) const {
  reg &= new_mode_ ? 0x7F : 0x3F;
  if (reg >= kKey && (!new_mode_ || reg == kKey || reg > kVerticalPosition)) {
    return 0xFF;
  }
  switch (reg) {
  case kControl1: return static_cast<std::uint8_t>((registers_[kControl1] & 0x7F) | (raster_ & 0x100) >> 1);
  case kRaster: return static_cast<std::uint8_t>(raster_);
  case 0x13: return pen_x_;
  case 0x14: return pen_y_;
  case kInterrupts: return static_cast<std::uint8_t>(interrupts_ | unused_bits(reg) | (irq() ? 0x80 : 0));
  case kSpriteCollision: return sprite_collision_;
  case kDataCollision: return data_collision_;
  default: return static_cast<std::uint8_t>(registers_[static_cast<std::size_t>(reg)] | unused_bits(reg));
  }
}

std::uint8_t Vic3::read(int reg) {
  const std::uint8_t value = peek(reg);
  reg &= new_mode_ ? 0x7F : 0x3F;
  if (reg == kSpriteCollision) {
    sprite_collision_ = 0;
  } else if (reg == kDataCollision) {
    data_collision_ = 0;
  }
  return value;
}

void Vic3::write(int reg, std::uint8_t value) {
  constexpr std::uint8_t kKeyFirst = 0xA5, kKeySecond = 0x96;
  reg &= new_mode_ ? 0x7F : 0x3F;
  if (reg == kKey) {
    new_mode_ = key_first_ && value == kKeySecond;
    key_first_ = value == kKeyFirst;
    return;
  }
  if (reg > kVerticalPosition || (reg > kKey && !new_mode_)) {
    return;
  }
  const int compare = raster_compare();
  switch (reg) {
  case 0x13:
  case 0x14:
  case kSpriteCollision:
  case kDataCollision: return;
  case kInterrupts: interrupts_ = static_cast<std::uint8_t>(interrupts_ & ~value & 0x0F); return;
  default: registers_[static_cast<std::size_t>(reg)] = value; break;
  }
  if (reg == kSpriteExpandY) {
    for (std::size_t i = 0; i < sprites_.size(); ++i) {
      if ((value & (1 << i)) == 0) {
        sprites_[i].expand_flip = true;
      }
    }
  }
  if (reg == kControl1) {
    if (raster_ == kDisplayEnableLine && (value & kDisplayEnable) != 0) {
      enabled_ = true;
    }
    if (bad_line()) {
      display_ = true;
    }
  }
  if ((reg == kControl1 || reg == kRaster) && raster_compare() != compare && raster_compare() == raster_) {
    raise(kRasterInterrupt);
  }
}

void Vic3::set_light_pen(bool high) {
  if (pen_high_ && !high && !pen_taken_) {
    pen_taken_ = true;
    const int dots = (clock_ / kClocksPerCycle - kFirstPictureSlot) * 2;
    pen_x_ = static_cast<std::uint8_t>(std::max(dots, 0) / 2);
    pen_y_ = static_cast<std::uint8_t>(raster_);
    raise(kPenInterrupt);
  }
  pen_high_ = high;
}

// ---- savestates ----

void Vic3::sync_state(emu::StateArchive& ar) {
  ar.section("Vic3", 1, [&] {
    ar.sync("bank", bank_);
    ar.sync_array("registers", std::span(registers_));
    ar.sync("interrupts", interrupts_);
    ar.sync("sprite_collision", sprite_collision_);
    ar.sync("data_collision", data_collision_);
    ar.sync("pen_x", pen_x_);
    ar.sync("pen_y", pen_y_);
    ar.sync("pen_high", pen_high_);
    ar.sync("pen_taken", pen_taken_);
    ar.sync("new_mode", new_mode_);
    ar.sync("key_first", key_first_);
    ar.sync_array("palette", std::span(palette_));
    ar.sync("clock", clock_);
    ar.sync("raster", raster_);
    ar.sync("row", row_);
    ar.sync("field", field_);
    ar.sync("first_raster", first_raster_);
    ar.sync("last_raster", last_raster_);
    ar.sync("shift", shift_);
    ar.sync("interlaced", interlaced_);
    ar.sync("frame_done", frame_done_);
    ar.sync("fast_cycle", fast_cycle_);
    ar.sync("slow_cycle", slow_cycle_);
    ar.sync("blink_fields", blink_fields_);
    ar.sync("blink_on", blink_on_);
    ar.sync("mode", mode_);
    ar.sync("palette_ram", palette_ram_);
    ar.sync("enabled", enabled_);
    ar.sync("display", display_);
    ar.sync("cell_row", cell_row_);
    ar.sync("cell_base", cell_base_);
    ar.sync("border", border_);
    ar.sync("border_vertical", border_vertical_);
    for (auto& sprite : sprites_) {
      ar.sync("dma", sprite.dma);
      ar.sync("expand_flip", sprite.expand_flip);
      ar.sync("armed", sprite.armed);
      ar.sync("wide", sprite.wide);
      ar.sync("row", sprite.row);
      ar.sync("data", sprite.data);
      ar.sync("remaining", sprite.remaining);
    }
    ar.sync_array("line", std::span(line_));
    ar.sync_array("group", std::span(group_));
    ar.sync("used_1280", used_1280_);
    ar.sync("shown_1280", shown_1280_);
    ar.sync("shown_interlaced", shown_interlaced_);
    // The next interlaced picture still has the last field in it.
    if (interlaced_ || shown_interlaced_) {
      ar.sync_array("early", std::span(early_));
      if (used_1280_ || shown_1280_) {
        ar.sync_array("late", std::span(late_));
      }
    }
  });
  if (ar.is_reading()) {
    rebuild_colours();
  }
}

} // namespace vitrine::devices
