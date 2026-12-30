// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/{sprites,sprites_xor,turtle}.cpp

#include "cores/neo6502/data_tables.h"
#include "cores/neo6502/display.h"
#include "cores/neo6502/maths.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::neo6502 {

namespace {

constexpr int kSmall = 16;
constexpr int kTurtleColour = 3;

// Where a sprite's place is in it, by its anchor's number, in halves of its size: 0 is the middle, 1 to 9 are as on a
// keypad.
constexpr std::array<int, 10> kAnchorX = {1, 0, 1, 2, 0, 1, 2, 0, 1, 2};
constexpr std::array<int, 10> kAnchorY = {1, 2, 2, 2, 1, 1, 1, 0, 0, 0};

} // namespace

void Display::reset_sprites() {
  sprites_drawn_ = 0;
  sprites_.fill({});
  turtle_sprite_ = -1;
  turtle_angle_ = 0;
  turtle_colour_ = 7;
  for (std::uint8_t& pixel : memory_.picture) {
    pixel &= 0x0F;
  }
}

// Sprites are exclusive-ored into the picture's high nibbles, so drawing one again takes it out.
void Display::draw_sprite(const Sprite& sprite) {
  constexpr int kRight = kWidth - 1;
  const int size = sprite.size;
  if (sprite.x < -size || sprite.x > kRight) {
    return;
  }
  const bool mirrored = (sprite.mirror & 1) != 0;
  int image = 0;
  int bytes = size / 2;
  if (sprite.x + size > kRight) {
    bytes -= (sprite.x + size - kRight) / 2;
    image += mirrored ? size / 2 - bytes : 0;
  }
  int next = size / 2;
  if ((sprite.mirror & 2) != 0) {
    image += (size - 1) * size / 2;
    next = -next;
  }
  int at = sprite.x + sprite.y * kWidth;
  if (sprite.x < 0) {
    const int off = (1 - sprite.x) / 2;
    at += off * 2;
    image += mirrored ? 0 : off;
    bytes -= off;
  }
  const auto pair = [&](int offset) -> int {
    return sprite.address == kTurtlePicture ? turtle_picture_[static_cast<std::size_t>(offset & 0x7F)]
                                            : memory_.object(sprite.address + offset);
  };
  for (int row = 0; row < size; ++row, at += kWidth, image += next) {
    if (sprite.y + row < 0 || sprite.y + row >= kHeight) {
      continue;
    }
    for (int i = 0; i < bytes; ++i) {
      const int colours = pair(mirrored ? image + bytes - 1 - i : image + i);
      const int left = mirrored ? colours << 4 & 0xF0 : colours & 0xF0;
      const int right = mirrored ? colours & 0xF0 : colours << 4 & 0xF0;
      const auto to = static_cast<std::size_t>(at + i * 2);
      memory_.picture[to] = static_cast<std::uint8_t>(memory_.picture[to] ^ left);
      memory_.picture[to + 1] = static_cast<std::uint8_t>(memory_.picture[to + 1] ^ right);
    }
  }
}

void Display::hide_sprite(int id) {
  if (id >= static_cast<int>(sprites_.size())) {
    return;
  }
  Sprite& sprite = sprites_[static_cast<std::size_t>(id)];
  if (sprite.drawn) {
    draw_sprite(sprite);
    sprite.drawn = false;
    --sprites_drawn_;
  }
  sprite.visible = false;
}

std::uint8_t Display::sprite_position(int parameters) {
  const int id = memory_.read(parameters);
  if (id >= static_cast<int>(sprites_.size())) {
    return 1;
  }
  memory_.write_word(parameters + 1, sprites_[static_cast<std::size_t>(id)].centre_x);
  memory_.write_word(parameters + 3, sprites_[static_cast<std::size_t>(id)].centre_y);
  return 0;
}

void Display::unpack_turtle(int angle) {
  std::size_t to = 0;
  for (int row = 0; row < kSmall; ++row) {
    int bits = kTurtle[static_cast<std::size_t>(angle * kSmall + row)];
    for (int i = 0; i < kSmall / 2; ++i, bits <<= 2) {
      turtle_picture_[to++] = static_cast<std::uint8_t>(((bits & 0x8000) != 0 ? turtle_colour_ << 4 : 0) |
                                                        ((bits & 0x4000) != 0 ? turtle_colour_ : 0));
    }
  }
}

std::uint8_t Display::update_sprite(std::span<const std::uint8_t, 8> parameters) {
  const int id = parameters[0];
  if (id >= static_cast<int>(sprites_.size())) {
    return 1;
  }
  // 0x80, or 0x80xx of a place, leaves a thing as it is.
  const int x = parameters[1] | parameters[2] << 8;
  const int y = parameters[3] | parameters[4] << 8;
  const std::uint8_t image = parameters[5];
  const std::uint8_t mirror = parameters[6];
  const std::uint8_t anchor = parameters[7];
  Sprite& sprite = sprites_[static_cast<std::size_t>(id)];
  const bool moved = (x & 0xFF00) != 0x8000 && (sprite.x != x || sprite.y != y);
  const bool image_changed = image != 0x80 && image != sprite.image;
  const bool mirror_changed = mirror != 0x80 && mirror != sprite.mirror;
  const bool anchor_changed = anchor != 0x80 && anchor != sprite.anchor;
  const bool turtle = id == turtle_sprite_;
  if (!moved && !image_changed && !mirror_changed && !anchor_changed && !turtle) {
    return 0;
  }
  if (sprite.drawn) {
    draw_sprite(sprite);
    --sprites_drawn_;
    sprite.drawn = false;
  }
  if (mirror_changed) {
    sprite.mirror = mirror;
  }
  if (anchor_changed) {
    if (anchor >= kAnchorX.size()) {
      return 1;
    }
    sprite.anchor = anchor;
  }
  if (image_changed && !turtle) {
    sprite.image = image;
    sprite.size = (image & 0x40) != 0 ? 32 : kSmall;
    const int address = find_image(sprite.size == kSmall ? 1 : 2, image & 0x3F);
    if (address < 0) {
      return 2;
    }
    sprite.address = address;
  }
  if (turtle) {
    sprite.size = kSmall;
    sprite.image = kSmall;
    sprite.address = kTurtlePicture;
    unpack_turtle(turtle_angle_);
  }
  if (moved) {
    sprite.x = static_cast<std::int16_t>(x - kAnchorX[sprite.anchor] * sprite.size / 2);
    sprite.y = static_cast<std::int16_t>(y - kAnchorY[sprite.anchor] * sprite.size / 2);
    sprite.centre_x = static_cast<std::int16_t>(x);
    sprite.centre_y = static_cast<std::int16_t>(y);
    sprite.visible = true;
  }
  if (sprite.visible) {
    draw_sprite(sprite);
    ++sprites_drawn_;
    sprite.drawn = true;
  }
  return 0;
}

bool Display::sprites_touch(int a, int b, int distance, std::uint8_t& error) const {
  if (a >= static_cast<int>(sprites_.size()) || b >= static_cast<int>(sprites_.size())) {
    error = 1;
    return false;
  }
  const Sprite& first = sprites_[static_cast<std::size_t>(a)];
  const Sprite& second = sprites_[static_cast<std::size_t>(b)];
  if (!first.visible || !second.visible) {
    return false;
  }
  const std::int64_t dx = first.centre_x - second.centre_x;
  const std::int64_t dy = first.centre_y - second.centre_y;
  return static_cast<std::int32_t>(dx * dx + dy * dy) <= distance * distance;
}

void Display::start_turtle(std::uint8_t sprite) {
  turtle_id_ = sprite;
  turtle_shown_ = false;
  home_turtle();
}

void Display::turn_turtle(int degrees) {
  turtle_turn_ = (turtle_turn_ + degrees % 360) % 360;
  update_turtle();
}

void Display::home_turtle() {
  turtle_turn_ = 0;
  turtle_x_ = kWidth / 2;
  turtle_y_ = kHeight / 2;
  update_turtle();
}

void Display::move_turtle(int distance, std::uint8_t colour, bool draw) {
  if (distance == 0) {
    return;
  }
  const int from_x = to_int(turtle_x_);
  const int from_y = to_int(turtle_y_);
  const double angle = (turtle_turn_ + 270) * 3.1415926 / 180;
  turtle_x_ += cosine(angle) * distance;
  turtle_y_ += sine(angle) * distance;
  if (draw) {
    paint_.keep = 0;
    paint_.flip = colour & 0x0F;
    line(from_x, from_y, to_int(turtle_x_), to_int(turtle_y_));
  }
  update_turtle();
}

void Display::show_turtle(bool shown) {
  turtle_shown_ = shown;
  update_turtle();
}

void Display::update_turtle() {
  if (!turtle_shown_) {
    hide_sprite(turtle_id_);
    return;
  }
  turtle_sprite_ = turtle_id_;
  turtle_angle_ = static_cast<std::int16_t>((turtle_turn_ + 360) % 360);
  turtle_colour_ = kTurtleColour;
  const int x = to_int(turtle_x_ + 0.5);
  const int y = to_int(turtle_y_ + 0.5);
  const std::array<std::uint8_t, 8> parameters = {turtle_id_,
                                                  static_cast<std::uint8_t>(x),
                                                  static_cast<std::uint8_t>(x >> 8),
                                                  static_cast<std::uint8_t>(y),
                                                  static_cast<std::uint8_t>(y >> 8),
                                                  kSmall};
  static_cast<void>(update_sprite(parameters));
}

} // namespace vitrine::neo6502
