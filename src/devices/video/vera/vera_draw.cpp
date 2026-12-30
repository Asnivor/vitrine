// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/video.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/vera/vera.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {
namespace {

// What the sprites of a line may take of the chip's time, in clocks: one to look at each, one for every four bytes
// read, one for each pixel. The rest of a crowded line's sprites aren't drawn.
constexpr int kSpriteClocks = 801;

// A colour of fewer than eight bits is moved by the palette offset, and in 256-colour text mode to the upper half.
std::uint8_t offset_colour(int colour, int offset, bool upper_half) {
  if (colour > 0 && colour < 16) {
    colour += offset;
    if (upper_half) {
      colour |= 0x80;
    }
  }
  return static_cast<std::uint8_t>(colour);
}

} // namespace

void Vera::draw_text(std::size_t index) {
  const Layer& layer = line_layers_[1][index];
  auto& pixels = layer_pixels_[index];
  const int width_mask = (1 << (layer.map_width_log2 + layer.tile_width_log2)) - 1;
  const int height_mask = (1 << (layer.map_height_log2 + layer.tile_height_log2)) - 1;
  // The vertical scroll is a line quicker than the rest
  const int y = (static_cast<int>(source_y_ >> 16) + line_layers_[0][index].vscroll) & height_mask;
  const auto row = static_cast<std::uint32_t>((y >> layer.tile_height_log2) << layer.map_width_log2);
  const auto line = static_cast<std::uint32_t>(y & ((1 << layer.tile_height_log2) - 1));
  const int tile_bytes_log2 = layer.tile_width_log2 + layer.tile_height_log2 - 3;

  int x = 0;
  while (x < kWidth) {
    const int source = (x + layer.hscroll) & width_mask;
    const std::uint32_t map = layer.map_base + (row + static_cast<std::uint32_t>(source >> layer.tile_width_log2)) * 2;
    const std::uint32_t tile = byte_at(map);
    const std::uint8_t attribute = byte_at(map + 1);
    const auto ink = static_cast<std::uint8_t>(layer.text_256 ? attribute : attribute & 0x0F);
    const auto paper = static_cast<std::uint8_t>(layer.text_256 ? 0 : attribute >> 4);
    const int column = (source & ((1 << layer.tile_width_log2) - 1)) >> 3;
    const std::uint8_t bits = byte_at(layer.tile_base + (tile << tile_bytes_log2) +
                                      (line << (layer.tile_width_log2 - 3)) + static_cast<std::uint32_t>(column));
    for (int bit = source & 7; bit < 8 && x < kWidth; ++bit) {
      pixels[static_cast<std::size_t>(x)] = (bits & (0x80 >> bit)) != 0 ? ink : paper;
      ++x;
    }
  }
}

void Vera::draw_tiles(std::size_t index) {
  const Layer& layer = line_layers_[1][index];
  auto& pixels = layer_pixels_[index];
  const int width_mask = (1 << (layer.map_width_log2 + layer.tile_width_log2)) - 1;
  const int height_mask = (1 << (layer.map_height_log2 + layer.tile_height_log2)) - 1;
  const int y = (static_cast<int>(source_y_ >> 16) + line_layers_[0][index].vscroll) & height_mask;
  const auto row = static_cast<std::uint32_t>((y >> layer.tile_height_log2) << layer.map_width_log2);
  const int tile_width = 1 << layer.tile_width_log2;
  const int line = y & ((1 << layer.tile_height_log2) - 1);
  const int flipped_line = line ^ ((1 << layer.tile_height_log2) - 1);
  const int line_bytes_log2 = layer.tile_width_log2 + layer.depth_log2 - 3;
  const int bits = 1 << layer.depth_log2;
  const int mask = (1 << bits) - 1;

  int x = 0;
  while (x < kWidth) {
    const int source = (x + layer.hscroll) & width_mask;
    const std::uint32_t map = layer.map_base + (row + static_cast<std::uint32_t>(source >> layer.tile_width_log2)) * 2;
    const std::uint8_t attribute = byte_at(map + 1);
    const std::uint32_t tile = byte_at(map) | (static_cast<std::uint32_t>(attribute & 3) << 8);
    const bool flip_x = (attribute & 4) != 0;
    const bool flip_y = (attribute & 8) != 0;
    const std::uint32_t data = layer.tile_base + (tile << (line_bytes_log2 + layer.tile_height_log2)) +
                               (static_cast<std::uint32_t>(flip_y ? flipped_line : line) << line_bytes_log2);
    for (int column = source & (tile_width - 1); column < tile_width && x < kWidth; ++column) {
      const int at = (flip_x ? tile_width - 1 - column : column) << layer.depth_log2; // in bits
      const int value = byte_at(data + static_cast<std::uint32_t>(at >> 3));
      pixels[static_cast<std::size_t>(x)] =
          offset_colour((value >> (8 - bits - (at & 7))) & mask, attribute & 0xF0, layer.text_256);
      ++x;
    }
  }
}

void Vera::draw_bitmap(std::size_t index) {
  const Layer& layer = line_layers_[1][index];
  auto& pixels = layer_pixels_[index];
  const int bits = 1 << layer.depth_log2;
  const int mask = (1 << bits) - 1;
  const int offset = layers_[index].palette_offset << 4;
  const int y = static_cast<int>(source_y_ >> 16) % kHeight;
  const std::uint32_t data = layer.tile_base + static_cast<std::uint32_t>((y * layer.bitmap_width * bits) >> 3);
  for (int x = 0; x < layer.bitmap_width; ++x) {
    const int at = x << layer.depth_log2;
    const int value = byte_at(data + static_cast<std::uint32_t>(at >> 3));
    pixels[static_cast<std::size_t>(x)] =
        offset_colour((value >> (8 - bits - (at & 7))) & mask, offset, layer.text_256);
  }
  if (layer.bitmap_width < kWidth) {
    std::copy_n(pixels.begin(), layer.bitmap_width, pixels.begin() + layer.bitmap_width);
  }
}

void Vera::draw_layer(std::size_t index) {
  if ((composer_[0] & (0x10 << index)) == 0) {
    layer_pixels_[index].fill(0);
  } else if (line_layers_[1][index].bitmap) {
    draw_bitmap(index);
  } else if (line_layers_[1][index].text) {
    draw_text(index);
  } else {
    draw_tiles(index);
  }
}

void Vera::draw_sprites() {
  sprite_pixels_.fill(0);
  sprite_depths_.fill(0);
  if ((composer_[0] & 0x40) == 0) {
    return;
  }
  sprite_masks_.fill(0);
  const auto line = static_cast<int>(source_y_ >> 16);
  int clocks = kSpriteClocks;
  for (const Sprite& sprite : sprites_) {
    if (--clocks == 0) {
      return;
    }
    const int width = 1 << sprite.width_log2;
    const int height = 1 << sprite.height_log2;
    if (sprite.depth == 0 || line < sprite.y || line >= sprite.y + height) {
      continue;
    }
    const int y = sprite.flip_y ? height - 1 - (line - sprite.y) : line - sprite.y;
    const std::uint32_t data =
        sprite.address + (static_cast<std::uint32_t>(y) << (sprite.width_log2 - (sprite.deep ? 0 : 1)));
    const int fetch_mask = sprite.deep ? 3 : 7;
    for (int column = 0; column < width; ++column) {
      const int x = sprite.x + column;
      if (x < 0 || x >= kWidth) {
        continue;
      }
      if ((column & fetch_mask) == 0 && --clocks == 0) {
        return;
      }
      if (--clocks == 0) {
        return;
      }
      const int source = sprite.flip_x ? width - 1 - column : column;
      int colour = 0;
      if (sprite.deep) {
        colour = byte_at(data + static_cast<std::uint32_t>(source));
      } else {
        const std::uint8_t pair = byte_at(data + static_cast<std::uint32_t>(source >> 1));
        colour = (source & 1) != 0 ? pair & 0x0F : pair >> 4;
      }
      if (colour == 0) {
        continue;
      }
      const auto at = static_cast<std::size_t>(x);
      collisions_ |= sprite_masks_[at] & sprite.collision_mask;
      sprite_masks_[at] |= sprite.collision_mask;
      if (sprite.depth > sprite_depths_[at]) {
        sprite_pixels_[at] = offset_colour(colour, sprite.palette_offset, false);
        sprite_depths_[at] = static_cast<std::uint8_t>(sprite.depth);
      }
    }
  }
}

// Draws the line as far as `end`, with the registers and the palette as they now are.
void Vera::draw_to(int end) {
  if (line_ < 0 || end <= drawn_to_) {
    return;
  }
  // The sprites' collisions are the machine's to see, whether or not the picture is
  if (!sprites_drawn_) {
    draw_sprites();
    sprites_drawn_ = true;
  }
  const int start = drawn_to_;
  drawn_to_ = end;
  if (!draw_) {
    return;
  }
  for (std::size_t layer = 0; layer < 2; ++layer) {
    if (!layer_drawn_[layer]) {
      draw_layer(layer);
      layer_drawn_[layer] = true;
    }
  }

  std::uint32_t* out = &picture_[static_cast<std::size_t>(line_) * kWidth];
  const int top = composer_[6] * 2;
  const int bottom = composer_[7] * 2;
  const bool border = line_ < top || line_ >= bottom;
  const int left = border ? kWidth : std::min(composer_[4] * 4, kWidth);
  const int right = border ? 0 : std::min(composer_[5] * 4, kWidth);
  const std::uint32_t scale = static_cast<std::uint32_t>(composer_[1]) << 9;
  const bool off = output() == 0;
  const std::uint32_t border_colour = colours_[composer_[3]];
  for (int x = start; x < end; ++x) {
    if (off) {
      out[x] = 0xFF000000u;
      continue;
    }
    if (x < left || x >= right) {
      out[x] = border_colour;
      continue;
    }
    const std::size_t source = source_x_ >> 16;
    source_x_ += scale;
    std::uint8_t colour = 0;
    if (source < static_cast<std::size_t>(kWidth)) {
      const std::uint8_t back = layer_pixels_[0][source];
      const std::uint8_t front = layer_pixels_[1][source];
      const std::uint8_t sprite = sprite_pixels_[source];
      const int depth = sprite_depths_[source];
      if (depth == 3 && sprite != 0) {
        colour = sprite;
      } else if (front != 0) {
        colour = front;
      } else if (depth == 2 && sprite != 0) {
        colour = sprite;
      } else {
        colour = back != 0 || depth != 1 ? back : sprite;
      }
    }
    out[x] = colours_[colour];
  }
  // Without interlacing, the television modes show each line of a field twice
  if (television() && (composer_[0] & 8) != 0) {
    const std::size_t other = static_cast<std::size_t>(line_ ^ 1) * kWidth;
    std::copy(out + start, out + end, picture_.begin() + static_cast<std::ptrdiff_t>(other) + start);
  }
}

} // namespace vitrine::devices
