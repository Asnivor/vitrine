// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/{WsPpu,WsConsole}.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/aswan/aswan_video.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kSpriteLine = AswanVideo::kHeight; // the sprites are copied in it
constexpr int kShowLine = kSpriteLine + 1;       // the last line's dots are out
constexpr std::size_t kColourTable = 0xFE00;

} // namespace

void AswanVideo::power_on() {
  ram_mask_ = kind_ == AswanKind::Aswan ? 0x3FFF : 0xFFFF;
  dot_ = 0;
  line_ = 0;
  mode_ = next_mode_ = Mode::Grey;
  set_ = latched_ = {};
  backdrop_ = marked_line_ = 0;
  sprite_table_ = first_sprite_ = sprite_count_ = sprites_now_ = 0;
  maps_ = panel_ = segments_ = 0;
  last_line_ = kLines - 1;
  porch_ = kind_ == AswanKind::Sphinx2 ? 0 : 155;
  asleep_ = off_ = false;
  shades_.fill(0);
  pens_.fill(0);
  crystal_.fill(0);
  sprites_.fill(0);
  rows_ = {};
  drawn_.fill(kWhite);
  shown_.fill(kWhite);
  finished_ = false;
}

void AswanVideo::skip_boot() {
  panel_ = 1;
  if (kind_ != AswanKind::Aswan) {
    line_ = 127;
    dot_ = 232;
    return;
  }
  line_ = 26;
  dot_ = 53;
  constexpr std::array<std::uint8_t, 8> kShades = {0, 2, 4, 6, 8, 10, 12, 15};
  constexpr std::size_t kSpritePens = 32;
  shades_ = kShades;
  for (std::size_t palette = 0; palette < 7; ++palette) { // from the darkest to the lightest but one
    constexpr std::array<std::uint8_t, 7> kLast = {7, 5, 4, 3, 2, 1, 0};
    pens_[palette * 4 + 3] = kLast[palette];
  }
  constexpr std::array<std::uint8_t, 4> kFirstSprites = {0, 3, 5, 7};
  std::ranges::copy(kFirstSprites, pens_.begin() + kSpritePens);
}

bool AswanVideo::take_shown() {
  const bool finished = finished_;
  finished_ = false;
  return finished;
}

// ---- time ----

AswanVideo::Event AswanVideo::clock() {
  if (line_ == kSpriteLine) {
    copy_sprites();
  }
  const int dot = dot_++;
  if (dot < kWidth) {
    if (line_ > 0 && line_ <= kHeight) {
      const auto row = static_cast<std::size_t>(line_ - 1);
      const auto column = static_cast<std::size_t>(dot);
      drawn_[row * kWidth + column] = colour_of(rows_[row & 1][column]);
    }
    return Event::None;
  }
  if (dot == kWidth) {
    if (line_ < kHeight) {
      draw_line();
    }
    return Event::Blank;
  }
  if (dot < kLineClocks - 1) {
    return Event::None;
  }
  dot_ = 0;
  end_line();
  return Event::Line;
}

void AswanVideo::end_line() {
  ++line_;
  latched_ = set_;
  if (line_ > last_line_) {
    if (line_ <= kShowLine) { // a picture that is short of lines
      show();
    }
    mode_ = next_mode_;
    line_ = 0;
  } else if (line_ == kShowLine) {
    show();
  }
}

void AswanVideo::show() {
  if (asleep_ || off_ || (panel_ & 1) == 0 || last_line_ == 0xFF) {
    drawn_.fill(kWhite);
  } else if (last_line_ < kHeight) {
    std::fill(drawn_.begin() + last_line_ * kWidth, drawn_.end(), kWhite);
  }
  shown_ = drawn_;
  finished_ = true;
}

void AswanVideo::copy_sprites() {
  if (dot_ == 0) {
    sprites_now_ = sprite_count_;
  }
  const unsigned table = static_cast<unsigned>(sprite_table_) << 9 & address_mask();
  const unsigned at = static_cast<unsigned>(dot_) * 2;
  for (const unsigned index : {at, at + 1}) {
    sprites_[index] = ram(table + ((first_sprite_ * 4U + index) & 0x1FF));
  }
}

// ---- a line ----

void AswanVideo::draw_line() {
  auto& row = rows_[static_cast<std::size_t>(line_ & 1)];
  row.fill({});
  if ((set_.control & kSprites) != 0) {
    draw_sprites(row);
  }
  for (const std::size_t index : {std::size_t{0}, std::size_t{1}}) {
    if ((latched_.control & (kBack << index)) != 0) {
      draw_layer(index, row);
    }
  }
}

// A dot of a tile whose row begins at `row`.
unsigned AswanVideo::pixel(unsigned row, unsigned column) const {
  if (mode_ == Mode::Packed) {
    return ram(row + column / 2) >> ((column & 1) != 0 ? 0 : 4) & 0x0F;
  }
  const unsigned bit = 7 - column;
  unsigned colour = 0;
  for (unsigned plane = 0; plane < (four_bits() ? 4U : 2U); ++plane) {
    colour |= (ram(row + plane) >> bit & 1U) << plane;
  }
  return colour;
}

void AswanVideo::draw_sprites(std::array<Dot, kWidth>& row) const {
  constexpr int kSize = 8;
  constexpr int kMost = 32; // in a line
  const unsigned row_bytes = four_bits() ? 4 : 2;
  const unsigned tiles = four_bits() ? 0x4000 : 0x2000;
  int count = 0;
  for (std::size_t at = 0; at < sprites_now_ * std::size_t{4} && at < sprites_.size() && count < kMost; at += 4) {
    const unsigned attributes = sprites_[at + 1];
    const int top = sprites_[at + 2];
    const int down = (line_ - top) & 0xFF;
    if (down >= kSize || line_ >= top + kSize) {
      continue;
    }
    ++count;
    const unsigned tile = sprites_[at] | (attributes & 1) << 8;
    const auto palette = static_cast<std::uint8_t>((attributes >> 1 & 7) + 8);
    const bool outside = (attributes & 0x10) != 0;
    const std::uint8_t priority = (attributes & 0x20) != 0 ? 2 : 1;
    const unsigned mirror = (attributes & 0x40) != 0 ? 7 : 0;
    const unsigned flip = (attributes & 0x80) != 0 ? 7 : 0;
    const unsigned address = tiles + (tile * kSize + (static_cast<unsigned>(down) ^ flip)) * row_bytes;
    for (unsigned column = 0; column < kSize; ++column) {
      const unsigned x = (sprites_[at + 3] + column) & 0xFF;
      if (x >= kWidth || row[x].priority != 0) {
        continue;
      }
      if ((latched_.control & kSpriteWindow) != 0 && outside == latched_.sprites.holds(static_cast<int>(x), line_)) {
        continue;
      }
      const unsigned colour = pixel(address, column ^ mirror);
      if (solid(palette, colour)) {
        row[x] = {palette, static_cast<std::uint8_t>(colour), priority};
      }
    }
  }
}

void AswanVideo::draw_layer(std::size_t index, std::array<Dot, kWidth>& row) const {
  const Layer& layer = latched_.layers[index];
  const unsigned row_bytes = four_bits() ? 4 : 2;
  const auto priority = static_cast<std::uint8_t>(index + 1);
  const bool front = index == 1;
  const unsigned y = (static_cast<unsigned>(line_) + layer.y) & 0xFF;
  const unsigned map = (layer.map & address_mask()) + y / 8 * 64;
  unsigned entry = 0;
  unsigned address = 0;
  for (int dot = 0; dot < kWidth; ++dot) {
    const unsigned x = (static_cast<unsigned>(dot) + layer.x) & 0xFF;
    if (dot == 0 || x % 8 == 0) {
      const unsigned at = map + x / 8 * 2;
      entry = ram(at) | static_cast<unsigned>(ram(at + 1)) << 8;
      const unsigned down = y % 8 ^ ((entry & 0x8000) != 0 ? 7U : 0U);
      const bool second = mode_ != Mode::Grey && (entry & 0x2000) != 0;
      const unsigned tiles = four_bits() ? (second ? 0x8000 : 0x4000) : (second ? 0x4000 : 0x2000);
      address = tiles + ((entry & 0x1FF) * 8 + down) * row_bytes;
    }
    Dot& to = row[static_cast<std::size_t>(dot)];
    if (to.priority >= priority) {
      continue;
    }
    if (front && (latched_.control & kFrontWindow) != 0 &&
        ((latched_.control & kOutside) != 0) == latched_.front.holds(dot, line_)) {
      continue;
    }
    const auto palette = static_cast<std::uint8_t>(entry >> 9 & 15);
    const unsigned colour = pixel(address, x % 8 ^ ((entry & 0x4000) != 0 ? 7U : 0U));
    if (solid(palette, colour)) {
      to = {palette, static_cast<std::uint8_t>(colour), priority};
    }
  }
}

std::uint16_t AswanVideo::grey(unsigned shade) const {
  const unsigned light = shades_[shade & 7] ^ 0x0FU;
  return static_cast<std::uint16_t>(light * 0x111);
}

std::uint16_t AswanVideo::colour_of(const Dot& dot) const {
  if (mode_ == Mode::Grey) {
    return grey(dot.priority == 0 ? backdrop_ : pens_[dot.palette * std::size_t{4} + dot.colour]);
  }
  const std::size_t pen = dot.priority == 0 ? backdrop_ : dot.palette * std::size_t{16} + dot.colour;
  const std::size_t address = kColourTable + pen * 2;
  return static_cast<std::uint16_t>(ram(address) | (ram(address + 1) & 0x0F) << 8);
}

// ---- ports ----

void AswanVideo::set_mode(std::uint8_t mode) {
  if ((mode & 0x80) == 0) {
    next_mode_ = Mode::Grey;
  } else if ((mode & 0x40) == 0) {
    next_mode_ = Mode::TwoBits;
  } else {
    next_mode_ = (mode & 0x20) != 0 ? Mode::Packed : Mode::FourBits;
  }
}

std::uint8_t AswanVideo::read(unsigned port, bool colour) const {
  const auto of_window = [port](const Window& window) {
    const std::array<std::uint8_t, 4> all = {window.left, window.top, window.right, window.bottom};
    return all[port & 3];
  };
  const auto pair = [](std::uint8_t low, std::uint8_t high) { return static_cast<std::uint8_t>(low | high << 4); };
  if (port >= 0x70) {
    return crystal_[port & 7];
  }
  if (port >= 0x20) {
    const std::size_t pen = (port - 0x20) * std::size_t{2};
    return pair(pens_[pen], pens_[pen + 1]);
  }
  switch (port) {
  case 0x00:
    return set_.control;
  case 0x01:
    return static_cast<std::uint8_t>(backdrop_ & (colour ? 0xFF : 0x07));
  case 0x02:
    return static_cast<std::uint8_t>(line_);
  case 0x03:
    return marked_line_;
  case 0x04:
    return static_cast<std::uint8_t>(sprite_table_ & (colour ? 0x3F : 0x1F));
  case 0x05:
    return first_sprite_;
  case 0x06:
    return sprite_count_;
  case 0x07:
    return static_cast<std::uint8_t>(maps_ & (colour ? 0xFF : 0x77));
  case 0x08:
  case 0x09:
  case 0x0A:
  case 0x0B:
    return of_window(set_.front);
  case 0x0C:
  case 0x0D:
  case 0x0E:
  case 0x0F:
    return of_window(set_.sprites);
  case 0x10:
  case 0x12:
    return set_.layers[port >> 1 & 1].x;
  case 0x11:
  case 0x13:
    return set_.layers[port >> 1 & 1].y;
  case 0x14:
    return panel_;
  case 0x15:
    return segments_;
  case 0x16:
    return last_line_;
  case 0x17:
    return porch_;
  case 0x1C:
  case 0x1D:
  case 0x1E:
  case 0x1F: {
    const std::size_t shade = (port & 3) * std::size_t{2};
    return pair(shades_[shade], shades_[shade + 1]);
  }
  case 0x1A:
  case 0x1B:
    return 0;
  default:
    return kind_ == AswanKind::Aswan ? 0x90 : 0;
  }
}

void AswanVideo::write(unsigned port, std::uint8_t value) {
  const bool first = kind_ == AswanKind::Aswan;
  const auto into = [](Window& window, unsigned side, std::uint8_t to) {
    const std::array<std::uint8_t*, 4> all = {&window.left, &window.top, &window.right, &window.bottom};
    *all[side & 3] = to;
  };
  if (port >= 0x70) {
    crystal_[port & 7] = value;
    return;
  }
  if (port >= 0x20) {
    const std::size_t pen = (port - 0x20) * std::size_t{2};
    if ((port & 9) != 8) { // half of the palettes have a hole for their first
      pens_[pen] = value & 7;
    }
    pens_[pen + 1] = value >> 4 & 7;
    return;
  }
  switch (port) {
  case 0x00:
    set_.control = value & 0x3F;
    break;
  case 0x01:
    backdrop_ = static_cast<std::uint8_t>(value & (first ? 0x07 : 0xFF));
    break;
  case 0x03:
    marked_line_ = value;
    break;
  case 0x04:
    sprite_table_ = static_cast<std::uint8_t>(value & (first ? 0x1F : 0x3F));
    break;
  case 0x05:
    first_sprite_ = value & 0x7F;
    break;
  case 0x06:
    sprite_count_ = value;
    break;
  case 0x07:
    maps_ = static_cast<std::uint8_t>(value & (first ? 0x77 : 0xFF));
    set_.layers[0].map = static_cast<std::uint16_t>((maps_ & 0x0F) << 11);
    set_.layers[1].map = static_cast<std::uint16_t>((maps_ & 0xF0) << 7);
    break;
  case 0x08:
  case 0x09:
  case 0x0A:
  case 0x0B:
    into(set_.front, port, value);
    break;
  case 0x0C:
  case 0x0D:
  case 0x0E:
  case 0x0F:
    into(set_.sprites, port, value);
    break;
  case 0x10:
  case 0x12:
    set_.layers[port >> 1 & 1].x = value;
    break;
  case 0x11:
  case 0x13:
    set_.layers[port >> 1 & 1].y = value;
    break;
  case 0x14: {
    constexpr std::array<std::uint8_t, 3> kThere = {0xF1, 0xF3, 0x01};
    panel_ = value & kThere[static_cast<std::size_t>(kind_)];
    break;
  }
  case 0x15:
    segments_ = value & 0x3F;
    break;
  case 0x16:
    last_line_ = value;
    break;
  case 0x17:
    if (kind_ != AswanKind::Sphinx2) {
      porch_ = value;
    }
    break;
  case 0x1C:
  case 0x1D:
  case 0x1E:
  case 0x1F: {
    const std::size_t shade = (port & 3) * std::size_t{2};
    shades_[shade] = value & 0x0F;
    shades_[shade + 1] = value >> 4;
    break;
  }
  default:
    break;
  }
}

void AswanVideo::sync_lines(emu::StateArchive& archive, Lines& lines) {
  archive.sync("control", lines.control);
  for (Layer& layer : lines.layers) {
    archive.sync("map", layer.map);
    archive.sync("x", layer.x);
    archive.sync("y", layer.y);
  }
  for (Window* window : {&lines.front, &lines.sprites}) {
    archive.sync("left", window->left);
    archive.sync("top", window->top);
    archive.sync("right", window->right);
    archive.sync("bottom", window->bottom);
  }
}

void AswanVideo::sync_state(emu::StateArchive& archive) {
  archive.section("aswan_video", 1, [&] {
    archive.sync("dot", dot_);
    archive.sync("line", line_);
    archive.sync("mode", mode_);
    archive.sync("next_mode", next_mode_);
    sync_lines(archive, set_);
    sync_lines(archive, latched_);
    archive.sync("backdrop", backdrop_);
    archive.sync("marked_line", marked_line_);
    archive.sync("sprite_table", sprite_table_);
    archive.sync("first_sprite", first_sprite_);
    archive.sync("sprite_count", sprite_count_);
    archive.sync("sprites_now", sprites_now_);
    archive.sync("maps", maps_);
    archive.sync("panel", panel_);
    archive.sync("segments", segments_);
    archive.sync("last_line", last_line_);
    archive.sync("porch", porch_);
    archive.sync("asleep", asleep_);
    archive.sync("off", off_);
    archive.sync_array("shades", std::span(shades_));
    archive.sync_array("pens", std::span(pens_));
    archive.sync_array("crystal", std::span(crystal_));
    archive.sync_array("sprites", std::span(sprites_));
    for (auto& row : rows_) {
      for (Dot& dot : row) {
        archive.sync("palette", dot.palette);
        archive.sync("colour", dot.colour);
        archive.sync("priority", dot.priority);
      }
    }
    archive.sync_array("drawn", std::span(drawn_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync("finished", finished_);
  });
}

} // namespace vitrine::devices
