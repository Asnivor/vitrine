// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/sprites.h, vdu_sprites.h and agon_ps2.h

#include "cores/agon/vdp.h"
#include "cores/agon/vdp_shapes.h"

#include <algorithm>

namespace vitrine::agon {

namespace {

constexpr std::uint16_t kLastSystemPointer = 255;

} // namespace

void Vdp::sprite_command() {
  enum Command : std::uint8_t {
    SelectBitmap = 0,
    LoadBitmap = 1,
    FillBitmap = 2,
    DrawBitmap = 3,
    SelectSprite = 4,
    ClearFrames = 5,
    AddFrame = 6,
    Activate = 7,
    NextFrame = 8,
    PreviousFrame = 9,
    SetFrame = 10,
    Show = 11,
    Hide = 12,
    MoveTo = 13,
    MoveBy = 14,
    Refresh = 15,
    ResetAll = 16,
    ResetSprites = 17,
    SetPaint = 18,
    Hardware = 19,
    Software = 20,
    ReplaceFrame = 21,
    SelectLong = 0x20,
    BitmapFromBuffer = 0x21,
    AddFrameLong = 0x26,
    ReplaceFrameLong = 0x35,
    MakePointer = 0x40,
  };
  const int what = read();
  Context& c = context();
  const auto bitmap_number = [](int low) { return static_cast<std::uint16_t>(kFirstBitmap + low); };
  Sprite& sprite = sprites_[sprite_];
  switch (what) {
  case SelectBitmap:
    if (const int number = read(); number >= 0) {
      c.bitmap = bitmap_number(number);
    }
    break;
  case LoadBitmap: {
    const int width = read16();
    const int height = read16();
    if (height < 0) {
      return;
    }
    if (height == 0) {
      if (width <= 255) {
        bitmap_from_screen(bitmap_number(width));
      }
      return;
    }
    const std::size_t size = std::size_t{4} * static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (size > kMemory) {
      return;
    }
    std::vector<std::uint8_t> pixels(size);
    if (!read_bytes(pixels.data(), size)) {
      return;
    }
    clear_buffer(c.bitmap);
    if (BlockPtr block = new_block(size)) {
      block->bytes = std::move(pixels);
      buffers_[c.bitmap].push_back(std::move(block));
      make_bitmap(c.bitmap, 0, width, height);
    }
    break;
  }
  case FillBitmap: {
    const int width = read16();
    const int height = read16();
    std::array<std::uint8_t, 4> colour{};
    if (height < 0 || !read_bytes(colour.data(), colour.size())) {
      return;
    }
    clear_buffer(c.bitmap);
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (const BlockPtr block = create_buffer(c.bitmap, count * 4)) {
      for (std::size_t i = 0; i < block->bytes.size(); ++i) {
        block->bytes[i] = colour[i & 3];
      }
      spend(static_cast<std::uint32_t>(count / 2));
      make_bitmap(c.bitmap, 0, width, height);
    }
    break;
  }
  case DrawBitmap: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      draw_bitmap(x, y, false, true);
    }
    break;
  }
  case SelectSprite:
    if (const int number = read(); number >= 0) {
      sprite_ = static_cast<std::uint8_t>(number);
    }
    break;
  case ClearFrames:
    clear_sprite(sprite_);
    break;
  case AddFrame:
    if (const int number = read(); number >= 0) {
      set_sprite_frame(bitmap_number(number), false);
    }
    break;
  case Activate:
    if (const int count = read(); count >= 0) {
      activate_sprites(static_cast<std::uint8_t>(count));
    }
    break;
  case NextFrame:
    if (!sprite.frames.empty()) {
      sprite.frame = static_cast<std::uint8_t>((sprite.frame + std::size_t{1}) % sprite.frames.size());
    }
    break;
  case PreviousFrame:
    if (!sprite.frames.empty()) {
      sprite.frame =
          static_cast<std::uint8_t>(sprite.frame != 0 ? sprite.frame - std::size_t{1} : sprite.frames.size() - 1);
    }
    break;
  case SetFrame:
    if (const int number = read(); number >= 0 && static_cast<std::size_t>(number) < sprite.frames.size()) {
      sprite.frame = static_cast<std::uint8_t>(number);
    }
    break;
  case Show:
    sprite.visible = true;
    break;
  case Hide:
    sprite.visible = false;
    break;
  case MoveTo:
  case MoveBy: {
    const int x = read16();
    const int y = read16();
    if (y < 0) {
      return;
    }
    sprite.x = static_cast<std::int16_t>(what == MoveTo ? x : sprite.x + x);
    sprite.y = static_cast<std::int16_t>(what == MoveTo ? y : sprite.y + y);
    break;
  }
  case Refresh:
    refresh_sprites();
    break;
  case ResetAll:
    pointers_.clear();
    if (pointer_ > kLastSystemPointer) {
      pointer_ = 0;
    }
    reset_sprites();
    reset_bitmaps();
    c.bitmap = kFirstBitmap;
    std::ranges::fill(c.characters, kNone);
    cls();
    break;
  case ResetSprites:
    reset_sprites();
    break;
  case SetPaint:
    if (const int mode = read(); mode >= 0 && mode <= 7) {
      sprite.mode = static_cast<PaintMode>(mode);
      if (mode > 0) {
        sprite.hardware = false;
      }
    }
    break;
  case Hardware:
    if (has_variable(variable::kHardwareSprites)) {
      sprite.hardware = true;
    }
    break;
  case Software:
    sprite.hardware = false;
    break;
  case ReplaceFrame:
    if (const int number = read(); number >= 0) {
      set_sprite_frame(bitmap_number(number), true);
    }
    break;
  case SelectLong:
    if (const int number = read16(); number >= 0) {
      c.bitmap = static_cast<std::uint16_t>(number);
    }
    break;
  case BitmapFromBuffer: {
    const int width = read16();
    const int height = read16();
    if (height == 0) {
      bitmap_from_screen(static_cast<std::uint16_t>(width));
    } else if (const int format = height < 0 ? -1 : read(); format >= 0) {
      make_bitmap(c.bitmap, format, width, height);
    }
    break;
  }
  case AddFrameLong:
  case ReplaceFrameLong:
    if (const int number = read16(); number >= 0) {
      set_sprite_frame(static_cast<std::uint16_t>(number), what == ReplaceFrameLong);
    }
    break;
  case MakePointer: {
    const int hot_x = read();
    const int hot_y = read();
    const Bitmap* const shape = bitmap(c.bitmap);
    if (hot_y >= 0 && shape != nullptr) {
      pointers_[c.bitmap] = {c.bitmap, std::min(hot_x, shape->width - 1), std::min(hot_y, shape->height - 1)};
    }
    break;
  }
  default:
    break;
  }
}

// Bitmaps

const Bitmap* Vdp::bitmap(std::uint16_t id) const {
  const auto found = bitmaps_.find(id);
  return found == bitmaps_.end() ? nullptr : &found->second;
}

void Vdp::make_bitmap(std::uint16_t id, int format, int width, int height) {
  clear_bitmap(id);
  unmap_characters(id);
  const Buffer* const blocks = buffer(id);
  if (blocks == nullptr || blocks->size() != 1) {
    return;
  }
  Bitmap made;
  made.width = width;
  made.height = height;
  made.format = format == 1   ? BitmapFormat::Rgba2222
                : format == 2 ? BitmapFormat::Mask
                : format == 3 ? BitmapFormat::Native
                              : BitmapFormat::Rgba8888;
  made.foreground = context().graphics_colour;
  made.pixels = blocks->front();
  const auto pixels = static_cast<std::size_t>(width);
  const std::size_t row = format == 2 ? (pixels + 7) / 8 : format == 1 || format == 3 ? pixels : pixels * 4;
  if (made.pixels->bytes.size() == row * static_cast<std::size_t>(height)) {
    bitmaps_[id] = std::move(made);
  }
}

void Vdp::bitmap_from_screen(std::uint16_t id) {
  clear_buffer(id);
  const Rect rect = graphics_rect();
  const int width = rect.x2 - rect.x1 + 1;
  const int height = rect.y2 - rect.y1 + 1;
  if (width <= 0 || height <= 0) {
    return;
  }
  const BlockPtr block = create_buffer(id, static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  if (block != nullptr) {
    canvas_.copy_to_bitmap(rect.x1, rect.y1, width, height, block->bytes);
    spend(static_cast<std::uint32_t>(width * height) / 4);
    make_bitmap(id, 1, width, height);
  }
}

// The sprites that show it lose all of their frames.
void Vdp::clear_bitmap(std::uint16_t id) {
  if (bitmaps_.erase(id) == 0) {
    return;
  }
  for (std::size_t i = 0; i < sprites_.size(); ++i) {
    if (std::ranges::find(sprites_[i].frames, id) != sprites_[i].frames.end()) {
      clear_sprite(static_cast<std::uint8_t>(i));
    }
  }
}

void Vdp::reset_bitmaps() { bitmaps_.clear(); }

void Vdp::unmap_characters(std::uint16_t bitmap_id) { std::ranges::replace(context().characters, bitmap_id, kNone); }

// As AABBGGRR
std::uint8_t Vdp::bitmap_pixel(const Bitmap& bitmap, int x, int y) const {
  const auto& bytes = bitmap.pixels->bytes;
  const std::size_t at =
      static_cast<std::size_t>(y) * static_cast<std::size_t>(bitmap.width) + static_cast<std::size_t>(x);
  switch (bitmap.format) {
  case BitmapFormat::Rgba2222:
    return at < bytes.size() ? bytes[at] : std::uint8_t{0};
  case BitmapFormat::Rgba8888: {
    if (at * 4 + 3 >= bytes.size()) {
      return 0;
    }
    return static_cast<std::uint8_t>(bytes[at * 4] >> 6 | (bytes[at * 4 + 1] >> 6) << 2 |
                                     (bytes[at * 4 + 2] >> 6) << 4 | (bytes[at * 4 + 3] >> 6) << 6);
  }
  case BitmapFormat::Mask: {
    const std::size_t byte = static_cast<std::size_t>(y) * static_cast<std::size_t>((bitmap.width + 7) / 8) +
                             static_cast<std::size_t>(x >> 3);
    if (byte >= bytes.size() || (bytes[byte] << (x & 7) & 0x80) == 0) {
      return 0;
    }
    const Colour c = bitmap.foreground;
    return static_cast<std::uint8_t>(0xC0 | (c & 3) << 4 | (c & 0x0C) | c >> 4);
  }
  default:
    return 0;
  }
}

// Sprites

void Vdp::clear_sprite(std::uint8_t number) {
  Sprite& sprite = sprites_[number];
  sprite.visible = false;
  sprite.frame = 0;
  sprite.frames.clear();
}

void Vdp::set_sprite_frame(std::uint16_t bitmap_id, bool replace) {
  Sprite& sprite = sprites_[sprite_];
  const Bitmap* const shape = bitmap(bitmap_id);
  if (shape == nullptr || shape->format == BitmapFormat::Native || shape->format == BitmapFormat::Undefined) {
    return;
  }
  if (!replace) {
    sprite.frames.push_back(bitmap_id);
  } else if (sprite.frame < sprite.frames.size()) {
    sprite.frames[sprite.frame] = bitmap_id;
  }
  if (shape->format == BitmapFormat::Mask) {
    sprite.hardware = false;
  }
}

void Vdp::activate_sprites(std::uint8_t count) {
  if (active_sprites_ != count) {
    active_sprites_ = count;
    shown_sprites_.clear();
    drawn_ = true;
  }
}

// What the picture shows from now on
void Vdp::refresh_sprites() { shown_sprites_.assign(sprites_.begin(), sprites_.begin() + active_sprites_); }

void Vdp::draw_sprites(std::span<std::uint8_t> target, std::span<const Sprite> sprites, bool hardware) const {
  for (const Sprite& sprite : sprites) {
    if (!sprite.visible || sprite.hardware != hardware || sprite.frame >= sprite.frames.size()) {
      continue;
    }
    if (const Bitmap* const shape = bitmap(sprite.frames[sprite.frame])) {
      canvas_.draw_bitmap_on(target, sprite.x, sprite.y, shape->view(), {hardware ? PaintMode::Set : sprite.mode});
    }
  }
}

void Vdp::reset_sprites() {
  if (active_sprites_ != 0) {
    for (Sprite& sprite : sprites_) {
      sprite.visible = false;
    }
    refresh_sprites();
  }
  const bool hardware = has_variable(variable::kHardwareSprites) && has_variable(variable::kAutomaticHardware);
  for (std::size_t i = 0; i < sprites_.size(); ++i) {
    sprites_[i].hardware = hardware;
    clear_sprite(static_cast<std::uint8_t>(i));
  }
  activate_sprites(0);
  sprite_ = 0;
}

// The mouse pointer

void Vdp::show_pointer() { pointer_visible_ = pointer_ <= kLastSystemPointer || pointers_.contains(pointer_); }

void Vdp::set_pointer(std::uint16_t number) {
  if (pointer_visible_ && number == pointer_) {
    return;
  }
  if (number > kLastSystemPointer && !pointers_.contains(number)) {
    pointer_visible_ = false;
    return;
  }
  pointer_ = number;
  show_pointer();
}

void Vdp::place_pointer(int x, int y) {
  mouse_x_ = std::clamp(x, 0, canvas_.width() - 1);
  mouse_y_ = std::clamp(y, 0, canvas_.height() - 1);
}

void Vdp::forget_pointer(std::uint16_t number) {
  pointers_.erase(number);
  if (number == pointer_) {
    pointer_ = 0;
  }
}

void Vdp::draw_pointer(std::span<std::uint8_t> target) const {
  if (!pointer_visible_) {
    return;
  }
  if (const auto found = pointers_.find(pointer_); found != pointers_.end()) {
    if (const Bitmap* const shape = bitmap(found->second.bitmap)) {
      canvas_.draw_bitmap_on(target, mouse_x_ - found->second.hot_x, mouse_y_ - found->second.hot_y, shape->view(), {});
    }
    return;
  }
  const auto shapes = pointer_shapes();
  if (pointer_ < shapes.size()) {
    const PointerShape& shape = shapes[pointer_];
    canvas_.draw_bitmap_on(target, mouse_x_ - shape.hot_x, mouse_y_ - shape.hot_y,
                           {shape.width, shape.height, BitmapFormat::Rgba2222, 0x3F, shape.pixels}, {});
  }
}

} // namespace vitrine::agon
