// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/next/specnext.cpp, specnext_layer2.cpp, specnext_lores.cpp, specnext_tiles.cpp
//               and src/mame/sinclair/screen_ula.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/specnext/video.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::cores::specnext {
namespace {

constexpr int kSideBorder = 96;  // pixels shown left of the ULA's 512
constexpr int kWideBorder = 64;  // the 320-pixel layers begin this much before the ULA
constexpr int kTopBorder = 32;   // and as many lines
constexpr int kUlaWidth = 512;
constexpr int kUlaHeight = 192;
constexpr int kWideWidth = 640;
constexpr int kWideHeight = 256;

// Where bank 5 and bank 7 are: RAM's page 0 is the 32nd of 8K.
constexpr std::size_t kRam = 0x40000;
constexpr std::size_t kBank5 = kRam + 0x0A * 0x2000;
constexpr std::size_t kBank7 = kRam + 0x0E * 0x2000;
constexpr std::size_t kSecondScreen = 0x2000; // Timex's

// Registers
constexpr int kGlobalTransparent = 0x14;
constexpr int kLayers = 0x15;
constexpr int kUlaNextFormat = 0x42;
constexpr int kPaletteControl = 0x43;
constexpr int kFallback = 0x4A;
constexpr int kUlaControl = 0x68;
constexpr int kLoResControl = 0x6A;
constexpr int kTilemapControl = 0x6B;

// Register &15
constexpr int kLoRes = 0x80;
constexpr int kZeroOnTop = 0x40;
constexpr int kSpriteBorderClip = 0x20;
constexpr int kSpritesOverBorder = 0x02;
constexpr int kSpritesOn = 0x01;

// Register &43
constexpr int kSecondSprites = 0x08;
constexpr int kSecondLayer2 = 0x04;
constexpr int kSecondUla = 0x02;
constexpr int kUlaNext = 0x01;

// Register &68
constexpr int kUlaOff = 0x80;
constexpr int kFineScroll = 0x04;
constexpr int kStencil = 0x01;

// Register &6B
constexpr int kTilemapOn = 0x80;
constexpr int kTiles80 = 0x40;
constexpr int kNoAttributes = 0x20;
constexpr int kSecondTiles = 0x10;
constexpr int kTextTiles = 0x08;
constexpr int kTiles512 = 0x02;
constexpr int kTilesOnTop = 0x01;

// Timex's modes, the low bits of port &FF
constexpr int kSecondScreenMode = 1;
constexpr int kHiColour = 2;
constexpr int kHiRes = 6;

constexpr int kFlashFrames = 16;

constexpr std::uint8_t expand(int three_bits) {
  return static_cast<std::uint8_t>((three_bits << 5) | (three_bits << 2) | (three_bits >> 1));
}

} // namespace

Video::Video(const Registers& registers, std::span<const std::uint8_t> memory)
    : registers_(registers), memory_(memory), picture_(static_cast<std::size_t>(kWidth) * kMostLines, 0xFF000000u) {
  for (std::size_t colour = 0; colour < colours_.size(); ++colour) {
    const int bits = static_cast<int>(colour);
    const std::uint32_t red = expand(bits >> 6);
    const std::uint32_t green = expand((bits >> 3) & 7);
    const std::uint32_t blue = expand(bits & 7);
    colours_[colour] = 0xFF000000u | (red << 16) | (green << 8) | blue;
  }
}

void Video::reset() {
  sprites_.reset();
  clips_[kClipLayer2] = {0x00, 0xFF, 0x00, 0xBF};
  clips_[kClipSprites] = {0x00, 0xFF, 0x00, 0xBF};
  clips_[kClipUla] = {0x00, 0xFF, 0x00, 0xBF};
  clips_[kClipTiles] = {0x00, 0x9F, 0x00, 0xFF};
  clip_index_.fill(0);
  timex_ = 0;
  shadow_screen_ = false;
  layer2_on_ = false;
  ula_plus_ = false;
}

// ---- the windows ----
void Video::write_clip(int layer, std::uint8_t value) {
  Clip& clip = clips_[static_cast<std::size_t>(layer)];
  std::uint8_t& index = clip_index_[static_cast<std::size_t>(layer)];
  switch (index) {
  case 0:
    clip.x1 = value;
    break;
  case 1:
    clip.x2 = value;
    break;
  case 2:
    clip.y1 = value;
    break;
  default:
    clip.y2 = value;
    break;
  }
  index = static_cast<std::uint8_t>((index + 1) & 3);
}

std::uint8_t Video::read_clip(int layer) const {
  const Clip& clip = clips_[static_cast<std::size_t>(layer)];
  switch (clip_index_[static_cast<std::size_t>(layer)]) {
  case 0:
    return clip.x1;
  case 1:
    return clip.x2;
  case 2:
    return clip.y1;
  default:
    return clip.y2;
  }
}

void Video::reset_clip_indexes(std::uint8_t which) {
  for (std::size_t layer = 0; layer < clip_index_.size(); ++layer) {
    if (((which >> layer) & 1) != 0) {
      clip_index_[layer] = 0;
    }
  }
}

std::uint8_t Video::clip_indexes() const {
  return static_cast<std::uint8_t>(clip_index_[0] | (clip_index_[1] << 2) | (clip_index_[2] << 4) |
                                   (clip_index_[3] << 6));
}

// ---- the beam ----
void Video::begin_frame(const Timing& timing) {
  timing_ = timing;
  height_ = timing.active_y >= 48 ? kMostLines : 240; // of 60 Hz's lines fewer are shown
  drawn_ = 0;
  sprite_line_.fill(0);
}

void Video::run_until(int now) {
  const int target = now / 2;
  const int line_pixels = timing_.line_pixels * 2;
  while (drawn_ < target) {
    const int line = drawn_ / line_pixels;
    const int from = drawn_ % line_pixels;
    const int to = std::min(line_pixels, target - line * line_pixels);
    if (from == 0 && (registers_[kLayers] & kSpritesOn) != 0) {
      const int y = line - timing_.active_y + kTopBorder;
      if (y >= 0 && y < Sprites::kHeight) {
        sprites_.draw_line(y, registers_[0x4B], (registers_[kLayers] & kZeroOnTop) != 0, sprite_line_);
      }
    }
    if (render_) {
      draw(line, from, to);
    }
    drawn_ += to - from;
  }
}

void Video::end_frame() {
  run_until(timing_.frame_length());
  flash_ = static_cast<std::uint8_t>((flash_ + 1) % (kFlashFrames * 2));
}

// A stretch of one of the raster's lines, from pixel to pixel.
void Video::draw(int line, int from, int to) {
  const int left = timing_.active_x * 2 - kSideBorder;
  const int top_border = (height_ - kUlaHeight) / 2;
  const int row = line - timing_.active_y + top_border;
  from = std::max(from - left, 0);
  to = std::min(to - left, kWidth);
  if (row < 0 || row >= height_ || from >= to) {
    return;
  }
  const int y = row - top_border; // from the ULA's first line
  draw_ula(y, from, to);
  draw_tiles(y, from, to);
  draw_layer2(y, from, to);
  draw_sprites(y, from, to);
  mix(&picture_[static_cast<std::size_t>(row) * kWidth], from, to);
}

// A colour as a layer's pixel: nothing if it is the transparent one, whose lowest bit doesn't count.
std::uint16_t Video::shown(std::uint16_t colour) const {
  const bool transparent = ((colour & Palette::kColourMask) >> 1) == registers_[kGlobalTransparent];
  return transparent ? std::uint16_t{0} : static_cast<std::uint16_t>(colour | kOpaque);
}

// ---- the ULA ----
const std::uint8_t* Video::ula_screen() const { return &memory_[shadow_screen_ ? kBank7 : kBank5]; }

Video::Inks Video::inks(std::uint8_t attribute) const {
  const bool second = (registers_[kPaletteControl] & kSecondUla) != 0;
  const std::uint16_t* colours = palette_.row(Palette::kUla + (second ? Palette::kSecond : 0));
  if ((registers_[kPaletteControl] & kUlaNext) != 0) {
    // the format says which of an attribute's bits are the ink's; the rest are the paper's, whose colours follow
    // the inks' 128
    const std::uint8_t format = registers_[kUlaNextFormat];
    if (format == 0xFF) {
      return {shown(Palette::widen(registers_[kFallback])), shown(colours[attribute])};
    }
    int shift = 0;
    while (((format >> shift) & 1) != 0) {
      ++shift;
    }
    const bool whole = format == (1 << shift) - 1 && shift > 0;
    const int ink = whole ? attribute & format : attribute;
    const int paper = 0x80 | (whole ? attribute >> shift : 0);
    return {shown(colours[paper]), shown(colours[ink])};
  }
  if (ula_plus_) {
    const int group = 0xC0 | ((attribute & 0xC0) >> 2);
    return {shown(colours[group | 8 | ((attribute >> 3) & 7)]), shown(colours[group | (attribute & 7)])};
  }
  const int bright = (attribute & 0x40) >> 3;
  return {shown(colours[0x10 | bright | ((attribute >> 3) & 7)]), shown(colours[bright | (attribute & 7)])};
}

void Video::draw_ula(int y, int from, int to) {
  if ((registers_[kUlaControl] & kUlaOff) != 0) {
    std::fill(ula_.begin() + from, ula_.begin() + to, std::uint16_t{0});
    return;
  }
  const int mode = shadow_screen_ ? 0 : timex_ & 7; // the Next's shadow screen has no other modes
  const int left = from - kSideBorder;
  const int right = to - kSideBorder;
  const bool within = y >= 0 && y < kUlaHeight;
  if (!within || left < 0 || right > kUlaWidth) {
    int attribute = border_ << 3;
    if ((registers_[kPaletteControl] & kUlaNext) != 0) {
      int shift = 0;
      while (((registers_[kUlaNextFormat] >> shift) & 1) != 0) {
        ++shift;
      }
      attribute = border_ << shift;
    } else if (mode == kHiRes) {
      attribute = 0x40 | (~timex_ & 0x38);
    }
    std::uint16_t colour = inks(static_cast<std::uint8_t>(attribute)).paper;
    if (colour != 0) {
      colour = static_cast<std::uint16_t>(colour | kBorder);
    }
    const int left_end = within ? std::clamp(kSideBorder, from, to) : to;
    std::fill(ula_.begin() + from, ula_.begin() + left_end, colour);
    if (within) {
      const int right_start = std::clamp(kSideBorder + kUlaWidth, from, to);
      std::fill(ula_.begin() + right_start, ula_.begin() + to, colour);
    }
  }
  if (!within) {
    return;
  }
  const int first = std::max(left, 0);
  const int last = std::min(right, kUlaWidth);
  if (first >= last) {
    return;
  }

  // outside its window the ULA is transparent
  const Clip& clip = clips_[kClipUla];
  const int bottom = (clip.y2 & 0xC0) == 0xC0 ? kUlaHeight - 1 : clip.y2;
  const int clip_left = std::clamp(clip.x1 * 2, first, last);
  const int clip_right = y >= clip.y1 && y <= bottom ? std::clamp(clip.x2 * 2 + 2, clip_left, last) : clip_left;
  std::fill(ula_.begin() + kSideBorder + first, ula_.begin() + kSideBorder + clip_left, std::uint16_t{0});
  std::fill(ula_.begin() + kSideBorder + clip_right, ula_.begin() + kSideBorder + last, std::uint16_t{0});
  if (clip_left >= clip_right) {
    return;
  }
  if ((registers_[kLayers] & kLoRes) != 0) {
    draw_lores_pixels(y, clip_left, clip_right);
  } else if (mode == kHiRes) {
    draw_hires_pixels(y, clip_left, clip_right);
  } else {
    draw_ula_pixels(y, clip_left, clip_right);
  }
}

namespace {

// The Spectrum's order of lines.
std::size_t screen_row(int y) {
  return static_cast<std::size_t>(((y & 7) << 8) | ((y & 0x38) << 2) | ((y & 0xC0) << 5));
}

} // namespace

void Video::draw_ula_pixels(int y, int from, int to) {
  const int mode = shadow_screen_ ? 0 : timex_ & 7;
  const std::uint8_t* screen = ula_screen() + (mode == kSecondScreenMode ? kSecondScreen : 0);
  y = (y + registers_[0x27]) % kUlaHeight;
  const std::uint8_t* bits_row = screen + screen_row(y);
  const std::uint8_t* attributes =
      mode == kHiColour ? bits_row + kSecondScreen : screen + 0x1800 + static_cast<std::size_t>((y >> 3) * 32);
  const int scroll = registers_[0x26] * 2 + ((registers_[kUlaControl] & kFineScroll) != 0 ? 1 : 0);
  const bool more_colours = (registers_[kPaletteControl] & kUlaNext) != 0 || ula_plus_;
  const bool flash = flash_ >= kFlashFrames && !more_colours;

  int held = -1;
  int bits = 0;
  Inks pair{};
  for (int x = from; x < to; ++x) {
    const int place = (x + scroll) % kUlaWidth;
    const int column = place >> 4;
    if (column != held) {
      held = column;
      const std::uint8_t attribute = attributes[column];
      bits = bits_row[column];
      if (flash && (attribute & 0x80) != 0) {
        bits = ~bits;
      }
      pair = inks(attribute);
    }
    const bool lit = ((bits >> (7 - ((place >> 1) & 7))) & 1) != 0;
    ula_[static_cast<std::size_t>(x + kSideBorder)] = lit ? pair.ink : pair.paper;
  }
}

// Timex's 512 pixels a line in two colours: the two screens' characters in turn.
void Video::draw_hires_pixels(int y, int from, int to) {
  const std::uint8_t* row = ula_screen() + screen_row((y + registers_[0x27]) % kUlaHeight);
  const int ink = (timex_ >> 3) & 7;
  const Inks pair = inks(static_cast<std::uint8_t>(0x40 | (~timex_ & 0x38) | ink));
  const int scroll = registers_[0x26] * 2 + ((registers_[kUlaControl] & kFineScroll) != 0 ? 1 : 0);
  for (int x = from; x < to; ++x) {
    const int place = (x + scroll) % kUlaWidth;
    const std::size_t column = static_cast<std::size_t>(place >> 4) + ((place & 8) != 0 ? kSecondScreen : 0);
    const bool lit = ((row[column] >> (7 - (place & 7))) & 1) != 0;
    ula_[static_cast<std::size_t>(x + kSideBorder)] = lit ? pair.ink : pair.paper;
  }
}

// LoRes: 128x96 pixels of 256 colours, the lower half in the second screen; or the ZX-Uno's "Radastan" mode, of 16
// colours, in one of them.
void Video::draw_lores_pixels(int y, int from, int to) {
  const std::uint8_t control = registers_[kLoResControl];
  const bool radastan = (control & 0x20) != 0;
  const bool second_screen = ((timex_ & 1) != 0) != ((control & 0x10) != 0);
  const bool second = (registers_[kPaletteControl] & kSecondUla) != 0;
  const std::uint16_t* colours = palette_.row(Palette::kUla + (second ? Palette::kSecond : 0));
  const int group = radastan ? ((control & 0x0F) << 4) | (ula_plus_ ? 0xC0 : 0) : 0;
  const int row = ((y + registers_[0x33]) % kUlaHeight) >> 1;
  const std::uint8_t* pixels = &memory_[kBank5];
  if (radastan) {
    pixels += row * 64 + (second_screen ? 0x2000 : 0);
  } else {
    pixels += row < 48 ? row * 128 : 0x2000 + (row - 48) * 128;
  }
  const int scroll = registers_[0x32] * 2;
  for (int x = from; x < to; ++x) {
    const int place = ((x + scroll) % kUlaWidth) >> 2;
    int colour = 0;
    if (radastan) {
      const std::uint8_t pair = pixels[place >> 1];
      colour = (place & 1) != 0 ? pair & 0x0F : pair >> 4;
    } else {
      colour = pixels[place];
    }
    ula_[static_cast<std::size_t>(x + kSideBorder)] = shown(colours[group | colour]);
  }
}

// ---- the tilemap ----
void Video::draw_tiles(int y, int from, int to) {
  std::fill(tiles_.begin() + from, tiles_.begin() + to, std::uint16_t{0});
  const int control = registers_[kTilemapControl];
  y += kTopBorder;
  const Clip& clip = clips_[kClipTiles];
  if ((control & kTilemapOn) == 0 || y < clip.y1 || y > clip.y2 || y >= kWideHeight) {
    return;
  }
  constexpr int kLeft = kSideBorder - kWideBorder;
  from = std::max(from, kLeft + clip.x1 * 4);
  to = least(to, kLeft + clip.x2 * 4 + 4, kLeft + kWideWidth);

  const bool wide = (control & kTiles80) != 0;
  const bool text = (control & kTextTiles) != 0;
  const bool attributes = (control & kNoAttributes) == 0;
  const bool many = (control & kTiles512) != 0;
  const bool on_top = (control & kTilesOnTop) != 0;
  const int columns = wide ? 80 : 40;
  const int entry_size = attributes ? 2 : 1;
  const std::uint16_t* colours =
      palette_.row(Palette::kTiles + ((control & kSecondTiles) != 0 ? Palette::kSecond : 0));

  // each base is in bank 5 (16K) or, with bit 7, in bank 7's lower half
  const auto area = [](std::uint8_t base) { return (base & 0x80) != 0 ? kBank7 : kBank5; };
  const auto mask = [](std::uint8_t base) { return (base & 0x80) != 0 ? 0x1FFF : 0x3FFF; };
  const std::uint8_t map_base = registers_[0x6E];
  const std::uint8_t tile_base = registers_[0x6F];
  const std::uint8_t* map = &memory_[area(map_base)];
  const std::uint8_t* tiles = &memory_[area(tile_base)];
  const int map_mask = mask(map_base);
  const int tile_mask = mask(tile_base);
  const int transparent = registers_[0x4C] & 0x0F;

  const int scroll = ((registers_[0x2F] & 3) << 8) | registers_[0x30];
  y = (y + registers_[0x31]) & 0xFF;
  int held = -1;
  int attribute = 0;
  int tile = 0;
  std::uint16_t behind = 0;
  for (int x = from; x < to; ++x) {
    const int across = x - kLeft;
    const int place = ((wide ? across : across >> 1) + scroll) % (columns * 8);
    const int column = place >> 3;
    if (column != held) {
      held = column;
      const int entry = ((map_base & 0x3F) << 8) + ((y >> 3) * columns + column) * entry_size;
      tile = map[entry & map_mask];
      attribute = attributes ? map[(entry + 1) & map_mask] : registers_[0x6C];
      if (many) {
        tile |= (attribute & 1) << 8;
      }
      behind = !on_top && (many || (attribute & 1) != 0) ? kBehindUla : std::uint16_t{0};
    }
    const int tiles_at = (tile_base & 0x3F) << 8;
    std::uint16_t pixel = 0;
    if (text) {
      const int bits = tiles[(tiles_at + tile * 8 + (y & 7)) & tile_mask];
      const int lit = (bits >> (7 - (place & 7))) & 1;
      pixel = shown(colours[(attribute & 0xFE) | lit]);
    } else {
      int tile_x = (attribute & 8) != 0 ? 7 - (place & 7) : place & 7;
      int tile_y = (attribute & 4) != 0 ? 7 - (y & 7) : y & 7;
      if ((attribute & 2) != 0) { // turned
        const int turned = 7 - tile_x;
        tile_x = tile_y;
        tile_y = turned;
      }
      const int pair = tiles[(tiles_at + tile * 32 + tile_y * 4 + (tile_x >> 1)) & tile_mask];
      const int colour = (tile_x & 1) != 0 ? pair & 0x0F : pair >> 4;
      if (colour != transparent) {
        pixel = static_cast<std::uint16_t>(colours[(attribute & 0xF0) | colour] | kOpaque);
      }
    }
    if (pixel != 0) {
      tiles_[static_cast<std::size_t>(x)] = static_cast<std::uint16_t>(pixel | behind);
    }
  }
}

// ---- Layer 2 ----
void Video::draw_layer2(int y, int from, int to) {
  std::fill(layer2_.begin() + from, layer2_.begin() + to, std::uint16_t{0});
  if (!layer2_on_) {
    return;
  }
  const int resolution = (registers_[0x70] >> 4) & 3;
  const bool narrow = resolution == 0; // 256x192, by rows; the others are 320x256, by columns
  const bool sixteen_colours = resolution >= 2;
  const Clip& clip = clips_[kClipLayer2];
  const int height = narrow ? kUlaHeight : kWideHeight;
  const int left = narrow ? kSideBorder : kSideBorder - kWideBorder;
  if (!narrow) {
    y += kTopBorder;
  }
  if (y < 0 || y >= height || y < clip.y1 || y > clip.y2) {
    return;
  }
  const int unit = narrow ? 2 : 4;
  from = std::max(from, left + clip.x1 * unit);
  to = least(to, left + (clip.x2 + 1) * unit, left + (narrow ? kUlaWidth : kWideWidth));

  const bool second = (registers_[kPaletteControl] & kSecondLayer2) != 0;
  const std::uint16_t* colours = palette_.row(Palette::kLayer2 + (second ? Palette::kSecond : 0));
  const int offset = (registers_[0x70] & 0x0F) << 4;
  const std::size_t base = kRam + static_cast<std::size_t>(registers_[0x12] & 0x7F) * 0x4000;
  const std::size_t memory_mask = memory_.size() - 1;
  const int scroll = narrow ? registers_[0x16] : registers_[0x16] | ((registers_[0x71] & 1) << 8);
  y += registers_[0x17];
  y = narrow ? y % kUlaHeight : y & 0xFF;
  for (int x = from; x < to; ++x) {
    const int across = x - left;
    int place = (across >> 1) + scroll;
    std::size_t address = 0;
    if (narrow) {
      address = static_cast<std::size_t>(y * 256 + (place & 0xFF));
    } else {
      place -= place >= kWideWidth / 2 ? kWideWidth / 2 : 0;
      address = static_cast<std::size_t>(place * 256 + y);
    }
    int colour = memory_[(base + address) & memory_mask];
    if (sixteen_colours) {
      colour = offset | ((across & 1) != 0 ? colour & 0x0F : colour >> 4);
    } else {
      colour = (colour + offset) & 0xFF;
    }
    layer2_[static_cast<std::size_t>(x)] = shown(colours[colour]);
  }
}

// ---- the sprites ----
void Video::draw_sprites(int y, int from, int to) {
  std::fill(sprite_pixels_.begin() + from, sprite_pixels_.begin() + to, std::uint16_t{0});
  const int layers = registers_[kLayers];
  y += kTopBorder;
  if ((layers & kSpritesOn) == 0 || y < 0 || y >= kWideHeight) {
    return;
  }
  // the window is of the ULA's area, or of the whole one if the sprites may go over the border
  const Clip& clip = clips_[kClipSprites];
  int first = 0;
  int last = Sprites::kWidth - 1;
  if ((layers & kSpritesOverBorder) == 0) {
    first = clip.x1 + kWideBorder / 2;
    last = clip.x2 + kWideBorder / 2;
    if (y < clip.y1 + kTopBorder || y > clip.y2 + kTopBorder) {
      return;
    }
  } else if ((layers & kSpriteBorderClip) != 0) {
    first = clip.x1 * 2;
    last = std::min(clip.x2 * 2 + 1, last);
    if (y < clip.y1 || y > clip.y2) {
      return;
    }
  }
  constexpr int kLeft = kSideBorder - kWideBorder;
  from = std::max(from, kLeft + first * 2);
  to = std::min(to, kLeft + last * 2 + 2);
  const bool second = (registers_[kPaletteControl] & kSecondSprites) != 0;
  const std::uint16_t* colours = palette_.row(Palette::kSprites + (second ? Palette::kSecond : 0));
  for (int x = from; x < to; ++x) {
    const std::uint16_t pixel = sprite_line_[static_cast<std::size_t>((x - kLeft) >> 1)];
    if ((pixel & Sprites::kOpaque) != 0) {
      sprite_pixels_[static_cast<std::size_t>(x)] = static_cast<std::uint16_t>(colours[pixel & 0xFF] | kOpaque);
    }
  }
}

// ---- mixing ----

// The ULA and the tilemap are one layer to the others. With the stencil they show only where both do, and only the
// bits that both have.
std::uint16_t Video::merge_ula(std::uint16_t ula, std::uint16_t tile) const {
  const bool stencil = (registers_[kUlaControl] & (kStencil | kUlaOff)) == kStencil &&
                       (registers_[kTilemapControl] & kTilemapOn) != 0;
  if (stencil) {
    return ula != 0 && tile != 0 ? static_cast<std::uint16_t>((ula & tile & Palette::kColourMask) | kOpaque)
                                 : std::uint16_t{0};
  }
  return tile != 0 && (ula == 0 || (tile & kBehindUla) == 0) ? tile : ula;
}

std::uint16_t Video::mix_pixel(std::size_t x) const {
  const std::uint16_t sprite = sprite_pixels_[x];
  const std::uint16_t layer2 = layer2_[x];
  const std::uint16_t ula = merge_ula(ula_[x], tiles_[x]);
  if ((layer2 & Palette::kPriority) != 0) {
    return layer2;
  }
  if ((ula & kBorder) != 0) {
    // behind both of the others, of which the sprites are in front unless the order says so
    const int order = (registers_[kLayers] >> 2) & 7;
    const bool layer2_first = order == 1 || order == 3 || order == 5;
    const std::uint16_t front = layer2_first ? layer2 : sprite;
    const std::uint16_t back = layer2_first ? sprite : layer2;
    return front != 0 ? front : back != 0 ? back : ula;
  }
  const auto first_of = [](std::uint16_t front, std::uint16_t middle, std::uint16_t back) {
    return front != 0 ? front : middle != 0 ? middle : back;
  };
  switch ((registers_[kLayers] >> 2) & 7) {
  case 0:
    return first_of(sprite, layer2, ula);
  case 1:
    return first_of(layer2, sprite, ula);
  case 2:
    return first_of(sprite, ula, layer2);
  case 3:
    return first_of(layer2, ula, sprite);
  case 4:
    return first_of(ula, sprite, layer2);
  default:
    return first_of(ula, layer2, sprite);
  }
}

// The two orders that add Layer 2's colours to the ULA's, the tilemap's or both together: 6 plainly, 7 less five.
std::uint16_t Video::blend_pixel(std::size_t x) const {
  const std::uint16_t sprite = sprite_pixels_[x];
  const std::uint16_t layer2 = layer2_[x];
  const std::uint16_t ula = ula_[x];
  const std::uint16_t tile = tiles_[x];
  const bool tile_behind = (tile & kBehindUla) != 0;

  std::uint16_t with = 0; // what Layer 2 is added to
  std::uint16_t above = 0;
  std::uint16_t below = 0;
  switch ((registers_[kUlaControl] >> 5) & 3) {
  case 0:
    with = ula;
    above = tile_behind ? std::uint16_t{0} : tile;
    below = tile_behind ? tile : std::uint16_t{0};
    break;
  case 2:
    with = merge_ula(ula, tile);
    break;
  case 3:
    with = tile;
    above = tile_behind ? ula : std::uint16_t{0};
    below = tile_behind ? std::uint16_t{0} : ula;
    break;
  default:
    above = tile_behind ? ula : tile;
    below = tile_behind ? tile : ula;
    break;
  }

  std::uint16_t blended = layer2;
  if (layer2 != 0 && with != 0) {
    const bool less_five = ((registers_[kLayers] >> 2) & 1) != 0;
    int sum = 0;
    for (int shift = 6; shift >= 0; shift -= 3) {
      const int part = ((layer2 >> shift) & 7) + ((with >> shift) & 7) - (less_five ? 5 : 0);
      sum |= std::clamp(part, 0, 7) << shift;
    }
    blended = static_cast<std::uint16_t>(sum | kOpaque);
  }
  if ((layer2 & Palette::kPriority) != 0) {
    return blended;
  }
  for (const std::uint16_t pixel : {above, sprite, below}) {
    if (pixel != 0) {
      return pixel;
    }
  }
  return blended;
}

void Video::mix(std::uint32_t* out, int from, int to) const {
  const std::uint32_t fallback = colours_[Palette::widen(registers_[kFallback])];
  const bool blend = ((registers_[kLayers] >> 2) & 7) >= 6;
  for (int x = from; x < to; ++x) {
    const auto at = static_cast<std::size_t>(x);
    const std::uint16_t pixel = blend ? blend_pixel(at) : mix_pixel(at);
    out[x] = pixel != 0 ? colours_[pixel & Palette::kColourMask] : fallback;
  }
}

emu::VideoView Video::view() const {
  emu::VideoView view;
  view.pixels = picture_.data();
  view.width = kWidth;
  view.height = height_;
  view.pitch = kWidth;
  // 720x576 or 720x480 pixels of digital video, on a 4:3 screen
  view.virtual_height = height_ * 2;
  view.virtual_width = view.virtual_height * 4 / 3;
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("next_video", 1, [&] {
    palette_.sync_state(archive);
    sprites_.sync_state(archive);
    for (Clip& clip : clips_) {
      archive.sync("x1", clip.x1);
      archive.sync("x2", clip.x2);
      archive.sync("y1", clip.y1);
      archive.sync("y2", clip.y2);
    }
    archive.sync_array("clip_index", std::span(clip_index_));
    archive.sync("border", border_);
    archive.sync("timex", timex_);
    archive.sync("shadow_screen", shadow_screen_);
    archive.sync("layer2_on", layer2_on_);
    archive.sync("ula_plus", ula_plus_);
    archive.sync("flash", flash_);
  });
}

} // namespace vitrine::cores::specnext
