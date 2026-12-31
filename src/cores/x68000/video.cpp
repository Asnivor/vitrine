// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald, Carl
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/x68k_crtc.cpp and x68k_v.cpp (the CRTC's VRAM access modes, what counts as
// transparent, and the backdrop)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/video.h"

#include <algorithm>
#include <cstring>

namespace vitrine::cores::x68000 {
namespace {

constexpr int kGraphicPixels = 512 * 512;
constexpr int kTextPlaneWords = 0x10000;
constexpr std::uint32_t kBlack = 0xFF000000;

// CRTC registers.
constexpr int kHTotal = 0;
constexpr int kHSyncEnd = 1;
constexpr int kHStart = 2;
constexpr int kHEnd = 3;
constexpr int kVTotal = 4;
constexpr int kVStart = 6;
constexpr int kVEnd = 7;
constexpr int kRasterCompare = 9;
constexpr int kTextX = 10;
constexpr int kTextY = 11;
constexpr int kGraphicX = 12;
constexpr int kMode = 20;
constexpr int kTextAccess = 21;
constexpr int kRasterCopy = 22;
constexpr int kTextMask = 23;
constexpr std::uint32_t kOperationPort = 0x480;
// How long before H-sync the raster counter steps, in dots: 3.5 characters, measured.
constexpr int kCountLead = 28;
// The operation port.
constexpr int kCapture = 0x01;
constexpr int kFastClear = 0x02;
constexpr int kCopyRasters = 0x08;
// R20.
constexpr int kTextBuffer = 0x1000;
constexpr int kGraphicBuffer = 0x0800;
constexpr int kBigScreen = 0x0400;
// The video controller's R2.
constexpr int kSpritesOn = 0x0040;
constexpr int kTextOn = 0x0020;
constexpr int kBigGraphicsOn = 0x0010;
constexpr int kMixText = 0x0100;
constexpr int kMixGraphics = 0x0200;
constexpr int kAreaByBasePage = 0x0400;
constexpr int kSemiTransparent = 0x0800;
constexpr int kEffectsOn = 0x1000;
constexpr int kMixTextZero = 0x4000;
// What draw_graphics says of a pixel.
constexpr std::uint8_t kOpaque = 1;
constexpr std::uint8_t kMixBelow = 2;
constexpr std::uint8_t kOnTop = 4;

// The displayed part's usual start, in clocks from the start of horizontal sync: R02 = 1Ch, 11h and 06h at 2, 3 and 6
// clocks a dot, and 05h and 00h at 4 and 8 clocks of the slower oscillator (Inside X68000's table of standard screens).
constexpr int kStart31 = 528;
constexpr int kStart15 = 320;
constexpr int kBorderX = 48;
constexpr int kBorderY = 16;

void merge(std::uint16_t& target, std::uint16_t value, std::uint16_t mask) {
  target = static_cast<std::uint16_t>((target & ~mask) | (value & mask));
}

// Each bit of a byte spread to a nibble, the top bit to the top nibble.
constexpr std::array<std::uint32_t, 256> kSpread = [] {
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t byte = 0; byte < 256; ++byte) {
    for (int bit = 0; bit < 8; ++bit) {
      table[byte] |= ((byte >> bit) & 1) << (bit * 4);
    }
  }
  return table;
}();

// A colour is GGGGGRRRRRBBBBBI, I the lowest bit of all three guns; the contrast scales the lot.
constexpr std::array<std::array<std::uint8_t, 64>, 16> kLevels = [] {
  std::array<std::array<std::uint8_t, 64>, 16> table{};
  for (int contrast = 0; contrast < 16; ++contrast) {
    for (int level = 0; level < 64; ++level) {
      table[static_cast<std::size_t>(contrast)][static_cast<std::size_t>(level)] =
          static_cast<std::uint8_t>((level * 255 * contrast + 63 * 15 / 2) / (63 * 15));
    }
  }
  return table;
}();

// Half of each, gun by gun; the partner's I bit is kept and the base's isn't (Inside X68000 p. 209).
std::uint16_t mix(std::uint16_t base, std::uint16_t partner) {
  return static_cast<std::uint16_t>(((base & 0xF7BC) >> 1) + ((partner & 0xF7BC) >> 1) + (base & partner & 0x0842) +
                                    (partner & 1));
}

} // namespace

Video::Video()
    : graphics_(kGraphicPixels), text_(4 * kTextPlaneWords), sprite_memory_(0x4000),
      picture_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) {
  reset();
}

void Video::reset() {
  // The registers' power-on values aren't documented: the 768 x 512 screen's, so that the MFP sees a sensible field
  // rate before the IPL ROM sets them.
  constexpr std::array<std::uint16_t, 9> kStandard{0x89, 0x0E, 0x1C, 0x7C, 0x237, 0x05, 0x28, 0x228, 0x1B};
  registers_.fill(0);
  std::copy(kStandard.begin(), kStandard.end(), registers_.begin());
  registers_[kMode] = 0x16;
  controls_.fill(0);
  operation_ = 0;
  half_clocks_ = false;
  clearing_ = false;
  sprite_registers_[0x400 + kBgControl] = 0;
}

int Video::dot_divider() const {
  const int width = registers_[kMode] & 3;
  if (!scans_31khz()) {
    return width == 0 ? 8 : width == 1 ? 4 : 2;
  }
  if (half_clocks_) {
    return width == 0 ? 8 : width == 1 ? 4 : 2;
  }
  return width == 0 ? 6 : width == 1 ? 3 : 2;
}

std::int64_t Video::dots_to_ticks(int dots) const {
  return (dots * divider_ * kTicksPerSecond + line_fraction_) / oscillator();
}

std::int64_t Video::line_rate() const {
  return oscillator() * 100 / (((registers_[kHTotal] & 0xFF) + 1) * 8 * dot_divider());
}

void Video::run_to(std::int64_t time) {
  while (next_event_ <= time) {
    switch (phase_) {
    case Phase::LineStart: start_line(); break;
    case Phase::SyncEnd: end_sync(); break;
    case Phase::DisplayStart: start_display(); break;
    case Phase::DisplayEnd: end_display(); break;
    case Phase::Count: count_raster(); break;
    }
  }
}

void Video::start_line() {
  line_time_ = next_event_;
  divider_ = dot_divider();
  line_dots_ = ((registers_[kHTotal] & 0xFF) + 1) * 8;
  display_start_ = std::min(((registers_[kHStart] & 0xFF) + 5) * 8, line_dots_);
  display_end_ = std::clamp(((registers_[kHEnd] & 0xFF) + 5) * 8, display_start_, line_dots_);
  display_end_ = std::min(display_end_, display_start_ + kMaxDots);
  const int start = (registers_[kVStart] & 0x3FF) + 1;
  const int end = registers_[kVEnd] & 0x3FF;
  const bool display = raster_ >= start && raster_ <= end;
  if (display && !vertical_display_ && (operation_ & kFastClear) != 0) {
    clearing_ = true;
  }
  if (!display && vertical_display_ && clearing_) {
    // Interlaced, the clear takes both fields.
    if (!interlaced() || field_ == 1) {
      clearing_ = false;
      operation_ &= static_cast<std::uint16_t>(~kFastClear);
    }
  }
  vertical_display_ = display;
  if ((operation_ & kCopyRasters) != 0) {
    copy_rasters();
  }
  // The sprites found on the last line are drawn for the next, and the line after that is searched.
  std::swap(sprites_ready_, sprites_shown_);
  sprites_shown_any_ = sprites_ready_any_;
  draw_sprites();
  find_sprites(raster_ + 2);
  horizontal_sync_ = true;
  phase_ = Phase::SyncEnd;
  next_event_ = line_time_ + dots_to_ticks(std::min(((registers_[kHSyncEnd] & 0xFF) + 1) * 8, display_start_));
}

void Video::end_sync() {
  horizontal_sync_ = false;
  phase_ = Phase::DisplayStart;
  next_event_ = line_time_ + dots_to_ticks(display_start_);
}

void Video::start_display() {
  drawn_ = 0;
  std::copy_n(sprite_registers_.begin() + 0x400, background_.size(), background_.begin());
  phase_ = Phase::DisplayEnd;
  next_event_ = line_time_ + dots_to_ticks(display_end_);
}

void Video::end_display() {
  if (vertical_display_) {
    draw_to(display_end_ - display_start_);
    emit_line();
    displayed_width_ = display_end_ - display_start_;
    if (clearing_) {
      clear_line();
    }
  }
  phase_ = Phase::Count;
  next_event_ = line_time_ + dots_to_ticks(std::max(display_end_, line_dots_ - kCountLead));
}

// The raster counter steps just before H-sync falls, and the comparison with it. The CRTC has by then taken the next
// line's scroll, so what a raster interrupt's handler writes shows on the line after that one (X68030 Inside/Out
// pp. 58-60).
void Video::count_raster() {
  const std::int64_t numerator = line_dots_ * divider_ * kTicksPerSecond + line_fraction_;
  next_event_ = line_time_ + numerator / oscillator();
  line_fraction_ = numerator % oscillator();
  phase_ = Phase::LineStart;
  ++raster_;
  if (raster_ > (registers_[kVTotal] & 0x3FF)) {
    end_field();
  }
  raster_match_ = raster_ == (registers_[kRasterCompare] & 0x3FF);
  std::copy_n(registers_.begin() + kTextX, scroll_.size(), scroll_.begin());
}

void Video::end_field() {
  raster_ = 0;
  field_ ^= 1;
  ++fields_;
  operation_ &= static_cast<std::uint16_t>(~kCapture);
  // Rows this field didn't scan go dark; an interlaced one's stay for the other field.
  for (std::size_t row = 0; row < row_age_.size(); ++row) {
    if (row_age_[row] == 0) {
      std::fill_n(picture_.begin() + static_cast<std::ptrdiff_t>(row) * kWidth, kWidth, kBlack);
    }
    if (row_age_[row] >= 0) {
      --row_age_[row];
    }
  }
}

bool Video::interlaced() const {
  const int height = registers_[kMode] >> 2 & 3;
  return scans_31khz() ? height > 1 : height != 0;
}

// The line of VRAM a raster shows, before scrolling.
int Video::screen_line(int raster) const {
  const int line = raster - (registers_[kVStart] & 0x3FF) - 1;
  const int height = registers_[kMode] >> 2 & 3;
  if (scans_31khz()) {
    // 256 lines are each scanned twice; 1024 are interlaced.
    return height == 0 ? line >> 1 : height == 1 ? line : line * 2 + field_;
  }
  return height == 0 ? line : line * 2 + field_;
}

// Four lines of text in each of the chosen planes, during horizontal sync.
void Video::copy_rasters() {
  const int source = (registers_[kRasterCopy] >> 8) * 256;
  const int target = (registers_[kRasterCopy] & 0xFF) * 256;
  for (int plane = 0; plane < 4; ++plane) {
    if ((registers_[kTextAccess] >> plane & 1) != 0) {
      const auto memory = text_.begin() + plane * kTextPlaneWords;
      std::copy_n(memory + source, 256, memory + target);
    }
  }
}

void Video::clear_line() {
  std::uint16_t keep = 0;
  for (int page = 0; page < 4; ++page) {
    if ((registers_[kTextAccess] >> page & 1) == 0) {
      keep |= static_cast<std::uint16_t>(0xF << page * 4);
    }
  }
  const int width = display_end_ - display_start_;
  const bool big = (registers_[kMode] & kBigScreen) != 0;
  const std::size_t row = static_cast<std::size_t>((screen_line(raster_) + scroll_[kGraphicX + 1 - kTextX]) & 511) * 512;
  const int left = scroll_[kGraphicX - kTextX];
  // A 1024-dot plane is two 512-dot halves in the same cells: a wide screen clears them all, 256 dots two stretches.
  const int count = big && width > 256 ? 512 : std::min(width, 512);
  for (int x = 0; x < count; ++x) {
    graphics_[row + static_cast<std::size_t>((left + x) & 511)] &= keep;
    if (big) {
      graphics_[row + static_cast<std::size_t>((left + x + 256) & 511)] &= keep;
    }
  }
}

// ---- memory ----

std::uint16_t Video::read_graphics(std::uint32_t address) const {
  const std::uint32_t word = address >> 1 & 0xFFFFF;
  if ((registers_[kMode] & kGraphicBuffer) != 0 || (registers_[kMode] & 0x0300) == 0x0300) {
    return word < kGraphicPixels ? graphics_[word] : 0xFFFF;
  }
  if ((registers_[kMode] & kBigScreen) != 0) {
    const std::uint32_t cell = (word >> 10 & 511) * 512 + (word & 511);
    const int page = static_cast<int>((word >> 18 & 2) | (word >> 9 & 1));
    return static_cast<std::uint16_t>(graphics_[cell] >> page * 4 & 15);
  }
  const int page = static_cast<int>(word >> 18);
  const std::uint16_t cell = graphics_[word & (kGraphicPixels - 1)];
  if ((registers_[kMode] & 0x0300) == 0x0100) {
    return page > 1 ? 0xFFFF : static_cast<std::uint16_t>(cell >> page * 8 & 0xFF);
  }
  return static_cast<std::uint16_t>(cell >> page * 4 & 15);
}

void Video::write_graphics(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  const std::uint32_t word = address >> 1 & 0xFFFFF;
  if ((registers_[kMode] & kGraphicBuffer) != 0 || (registers_[kMode] & 0x0300) == 0x0300) {
    if (word < kGraphicPixels) {
      merge(graphics_[word], value, mask);
    }
    return;
  }
  int page = static_cast<int>(word >> 18);
  std::uint32_t cell = word & (kGraphicPixels - 1);
  if ((registers_[kMode] & kBigScreen) != 0) {
    cell = (word >> 10 & 511) * 512 + (word & 511);
    page = static_cast<int>((word >> 18 & 2) | (word >> 9 & 1));
  } else if ((registers_[kMode] & 0x0300) == 0x0100) {
    if (page < 2) {
      merge(graphics_[cell], static_cast<std::uint16_t>(value << page * 8),
            static_cast<std::uint16_t>((mask & 0xFF) << page * 8));
    }
    return;
  }
  merge(graphics_[cell], static_cast<std::uint16_t>(value << page * 4), static_cast<std::uint16_t>((mask & 15) << page * 4));
}

std::uint16_t Video::read_text(std::uint32_t address) const { return text_[address >> 1 & 0x3FFFF]; }

void Video::write_text(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  const std::uint32_t word = address >> 1 & 0x3FFFF;
  const int access = registers_[kTextAccess];
  if ((access & 0x200) != 0) {
    mask &= static_cast<std::uint16_t>(~registers_[kTextMask]);
  }
  if ((access & 0x100) == 0) {
    merge(text_[word], value, mask);
    return;
  }
  for (std::uint32_t plane = 0; plane < 4; ++plane) {
    if ((access >> (4 + plane) & 1) != 0) {
      merge(text_[(word & 0xFFFF) + plane * kTextPlaneWords], value, mask);
    }
  }
}

std::uint16_t Video::read_crtc(std::uint32_t address) const {
  address &= 0x7FE;
  if (address == kOperationPort) {
    return operation_;
  }
  const std::uint32_t index = (address & 0x3F) >> 1;
  // Only R20 and R21 can be read back.
  if (address < 0x400 && (index == kMode || index == kTextAccess)) {
    return registers_[index];
  }
  return 0;
}

void Video::write_crtc(std::uint32_t address, std::uint16_t value, std::uint16_t mask, std::int64_t time) {
  address &= 0x7FE;
  if (address == kOperationPort) {
    merge(operation_, value, static_cast<std::uint16_t>(mask & 0x0F));
    return;
  }
  const std::uint32_t index = (address & 0x3F) >> 1;
  if (address >= 0x400 || index >= registers_.size()) {
    return;
  }
  if (index == kMode) {
    draw_partial(time);
  }
  merge(registers_[index], value, mask);
  if (index == kRasterCompare) {
    // The comparison is continuous: a handler that asks for the next raster ends this one's match, so that the next
    // one's is an edge of its own.
    raster_match_ = raster_ == (registers_[kRasterCompare] & 0x3FF);
  }
}

std::uint16_t Video::read_controller(std::uint32_t address) const {
  address &= 0x1FFE;
  if (address < 0x200) {
    return graphic_palette_[address >> 1];
  }
  if (address < 0x400) {
    return text_palette_[(address & 0x1FF) >> 1];
  }
  return address < 0x700 ? controls_[(address >> 8) - 4] : 0;
}

void Video::write_controller(std::uint32_t address, std::uint16_t value, std::uint16_t mask, std::int64_t time) {
  address &= 0x1FFE;
  if (address >= 0x700) {
    return;
  }
  draw_partial(time);
  if (address < 0x200) {
    merge(graphic_palette_[address >> 1], value, mask);
  } else if (address < 0x400) {
    merge(text_palette_[(address & 0x1FF) >> 1], value, mask);
  } else {
    merge(controls_[(address >> 8) - 4], value, mask);
  }
}

std::uint16_t Video::read_sprites(std::uint32_t address) const {
  address &= 0xFFFE;
  if (address >= 0x8000) {
    return sprite_memory_[(address & 0x7FFF) >> 1];
  }
  const std::uint32_t index = address >> 1;
  return index < sprite_registers_.size() ? sprite_registers_[index] : 0xFFFF;
}

void Video::write_sprites(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  address &= 0xFFFE;
  if (address >= 0x8000) {
    merge(sprite_memory_[(address & 0x7FFF) >> 1], value, mask);
    return;
  }
  const std::uint32_t index = address >> 1;
  if (index < sprite_registers_.size()) {
    merge(sprite_registers_[index], value, mask);
  }
}

void Video::set_contrast(int level, std::int64_t time) {
  draw_partial(time);
  contrast_ = level & 15;
}

// ---- sprites and backgrounds ----

// The sprite controller's own idea of the line, from its own start and height registers.
int Video::background_line(int raster) const {
  const int line = raster - (sprite_control(kBgVStart) & 0xFF) - 1;
  const int mode = sprite_control(kBgMode);
  const bool scan31 = (mode & 0x10) != 0;
  if ((mode & 0x0C) == 0) {
    return scan31 ? line >> 1 : line;
  }
  return scan31 ? line : line * 2 + field_;
}

// Dots between the displayed part's start and the sprite controller's, whose register is normally R02 + 4.
int Video::object_offset(int start) const { return ((start & 0x3F) - (registers_[kHStart] & 0xFF) - 4) * 8; }

void Video::find_sprites(int raster) {
  hit_count_ = 0;
  if (!sprites_displayed()) {
    return;
  }
  const int total = lines_per_field();
  const int wrapped = raster >= total ? raster - total : raster;
  if (wrapped <= (registers_[kVStart] & 0x3FF) || wrapped > (registers_[kVEnd] & 0x3FF)) {
    return;
  }
  // The sprite controller's own vertical display position: it shows nothing above that.
  if (background_line(wrapped) < 0) {
    return;
  }
  const int line = background_line(wrapped) + 16;
  for (std::size_t i = 0; i < 128 && hit_count_ < kSpritesPerLine; ++i) {
    const std::uint16_t* sprite = &sprite_registers_[i * 4];
    const int priority = sprite[3] & 3;
    const int row = line - (sprite[1] & 0x3FF);
    if (priority == 0 || row < 0 || row > 15) {
      continue;
    }
    hits_[static_cast<std::size_t>(hit_count_)] = {static_cast<std::uint16_t>(sprite[0] & 0x3FF), sprite[2],
                                                   static_cast<std::uint8_t>(row), static_cast<std::uint8_t>(priority)};
    ++hit_count_;
  }
}

// Into the buffer the next line shows: the colour code, with the priority above it. The lower number is in front.
void Video::draw_sprites() {
  if (sprites_ready_any_ || hit_count_ != 0) {
    sprites_ready_.fill(0);
  }
  sprites_ready_any_ = hit_count_ != 0;
  const int offset = object_offset(sprite_control(kBgHStart));
  for (int i = 0; i < hit_count_; ++i) {
    const SpriteHit& hit = hits_[static_cast<std::size_t>(i)];
    const int row = (hit.attributes & 0x8000) != 0 ? 15 - hit.row : hit.row;
    const std::size_t pattern = static_cast<std::size_t>(hit.attributes & 0xFF) * 64 + static_cast<std::size_t>(row) * 2;
    // The left half's words, then the right's, 32 words on.
    const std::uint64_t bits = static_cast<std::uint64_t>(sprite_memory_[pattern]) << 48 |
                               static_cast<std::uint64_t>(sprite_memory_[pattern + 1]) << 32 |
                               static_cast<std::uint64_t>(sprite_memory_[pattern + 32]) << 16 |
                               sprite_memory_[pattern + 33];
    if (bits == 0) {
      continue;
    }
    const bool mirrored = (hit.attributes & 0x4000) != 0;
    const auto code = static_cast<std::uint16_t>((hit.attributes >> 4 & 0xF0) | hit.priority << 8);
    for (int dot = 0; dot < 16; ++dot) {
      const int x = hit.x - 16 + dot + offset;
      const auto pixel = static_cast<std::uint16_t>(bits >> (mirrored ? dot * 4 : 60 - dot * 4) & 15);
      if (x >= 0 && x < kMaxDots && pixel != 0 && sprites_ready_[static_cast<std::size_t>(x)] == 0) {
        sprites_ready_[static_cast<std::size_t>(x)] = static_cast<std::uint16_t>(code | pixel);
      }
    }
  }
}

// One background over the sprites behind it, into object_line_: a dot whose low nibble is 0 is transparent, but its
// colour block is what shows where no layer is opaque.
void Video::draw_background(int plane, int x0, int x1) {
  const int control = background_[kBgControl];
  const int shift = plane * 3;
  const bool on = (control >> shift & 1) != 0;
  const bool large = (background_[kBgMode] & 3) != 0;
  if (!on || (plane == 1 && large)) {
    return;
  }
  // Text area 0 is at EBC000, 1 at EBE000.
  const std::size_t map = (control >> (shift + 1) & 3) == 0 ? 0x2000 : 0x3000;
  const int tile_shift = large ? 4 : 3;
  if (background_line(raster_) < 0) {
    return;
  }
  const int y = background_line(raster_) + background_[static_cast<std::size_t>(kBg0Y + plane * 2)];
  const int scroll = background_[static_cast<std::size_t>(kBg0X + plane * 2)] - object_offset(background_[kBgHStart]);
  const std::size_t map_row = map + static_cast<std::size_t>(y >> tile_shift & 63) * 64;
  int x = x0;
  while (x < x1) {
    const int across = x + scroll;
    const std::uint16_t entry = sprite_memory_[map_row + static_cast<std::size_t>(across >> tile_shift & 63)];
    const int size = 1 << tile_shift;
    const int row = (entry & 0x8000) != 0 ? size - 1 - (y & (size - 1)) : y & (size - 1);
    std::uint64_t bits = 0;
    if (large) {
      const std::size_t pattern = static_cast<std::size_t>(entry & 0xFF) * 64 + static_cast<std::size_t>(row) * 2;
      bits = static_cast<std::uint64_t>(sprite_memory_[pattern]) << 48 |
             static_cast<std::uint64_t>(sprite_memory_[pattern + 1]) << 32 |
             static_cast<std::uint64_t>(sprite_memory_[pattern + 32]) << 16 | sprite_memory_[pattern + 33];
    } else {
      const std::size_t pattern = static_cast<std::size_t>(entry & 0xFF) * 16 + static_cast<std::size_t>(row) * 2;
      bits = static_cast<std::uint64_t>(sprite_memory_[pattern]) << 48 |
             static_cast<std::uint64_t>(sprite_memory_[pattern + 1]) << 32;
    }
    const auto block = static_cast<std::uint8_t>(entry >> 4 & 0xF0);
    const bool mirrored = (entry & 0x4000) != 0;
    for (int dot = across & (size - 1); dot < size && x < x1; ++dot, ++x) {
      const int place = mirrored ? size - 1 - dot : dot;
      const auto pixel = static_cast<std::uint8_t>(bits >> (60 - place * 4) & 15);
      std::uint8_t& target = object_line_[static_cast<std::size_t>(x)];
      if (pixel != 0 || (target & 15) == 0) {
        target = static_cast<std::uint8_t>(block | pixel);
      }
    }
  }
}

// ---- text and graphics ----

void Video::draw_text(int x0, int x1) {
  const int line = (screen_line(raster_) + scroll_[1]) & 0x3FF;
  const int left = (scroll_[0] & 0x3FF) + x0;
  std::size_t word = static_cast<std::size_t>(line) * 64 + static_cast<std::size_t>(left >> 4);
  // Whole words, starting up to 15 dots early.
  int x = x0 - (left & 15);
  while (x < x1) {
    const std::size_t at = word & 0xFFFF;
    const std::uint16_t p0 = text_[at];
    const std::uint16_t p1 = text_[at + kTextPlaneWords];
    const std::uint16_t p2 = text_[at + 2 * kTextPlaneWords];
    const std::uint16_t p3 = text_[at + 3 * kTextPlaneWords];
    const std::uint32_t high = kSpread[p0 >> 8] | kSpread[p1 >> 8] << 1 | kSpread[p2 >> 8] << 2 | kSpread[p3 >> 8] << 3;
    const std::uint32_t low =
        kSpread[p0 & 255] | kSpread[p1 & 255] << 1 | kSpread[p2 & 255] << 2 | kSpread[p3 & 255] << 3;
    const std::uint64_t bits = static_cast<std::uint64_t>(high) << 32 | low;
    for (int dot = 0; dot < 16; ++dot) {
      const int place = x + dot;
      if (place >= x0 && place < x1) {
        text_line_[static_cast<std::size_t>(place)] = static_cast<std::uint8_t>(bits >> (60 - dot * 4) & 15);
      }
    }
    x += 16;
    ++word;
  }
}

// 65,536 colours still go through the palette, a byte at a time (Inside X68000's palette chapter).
std::uint16_t Video::true_colour(std::uint16_t pixel) const {
  const int high = pixel >> 8;
  const int low = pixel & 0xFF;
  const std::uint16_t high_entry = graphic_palette_[static_cast<std::size_t>((high & 0xFE) | 1)];
  const std::uint16_t low_entry = graphic_palette_[static_cast<std::size_t>(low & 0xFE)];
  const int upper = (high & 1) != 0 ? high_entry & 0xFF : high_entry >> 8;
  const int lower = (low & 1) != 0 ? low_entry & 0xFF : low_entry >> 8;
  return static_cast<std::uint16_t>(upper << 8 | lower);
}

// The graphic pages of one line, put together: each dot's colour, and how it takes part in the mixing.
//
// Four nibbles come from the four 4-bit blocks R1 names, each with its own block's scroll. As four pages the first is
// in front; as two, the first pair; as one they are a word (Inside X68000 pp. 192-194).
void Video::draw_graphics(int x0, int x1) {
  const int priority = controls_[1];
  const int control = controls_[2];
  const bool big = (controls_[0] & 4) != 0;
  const int colours = controls_[0] & 3;
  const int line = screen_line(raster_);
  const bool effects = (control & (kEffectsOn | kAreaByBasePage)) == (kEffectsOn | kAreaByBasePage);
  const bool semi = effects && (control & kSemiTransparent) != 0;
  const bool special = effects && (control & kSemiTransparent) == 0;
  std::array<int, 4> page{};
  std::array<std::size_t, 4> row{};
  std::array<int, 4> left{};
  std::uint16_t enabled = 0;
  for (int i = 0; i < 4; ++i) {
    const auto at = static_cast<std::size_t>(i);
    page[at] = priority >> i * 2 & 3;
    const auto scroll = static_cast<std::size_t>(2 + page[at] * 2);
    row[at] = static_cast<std::size_t>((line + scroll_[scroll + 1]) & 511) * 512;
    left[at] = scroll_[scroll];
    if ((control >> i & 1) != 0) {
      enabled |= static_cast<std::uint16_t>(0xF << i * 4);
    }
  }
  const bool simple = (priority & 0xFF) == 0xE4 && row[0] == row[1] && row[0] == row[2] && row[0] == row[3] &&
                      ((left[0] ^ left[1]) & 511) == 0 && ((left[0] ^ left[2]) & 511) == 0 &&
                      ((left[0] ^ left[3]) & 511) == 0;
  for (int x = x0; x < x1; ++x) {
    const auto out = static_cast<std::size_t>(x);
    std::uint16_t cell = 0;
    if (big) {
      // One page of 1024 x 1024, its quarters the four blocks.
      const int across = (scroll_[2] + x) & 1023;
      const int down = (scroll_[3] + line) & 1023;
      const int quarter = (down >> 9) * 2 + (across >> 9);
      const std::uint16_t word = graphics_[static_cast<std::size_t>(down & 511) * 512 + static_cast<std::size_t>(across & 511)];
      cell = static_cast<std::uint16_t>(word >> page[static_cast<std::size_t>(quarter)] * 4 & 15);
    } else if (simple) {
      cell = static_cast<std::uint16_t>(graphics_[row[0] + static_cast<std::size_t>((left[0] + x) & 511)] & enabled);
    } else {
      for (std::size_t i = 0; i < 4; ++i) {
        const std::uint16_t word = graphics_[row[i] + static_cast<std::size_t>((left[i] + x) & 511)];
        cell |= static_cast<std::uint16_t>((word >> page[i] * 4 & 15) << i * 4);
      }
      cell &= enabled;
    }

    if (!big && colours == 3) {
      const bool marked = (cell & 1) != 0;
      std::uint16_t colour = true_colour(effects ? static_cast<std::uint16_t>(cell & 0xFFFE) : cell);
      if ((control & kMixTextZero) != 0) {
        colour = mix(colour, text_palette_[0]);
      }
      graphic_line_[out] = colour;
      std::uint8_t flags = colour != 0 ? kOpaque : 0;
      if (marked && semi && (control & kMixText) != 0) {
        flags |= kOpaque | kMixBelow;
      }
      if (marked && special) {
        flags |= kOpaque | kOnTop;
      }
      graphic_flags_[out] = flags;
      continue;
    }

    const int width = !big && colours != 0 ? 8 : 4;
    const int mask = (1 << width) - 1;
    const int base = cell & mask;
    const bool marked = effects && (base & 1) != 0;
    std::uint16_t colour = 0;
    std::uint8_t flags = 0;
    if (marked) {
      colour = graphic_palette_[static_cast<std::size_t>(base & ~1)];
      flags = kOpaque;
      if (special) {
        flags |= kOnTop;
      } else {
        if ((control & kMixGraphics) != 0) {
          colour = mix(colour, graphic_palette_[static_cast<std::size_t>((cell >> width & mask) | 1)]);
        }
        if ((control & kMixText) != 0) {
          flags |= kMixBelow;
        }
      }
    } else {
      int code = base;
      for (int rest = cell >> width; code == 0 && rest != 0; rest >>= width) {
        code = rest & mask;
      }
      colour = graphic_palette_[static_cast<std::size_t>(code)];
      flags = colour != 0 ? kOpaque : 0;
    }
    if ((control & kMixTextZero) != 0 && base != 0) {
      colour = mix(colour, text_palette_[0]);
      flags |= kOpaque;
    }
    graphic_line_[out] = colour;
    graphic_flags_[out] = flags;
  }
}

void Video::compose(int x0, int x1) {
  const int control = controls_[2];
  const bool text_on = (control & kTextOn) != 0 && (registers_[kMode] & kTextBuffer) == 0;
  const bool objects_on = (control & kSpritesOn) != 0 && (background_[kBgControl] & 0x200) != 0;
  const bool big = (controls_[0] & 4) != 0;
  const bool graphics_on =
      (control & (big ? kBigGraphicsOn : 0x0F)) != 0 && (registers_[kMode] & kGraphicBuffer) == 0;

  if (text_on) {
    draw_text(x0, x1);
  }
  if (graphics_on) {
    draw_graphics(x0, x1);
  }
  if (objects_on) {
    const bool sprites = sprites_shown_any_;
    const auto put = [&](int priority) {
      for (int x = x0; sprites && x < x1; ++x) {
        const std::uint16_t sprite = sprites_shown_[static_cast<std::size_t>(x)];
        if (sprite >> 8 == priority) {
          object_line_[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(sprite);
        }
      }
    };
    std::fill(object_line_.begin() + x0, object_line_.begin() + x1, std::uint8_t{0});
    put(1);
    draw_background(1, x0, x1);
    put(2);
    draw_background(0, x0, x1);
    put(3);
  }

  // Front to back; at the same priority text is in front of sprites, and sprites of graphics.
  enum Layer { kText, kObjects, kGraphics };
  std::array<int, 3> order{kText, kObjects, kGraphics};
  const std::array<int, 3> priority{controls_[1] >> 10 & 3, controls_[1] >> 12 & 3, controls_[1] >> 8 & 3};
  for (std::size_t i = 1; i < order.size(); ++i) {
    for (std::size_t j = i; j > 0 && priority[static_cast<std::size_t>(order[j])] <
                                         priority[static_cast<std::size_t>(order[j - 1])];
         --j) {
      std::swap(order[j], order[j - 1]);
    }
  }
  const bool text_last = text_on && priority[kText] >= 2;
  const auto& levels = kLevels[static_cast<std::size_t>(contrast_)];

  const auto shown = [&levels](std::uint16_t colour) {
    const int intensity = colour & 1;
    const std::uint32_t green = levels[static_cast<std::size_t>((colour >> 10 & 0x3E) | intensity)];
    const std::uint32_t red = levels[static_cast<std::size_t>((colour >> 5 & 0x3E) | intensity)];
    const std::uint32_t blue = levels[static_cast<std::size_t>((colour & 0x3E) | intensity)];
    return kBlack | red << 16 | green << 8 | blue;
  };
  const std::uint32_t backdrop = shown(text_palette_[0]);
  const auto eight = [](const std::uint8_t* from) {
    std::uint64_t value = 0;
    std::memcpy(&value, from, sizeof(value));
    return value;
  };

  for (int x = x0; x < x1; ++x) {
    const auto at = static_cast<std::size_t>(x);
    if (x + 8 <= x1 && (!text_on || eight(&text_line_[at]) == 0) && (!objects_on || eight(&object_line_[at]) == 0) &&
        (!graphics_on || eight(&graphic_flags_[at]) == 0)) { // nothing in front of the backdrop
      std::fill_n(&output_line_[at], 8, backdrop);
      x += 7;
      continue;
    }
    const int text = text_on ? text_line_[at] : 0;
    const int object = objects_on ? object_line_[at] : 0;
    const int flags = graphics_on ? graphic_flags_[at] : 0;
    std::uint16_t colour = text_palette_[static_cast<std::size_t>(text_last ? 0 : object)];
    if ((flags & kOnTop) != 0) {
      colour = graphic_line_[at];
    } else {
      bool mixing = false;
      for (const int layer : order) {
        if (layer == kGraphics) {
          if ((flags & kMixBelow) != 0) {
            mixing = true;
          } else if ((flags & kOpaque) != 0) {
            colour = graphic_line_[at];
            break;
          }
        } else if (layer == kText && text != 0) {
          colour = text_palette_[static_cast<std::size_t>(text)];
          break;
        } else if (layer == kObjects && (object & 15) != 0) {
          colour = text_palette_[static_cast<std::size_t>(object)];
          break;
        }
      }
      if (mixing) {
        colour = mix(graphic_line_[at], colour);
      }
    }
    output_line_[at] = shown(colour);
  }
}

void Video::draw_to(int dot) {
  if (dot > drawn_) {
    compose(drawn_, dot);
    drawn_ = dot;
  }
}

void Video::draw_partial(std::int64_t time) {
  if (phase_ != Phase::DisplayEnd || !vertical_display_) {
    return;
  }
  const std::int64_t dots = (time - line_time_) * oscillator() / (divider_ * kTicksPerSecond);
  draw_to(static_cast<int>(std::clamp<std::int64_t>(dots - display_start_, 0, display_end_ - display_start_)));
}

// Puts the line where a monitor would: by time across, with each scanning range's own width and position.
void Video::emit_line() {
  const std::int64_t rate = line_rate();
  const int count = display_end_ - display_start_;
  int row = 0;
  int rows = 1;
  int left = 0;    // in quarter pixels
  int advance = 0; // a dot's, in quarter pixels
  if (rate > 2'800'000) {
    advance = divider_ * 4;
    left = (display_start_ * divider_ - kStart31 + kBorderX) * 4;
    row = kBorderY + raster_ - 41;
  } else if (rate > 2'000'000) {
    // The 24 kHz screens are centred: their standard settings haven't been found.
    advance = divider_ * 3;
    left = (kWidth * 4 - count * advance) / 2;
    row = (kHeight - (registers_[kVEnd] & 0x3FF) + (registers_[kVStart] & 0x3FF)) / 2 + raster_ -
          (registers_[kVStart] & 0x3FF) - 1;
  } else {
    advance = divider_ * 3;
    left = (display_start_ * divider_ - kStart15) * 3 + kBorderX * 4;
    row = kBorderY * 2 + (raster_ - 17) * 2;
    rows = interlaced() ? 1 : 2;
    row += interlaced() ? field_ : 0;
  }
  for (int i = 0; i < rows; ++i) {
    if (row + i < 0 || row + i >= kHeight) {
      continue;
    }
    row_age_[static_cast<std::size_t>(row + i)] = interlaced() ? 2 : 1;
    std::uint32_t* target = picture_.data() + static_cast<std::size_t>(row + i) * kWidth;
    if (i == 1 && row >= 0) {
      std::copy_n(target - kWidth, kWidth, target);
      continue;
    }
    int x = 0;
    for (; x < kWidth && x * 4 < left; ++x) {
      target[x] = kBlack;
    }
    int dot = (x * 4 - left) / advance;
    int part = (x * 4 - left) % advance;
    for (; x < kWidth && dot < count; ++x) {
      target[x] = output_line_[static_cast<std::size_t>(dot)];
      for (part += 4; part >= advance; part -= advance) {
        ++dot;
      }
    }
    std::fill(target + x, target + kWidth, kBlack);
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("text", std::span(text_));
    archive.sync_array("sprite_memory", std::span(sprite_memory_));
    archive.sync_array("sprite_registers", std::span(sprite_registers_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("graphic_palette", std::span(graphic_palette_));
    archive.sync_array("text_palette", std::span(text_palette_));
    archive.sync_array("controls", std::span(controls_));
    archive.sync("operation", operation_);
    archive.sync("contrast", contrast_);
    archive.sync("half_clocks", half_clocks_);
    archive.sync("next_event", next_event_);
    archive.sync("line_time", line_time_);
    archive.sync("line_fraction", line_fraction_);
    archive.sync("phase", phase_);
    archive.sync("raster", raster_);
    archive.sync("field", field_);
    archive.sync("fields", fields_);
    archive.sync("vertical_display", vertical_display_);
    archive.sync("horizontal_sync", horizontal_sync_);
    archive.sync("raster_match", raster_match_);
    archive.sync("clearing", clearing_);
    archive.sync("line_dots", line_dots_);
    archive.sync("display_start", display_start_);
    archive.sync("display_end", display_end_);
    archive.sync("divider", divider_);
    archive.sync("drawn", drawn_);
    archive.sync("displayed_width", displayed_width_);
    archive.sync_array("scroll", std::span(scroll_));
    archive.sync_array("background", std::span(background_));
    archive.sync("hit_count", hit_count_);
    for (SpriteHit& hit : hits_) {
      archive.sync("hit_x", hit.x);
      archive.sync("hit_attributes", hit.attributes);
      archive.sync("hit_row", hit.row);
      archive.sync("hit_priority", hit.priority);
    }
    archive.sync_array("sprites_ready", std::span(sprites_ready_));
    archive.sync_array("sprites_shown", std::span(sprites_shown_));
    archive.sync("sprites_ready_any", sprites_ready_any_);
    archive.sync("sprites_shown_any", sprites_shown_any_);
    archive.sync_array("row_age", std::span(row_age_));
    // The picture itself is needed only where a frame shows more than its own field.
    bool keep = interlaced() || raster_ != 0;
    archive.sync("keep", keep);
    if (keep) {
      archive.sync_array("output_line", std::span(output_line_));
      archive.sync_array("picture", std::span(picture_));
    } else if (archive.is_reading()) {
      std::fill(picture_.begin(), picture_.end(), kBlack);
    }
  });
}

} // namespace vitrine::cores::x68000
