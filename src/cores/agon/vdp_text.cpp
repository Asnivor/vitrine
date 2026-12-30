// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/context.h, context/cursor.h, context/fonts.h, context/viewport.h,
//               agon_fonts.h, vdu_fonts.h and vdu_context.h

#include "cores/agon/vdp.h"
#include "cores/agon/vdp_shapes.h"

#include <algorithm>
#include <utility>

namespace vitrine::agon {

namespace {

constexpr std::uint8_t kAdjustBaseline = 1;
constexpr std::uint16_t kFlash = 640;
constexpr std::uint16_t kFastFlash = 320;

int width_of(const Rect& rect) { return rect.x2 - rect.x1 + 1; }
int height_of(const Rect& rect) { return rect.y2 - rect.y1 + 1; }

} // namespace

// Where the characters go. A program can have them run in any of eight directions; "plain" is as if they ran to the
// right and then down.

Rect& Vdp::view(View which) {
  Context& c = context();
  switch (which) {
  case View::Text:
    return c.text_view;
  case View::Graphics:
    return c.graphics_view;
  case View::Active:
    return c.view_is_graphics ? c.graphics_view : c.text_view;
  default:
    return c.whole;
  }
}

int Vdp::spare_width() { return width_of(active_view()) % font().width; }

int Vdp::spare_height() { return height_of(active_view()) % font().height; }

Point Vdp::plain_view() {
  const Context& c = context();
  const Font& f = font();
  const int width = width_of(active_view()) - spare_width();
  const int height = height_of(active_view()) - spare_height();
  if (c.has(Context::kFlipXy)) {
    return {height, c.has(Context::kInvertHorizontal) ? width : width - (f.width - 1)};
  }
  return {width, c.has(Context::kInvertVertical) ? height : height - (f.height - 1)};
}

Point Vdp::plain_cursor() {
  const Context& c = context();
  const Rect& in = active_view();
  const Point at = cursor();
  const int x = c.has(Context::kInvertHorizontal) ? in.x2 - at.x : at.x - in.x1;
  const int y = c.has(Context::kInvertVertical) ? in.y2 - at.y : at.y - in.y1;
  return c.has(Context::kFlipXy) ? Point{y, x} : Point{x, y};
}

bool Vdp::on_bottom_row() {
  const int size = context().has(Context::kFlipXy) ? font().width : font().height;
  return plain_cursor().y >= plain_view().y - size;
}

int Vdp::view_columns() {
  const Rect& in = active_view();
  return (context().has(Context::kFlipXy) ? height_of(in) / font().height : width_of(in) / font().width) & 0xFF;
}

int Vdp::view_rows() {
  const Rect& in = active_view();
  return (context().has(Context::kFlipXy) ? width_of(in) / font().width : height_of(in) / font().height) & 0xFF;
}

Point Vdp::cursor_cell() {
  const Point at = plain_cursor();
  return {(at.x / font().width) & 0xFF, (at.y / font().height) & 0xFF};
}

void Vdp::cursor_start(Point& at, const Rect& in) {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    at.y = c.has(Context::kInvertVertical) ? in.y2 + 1 - font().height - spare_height() : in.y1;
  } else {
    at.x = c.has(Context::kInvertHorizontal) ? in.x2 + 1 - font().width - spare_width() : in.x1;
  }
  place_shape();
}

void Vdp::cursor_end() {
  const Context& c = context();
  const Rect& in = active_view();
  if (c.has(Context::kFlipXy)) {
    cursor().y = c.has(Context::kInvertVertical) ? in.y1 : in.y2 + 1 - font().height - spare_height();
  } else {
    cursor().x = c.has(Context::kInvertHorizontal) ? in.x1 : in.x2 + 1 - font().width - spare_width();
  }
  place_shape();
}

void Vdp::cursor_top(Point& at, const Rect& in) {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    at.x = c.has(Context::kInvertHorizontal) ? in.x2 + 1 - font().width - spare_width() : in.x1;
  } else {
    at.y = c.has(Context::kInvertVertical) ? in.y2 + 1 - font().height - spare_height() : in.y1;
  }
  place_shape();
}

void Vdp::cursor_bottom() {
  const Context& c = context();
  const Rect& in = active_view();
  if (c.has(Context::kFlipXy)) {
    cursor().x = c.has(Context::kInvertHorizontal) ? in.x1 : in.x2 + 1 - font().width - spare_width();
  } else {
    cursor().y = c.has(Context::kInvertVertical) ? in.y1 : in.y2 + 1 - font().height - spare_height();
  }
  place_shape();
}

void Vdp::cursor_home(Point& at, const Rect& in) {
  cursor_start(at, in);
  cursor_top(at, in);
}

void Vdp::cursor_up(bool move_only) {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    cursor().x += c.has(Context::kInvertHorizontal) ? font().width : -font().width;
  } else {
    cursor().y += c.has(Context::kInvertVertical) ? font().height : -font().height;
  }
  place_shape();
  if (!move_only) {
    scroll_or_wrap();
  }
}

void Vdp::cursor_down(bool move_only) {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    cursor().x += c.has(Context::kInvertHorizontal) ? -font().width : font().width;
  } else {
    cursor().y += c.has(Context::kInvertVertical) ? -font().height : font().height;
  }
  place_shape();
  if (!move_only) {
    scroll_or_wrap();
  }
}

void Vdp::cursor_left() {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    cursor().y += c.has(Context::kInvertVertical) ? font().height : -font().height;
  } else {
    cursor().x += c.has(Context::kInvertHorizontal) ? font().width : -font().width;
  }
  place_shape();
  if (scroll_or_wrap()) {
    cursor_up();
  }
}

void Vdp::cursor_right() {
  const Context& c = context();
  if (c.has(Context::kFlipXy)) {
    cursor().y += c.has(Context::kInvertVertical) ? -font().height : font().height;
  } else {
    cursor().x += c.has(Context::kInvertHorizontal) ? -font().width : font().width;
  }
  place_shape();
}

void Vdp::cursor_tab(int x, int y) {
  const Context& c = context();
  const Rect& in = active_view();
  const Font& f = font();
  const int across = c.has(Context::kFlipXy) ? y : x;
  const int down = c.has(Context::kFlipXy) ? x : y;
  const Point at{
      c.has(Context::kInvertHorizontal) ? in.x2 + 1 - (across + 1) * f.width - spare_width() : in.x1 + across * f.width,
      c.has(Context::kInvertVertical) ? in.y2 + 1 - (down + 1) * f.height - spare_height() : in.y1 + down * f.height};
  if (at.x >= in.x1 && at.x < in.x2 - spare_width() && at.y >= in.y1 && at.y < in.y2 - spare_height()) {
    cursor() = at;
  }
  place_shape();
}

void Vdp::cursor_move(int x, int y) {
  cursor().x += x;
  cursor().y += y;
  place_shape();
  if (context().text_active && context().has(Context::kScrollProtect)) {
    return;
  }
  if (!off_right()) {
    scroll_or_wrap();
  } else if (auto_newline()) {
    check_paged();
  }
}

// Off an edge: whether it came back at the other
bool Vdp::scroll_or_wrap() {
  const bool left = off_left();
  const bool right = off_right();
  const bool top = off_top();
  const bool bottom = off_bottom();
  if (!left && !right && !top && !bottom) {
    return false;
  }
  constexpr int kMostRows = 4096; // of a character in a window of one pixel
  if (context().text_active && !context().has(Context::kWrapY)) {
    if (top) {
      scroll(active_view(), 6, 0);
      for (int n = 0; n == 0 || (n < kMostRows && off_top()); ++n) {
        cursor_down(true);
      }
      return false;
    }
    if (bottom) {
      scroll(active_view(), 7, 0);
      for (int n = 0; n == 0 || (n < kMostRows && off_bottom()); ++n) {
        cursor_up(true);
      }
      return false;
    }
  }
  if (!context().text_active && context().has(Context::kGraphicsNoSpecial)) {
    return false;
  }
  if (left) {
    cursor_end();
  }
  if (right) {
    cursor_start(cursor(), active_view());
  }
  if (top) {
    cursor_bottom();
  }
  if (bottom) {
    cursor_top(cursor(), active_view());
  }
  return true;
}

bool Vdp::auto_newline() {
  if (!off_right() || (!context().text_active && context().has(Context::kGraphicsNoSpecial))) {
    return false;
  }
  cursor_start(cursor(), active_view());
  cursor_down();
  return true;
}

void Vdp::keep_cursor_in(const Rect& in) {
  const Point at = context().text_cursor;
  if (at.x < in.x1 || at.x > in.x2 - spare_width() || at.y < in.y1 || at.y > in.y2 - spare_height()) {
    cursor_home(context().text_cursor, in);
  }
}

// The cursor's block

void Vdp::place_shape() {
  Context& c = context();
  if (c.text_active && c.shape.width != 0) {
    c.shape.x = std::min(std::max(c.text_cursor.x, 0), c.whole.x2 - (font().width - 1)) + c.cursor_left;
    c.shape.y = std::min(std::max(c.text_cursor.y, 0), c.whole.y2 - (font().height - 1)) + c.cursor_top;
  }
}

void Vdp::show_shape() {
  Context& c = context();
  if (c.shape.width != 0) {
    c.shape.visible = c.cursor_enabled && c.text_active;
    c.cursor_hidden = false;
  }
}

void Vdp::update_shape() {
  Context& c = context();
  const int width = std::min(c.cursor_right, font().width) - c.cursor_left;
  const int height = std::min(c.cursor_bottom, font().height) - c.cursor_top;
  if (width <= 0 || height <= 0) {
    c.shape.width = 0;
    return;
  }
  c.shape.width = width;
  c.shape.height = height;
  c.shape.colour = c.text_colour ^ c.text_back;
  show_shape();
  place_shape();
}

void Vdp::hide_cursor() {
  Context& c = context();
  if (!c.cursor_hidden && c.shape.width != 0 && c.shape.visible) {
    c.shape.visible = false;
    c.cursor_hidden = true;
  }
}

void Vdp::show_cursor() {
  Context& c = context();
  if (c.shape.width != 0 && c.cursor_hidden) {
    c.shape.visible = true;
    c.cursor_hidden = false;
  }
}

void Vdp::flash_cursor() {
  Context& c = context();
  if (!c.cursor_flashing || c.cursor_hidden || milliseconds_ - c.flashed_at <= c.flash_ms) {
    return;
  }
  c.flashed_at = milliseconds_;
  if (teletext_mode_) {
    teletext_.flash();
  }
  if (c.text_active && c.cursor_enabled && c.shape.width != 0) {
    c.shape.visible = !c.shape.visible;
  }
}

// 0 off, 1 on, 2 on and steady, 3 on and flashing
void Vdp::enable_cursor(std::uint8_t how) {
  Context& c = context();
  c.cursor_enabled = how != 0;
  show_shape();
  if (how == 2 || how == 3) {
    c.cursor_flashing = how == 3;
  }
}

void Vdp::set_cursor_appearance(int appearance) {
  Context& c = context();
  if (appearance == 1) {
    c.cursor_enabled = false;
    show_shape();
    return;
  }
  c.cursor_flashing = appearance != 0;
  if (appearance != 0) {
    c.flash_ms = appearance == 2 ? kFastFlash : kFlash;
  }
}

void Vdp::set_active_cursor(bool text) {
  Context& c = context();
  c.text_active = text;
  change_font(text ? c.text_font : c.graphics_font, 0);
  canvas_.fill_glyphs = text;
  c.view_is_graphics = !text;
  c.plotting_text = false;
  if (text) {
    place_shape();
  }
  show_shape();
}

void Vdp::reset_text_cursor() {
  Context& c = context();
  c.cursor_enabled = true;
  c.cursor_flashing = true;
  c.flash_ms = kFlash;
  c.cursor_top = 0;
  c.cursor_bottom = 255;
  c.cursor_left = 0;
  c.cursor_right = 255;
  update_shape();
  c.text_view = {0, 0, canvas_.width() - 1, canvas_.height() - 1};
  set_active_cursor(true);
  cursor_home(cursor(), active_view());
  set_paged(PagedMode::Off);
}

// Pauses

void Vdp::set_paged(PagedMode mode) {
  if (mode > PagedMode::OnForNow) {
    return;
  }
  context().paged = mode;
  count_page_rows();
}

void Vdp::count_page_rows() {
  const int rows = view_rows();
  context().page_rows_left = static_cast<std::int8_t>(std::max(rows - cursor_cell().y, rows - context().page_context));
}

// After each row
void Vdp::check_paged() {
  Context& c = context();
  if (!c.text_active) {
    return;
  }
  if (c.paged != PagedMode::Off) {
    --c.page_rows_left;
    if (c.page_rows_left <= 0) {
      set_pause(Pause::Page);
      return;
    }
  }
  if (keyboard.control_down()) {
    if (keyboard.shift_down()) {
      set_pause(Pause::ControlShift);
    } else if (c.control_pause_frames > 0) {
      wait_frames(c.control_pause_frames);
    }
  }
}

void Vdp::set_pause(Pause pause) {
  Context& c = context();
  if (c.pause == Pause::None) {
    c.pause = pause;
    if (pause == Pause::ControlShift || pause == Pause::Page) {
      count_page_rows();
    }
  } else if (c.pause != pause) {
    c.pause = pause;
    c.idle_frames = 0;
    if (pause == Pause::None && (!c.has(Context::kScrollProtect) || !on_bottom_row())) {
      auto_newline();
    }
  }
}

void Vdp::wait_frames(std::uint8_t frames) {
  if (frames == 0) {
    set_pause(Pause::None);
    return;
  }
  context().wait_frames = frames;
  set_pause(Pause::Frames);
}

// Windows

bool Vdp::set_text_view(Rect rect) {
  Context& c = context();
  rect.x2 = std::min(rect.x2, canvas_.width() - 1);
  rect.y2 = std::min(rect.y2, canvas_.height() - 1);
  c.plotting_text = false;
  if (rect.x2 <= rect.x1 || rect.y2 <= rect.y1) {
    return false;
  }
  c.text_view = rect;
  keep_cursor_in(rect);
  return true;
}

bool Vdp::set_text_view(int x1, int y1, int x2, int y2) {
  const Font& f = font();
  return set_text_view({(x1 & 0xFF) * f.width, (y1 & 0xFF) * f.height, ((x2 & 0xFF) + 1) * f.width - 1,
                        ((y2 & 0xFF) + 1) * f.height - 1});
}

bool Vdp::set_graphics_view(Point from, Point to) {
  Context& c = context();
  c.plotting_text = false;
  if (from.x < 0 || to.x >= canvas_.width() || from.y < 0 || to.y >= canvas_.height() || to.x < from.x ||
      to.y < from.y) {
    return false;
  }
  c.graphics_view = {from.x, from.y, to.x, to.y};
  return true;
}

void Vdp::reset_views() {
  Context& c = context();
  c.whole = {0, 0, canvas_.width() - 1, canvas_.height() - 1};
  c.text_view = c.whole;
  c.graphics_view = c.whole;
  c.view_is_graphics = false;
  c.plotting_text = false;
  canvas_.set_clip(c.text_view);
}

// Fonts

void Vdp::change_font(const FontPtr& font_to_use, std::uint8_t flags) {
  if (teletext_mode_) {
    return;
  }
  Context& c = context();
  const FontPtr chosen = font_to_use; // it may be one of those that are set here
  const Font& to = chosen != nullptr ? *chosen : *system_font_;
  if ((to.flags & Font::kVariableWidth) != 0) {
    return;
  }
  if ((flags & kAdjustBaseline) != 0) {
    const Font& from = font();
    int x = 0;
    int y = 0;
    if (c.has(Context::kFlipXy)) {
      y = c.has(Context::kInvertHorizontal) ? from.height - to.height : 0;
      x = c.has(Context::kInvertVertical) ? from.width - to.width : 0;
    } else {
      y = from.ascent - to.ascent;
      x = c.has(Context::kInvertHorizontal) ? from.width - to.width : 0;
    }
    cursor_move(static_cast<std::int8_t>(x), static_cast<std::int8_t>(y));
  }
  c.font = chosen;
  if (c.text_active) {
    c.text_font = chosen;
    update_shape();
  } else {
    c.graphics_font = chosen;
  }
}

void Vdp::change_font(std::uint16_t id, std::uint8_t flags) {
  if (id == kNone) {
    change_font(FontPtr{}, flags);
  } else if (const auto found = fonts_.find(id); found != fonts_.end()) {
    change_font(found->second, flags);
  }
}

void Vdp::reset_context_fonts() {
  Context& c = context();
  c.font = nullptr;
  c.text_font = nullptr;
  c.graphics_font = nullptr;
  canvas_.fill_glyphs = true;
  update_shape();
}

std::span<const std::uint8_t> Vdp::glyph(const Font& font, std::uint8_t character) const {
  const auto& data = font.glyphs->bytes;
  const std::size_t size = static_cast<std::size_t>((font.width + 7) >> 3) * font.height;
  std::size_t at = character * size;
  if (font.offsets != nullptr) {
    const auto& offsets = font.offsets->bytes;
    const std::size_t entry = character * std::size_t{4};
    if (entry + 4 > offsets.size()) {
      return {};
    }
    at = offsets[entry] | static_cast<std::size_t>(offsets[entry + 1]) << 8 |
         static_cast<std::size_t>(offsets[entry + 2]) << 16 | static_cast<std::size_t>(offsets[entry + 3]) << 24;
  }
  return at + size <= data.size() ? std::span(data).subspan(at, size) : std::span<const std::uint8_t>{};
}

// Which character's shape lies there in the picture, or 0. The last column and row never have one.
std::uint8_t Vdp::character_at(Point at) {
  const Font& f = font();
  if ((f.flags & Font::kVariableWidth) != 0 || at.x >= canvas_.width() - f.width ||
      at.y >= canvas_.height() - f.height) {
    return 0;
  }
  if (teletext_mode_) {
    return teletext_.character(at.x, at.y);
  }
  const std::size_t pitch = static_cast<std::size_t>(f.width + 7) / 8;
  std::vector<std::uint8_t> shape(pitch * f.height);
  const Colour back = context().text_back;
  for (int y = 0; y < f.height; ++y) {
    for (int x = 0; x < f.width; ++x) {
      if (canvas_.pixel(at.x + x, at.y + y) != back) {
        shape[static_cast<std::size_t>(y) * pitch + static_cast<std::size_t>(x >> 3)] |=
            static_cast<std::uint8_t>(0x80 >> (x & 7));
      }
    }
  }
  for (int i = 32; i < 256 + 32; ++i) {
    const auto character = static_cast<std::uint8_t>(i);
    if (std::ranges::equal(shape, glyph(f, character))) {
      return character;
    }
  }
  return 0;
}

FontPtr Vdp::make_font(std::uint16_t id, int width, int height, int ascent, int flags) {
  const Buffer* const blocks = buffer(id);
  if (id == kNone || blocks == nullptr || blocks->size() != 1 || (flags & Font::kVariableWidth) != 0 || width == 0 ||
      height == 0 || blocks->front()->bytes.size() != static_cast<std::size_t>(((width + 7) >> 3) * height * 256)) {
    return nullptr;
  }
  auto made = std::make_shared<Font>();
  made->width = static_cast<std::uint8_t>(width);
  made->height = static_cast<std::uint8_t>(height);
  made->ascent = static_cast<std::uint8_t>(ascent);
  made->flags = static_cast<std::uint8_t>(flags);
  made->glyphs = blocks->front();
  fonts_[id] = made;
  return made;
}

void Vdp::font_command() {
  enum Command : std::uint8_t { Select, FromBuffer, SetInfo, SetName, Clear, CopySystem };
  const int what = read();
  const int id = what >= Select && what <= CopySystem ? read16() : -1;
  if (id < 0) {
    return;
  }
  const auto number = static_cast<std::uint16_t>(id);
  switch (what) {
  case Select:
    if (const int flags = read(); flags >= 0) {
      change_font(number, static_cast<std::uint8_t>(flags));
      send_mode();
    }
    break;
  case FromBuffer: {
    const int width = read();
    const int height = read();
    const int ascent = read();
    if (const int flags = read(); flags >= 0) {
      make_font(number, width, height, ascent, flags);
    }
    break;
  }
  case SetInfo: {
    const int field = read();
    const int value = read16();
    if (value < 0) {
      return;
    }
    if (const auto found = fonts_.find(number); found != fonts_.end()) {
      Font& f = *found->second;
      const auto byte = static_cast<std::uint8_t>(value);
      switch (field) {
      case 0:
        f.width = std::max<std::uint8_t>(byte, 1); // 0 stops the real one with an error
        break;
      case 1:
        f.height = std::max<std::uint8_t>(byte, 1);
        break;
      case 2:
        f.ascent = byte;
        break;
      case 3:
        f.flags = byte;
        break;
      case 4:
        if (const Buffer* const offsets = buffer(static_cast<std::uint16_t>(value));
            offsets != nullptr && offsets->size() == 1) {
          f.offsets = offsets->front();
        }
        break;
      default:
        break;
      }
    }
    send_mode();
    break;
  }
  case Clear:
    if (number == kNone) {
      reset_fonts();
    } else {
      clear_font(number);
    }
    send_mode();
    break;
  case CopySystem: {
    clear_buffer(number);
    const auto& glyphs = system_font_->glyphs->bytes;
    if (const BlockPtr block = create_buffer(number, glyphs.size())) {
      block->bytes = glyphs;
      make_font(number, system_font_->width, system_font_->height, system_font_->ascent, system_font_->flags);
      send_mode();
    }
    break;
  }
  default:
    break;
  }
}

// Characters

void Vdp::print(std::uint8_t character) {
  Context& c = context();
  if (!teletext_mode_ && !c.plotting_text) {
    canvas_.set_clip(c.text_active ? c.text_view : c.graphics_view);
    if (c.text_active) {
      canvas_.pen = c.text_colour;
      canvas_.brush = c.text_back;
      canvas_.paint = c.text_paint;
    } else {
      canvas_.pen = c.graphics_colour;
      canvas_.paint = c.graphics_paint;
    }
    c.plotting_text = true;
  }
  auto_newline();
  const Point at = cursor();
  if (teletext_mode_) {
    teletext_.draw(at.x, at.y, character);
  } else if (const Bitmap* const picture = bitmap(c.characters[character])) {
    canvas_.draw_bitmap(at.x, at.y + font().height - picture->height, picture->view());
  } else {
    canvas_.draw_glyph(at.x, at.y, font().width, font().height, glyph(font(), character));
  }
  spend(static_cast<std::uint32_t>(font().width * font().height) / 2);
  if (!c.has(Context::kHoldX)) {
    cursor_right();
    if (off_right()) {
      check_paged();
    }
  }
  if (c.pause == Pause::None && (!c.has(Context::kScrollProtect) || !on_bottom_row())) {
    auto_newline();
  }
}

void Vdp::print_buffer(std::uint16_t id) {
  const Buffer* const found = buffer(id);
  if (found == nullptr) {
    return;
  }
  const Buffer blocks = *found;
  for (const BlockPtr& block : blocks) {
    for (const std::uint8_t character : block->bytes) {
      print(character);
    }
  }
}

void Vdp::backspace() {
  cursor_left();
  const Point at = cursor();
  if (teletext_mode_) {
    teletext_.draw(at.x, at.y, ' ');
    return;
  }
  canvas_.brush = context().text_active ? context().text_back : context().graphics_back;
  canvas_.fill_rectangle({at.x, at.y, at.x + font().width - 1, at.y + font().height - 1});
  context().plotting_text = false;
}

void Vdp::cls() {
  Context& c = context();
  if (active_sprites_ != 0) {
    activate_sprites(0);
  }
  canvas_.pen = c.text_colour;
  canvas_.brush = c.text_back;
  canvas_.paint = c.text_paint;
  canvas_.set_clip(c.text_view);
  if (teletext_mode_) {
    teletext_.clear();
  } else {
    canvas_.fill_rectangle(c.text_view);
    spend(static_cast<std::uint32_t>(width_of(c.text_view) * height_of(c.text_view)) / 16);
  }
  c.plotting_text = true;
  cursor_home(cursor(), active_view());
  set_paged(c.paged);
}

void Vdp::scroll(Rect region, int direction, int distance) {
  Context& c = context();
  canvas_.pen = c.text_back;
  canvas_.brush = c.text_back;
  canvas_.paint = c.text_paint;
  c.plotting_text = false;

  // 0 to 3 are right, left, down and up; 4 to 7 the same as the characters run
  constexpr std::array<Point, 4> kWays{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
  Point way;
  if (direction >= 0 && direction < 8) {
    way = kWays[static_cast<std::size_t>(direction & 3)];
    if (direction >= 4) {
      if (c.has(Context::kFlipXy)) {
        std::swap(way.x, way.y);
      }
      way.x = c.has(Context::kInvertHorizontal) ? -way.x : way.x;
      way.y = c.has(Context::kInvertVertical) ? -way.y : way.y;
    }
  }
  if (teletext_mode_) {
    if (way.x != 0 || way.y != 0) {
      teletext_.scroll(way.x, way.y);
    }
  } else if (way.x != 0 || way.y != 0) {
    const int by = distance != 0 ? distance : way.x != 0 ? font().width : font().height;
    canvas_.scroll(region, way.x * by, way.y * by);
    spend(static_cast<std::uint32_t>(std::max(0, width_of(region) * height_of(region))) / 16);
  }
  if (c.text_active) {
    canvas_.pen = c.text_colour;
    canvas_.brush = c.text_back;
  } else {
    canvas_.pen = c.graphics_colour;
    canvas_.brush = c.graphics_colour;
    canvas_.paint = c.graphics_paint;
  }
}

// Contexts

void Vdp::reset_context() {
  context().whole = {0, 0, canvas_.width() - 1, canvas_.height() - 1};
  reset_painting();
  reset_text_painting();
  reset_positions();
  context().line_thickness = 1;
  canvas_.pen_width = 1;
  context().transform = kNone;
  reset_context_fonts();
  reset_text_cursor();
}

// Parts of it, by bits, or all: whether the program must be told
bool Vdp::reset_context(std::uint8_t what) {
  if (what == 0) {
    reset_context();
    return true;
  }
  bool tell = false;
  if ((what & 0x01) != 0) {
    reset_painting();
    reset_options();
  }
  if ((what & 0x02) != 0) {
    set_logical(true);
    reset_positions();
  }
  if ((what & 0x04) != 0) {
    reset_text_painting();
  }
  if ((what & 0x20) != 0) {
    reset_context_fonts();
    tell = true;
  }
  if ((what & 0x10) != 0) {
    context().behaviour = 0;
    tell = true;
  }
  if ((what & 0x08) != 0) {
    reset_text_cursor();
    tell = true;
  }
  if ((what & 0x40) != 0) {
    std::ranges::fill(context().characters, kNone);
  }
  return tell;
}

void Vdp::reset_text_painting() {
  Context& c = context();
  c.text_number = static_cast<std::uint8_t>(15 % canvas_.colours());
  c.text_back_number = 0;
  c.text_colour = 0x3F;
  c.text_back = 0;
  c.text_paint.mode = PaintMode::Set;
  c.plotting_text = false;
  update_shape();
}

void Vdp::activate_context() {
  Context& c = context();
  c.plotting_text = false;
  canvas_.pen_width = c.line_thickness;
  canvas_.set_line_pattern(c.pattern);
  canvas_.set_line_pattern_length(c.pattern_length);
  canvas_.move_to(c.p1.x, c.p1.y);
}

// A copy starts afresh in what belongs to the moment.
Context Vdp::copy_context(const Context& from) {
  Context to = from;
  to.pause = Pause::None;
  to.wait_frames = 0;
  to.idle_frames = 0;
  to.cursor_hidden = false;
  to.paged = static_cast<PagedMode>(static_cast<std::uint8_t>(from.paged) & 1);
  to.transform = kNone;
  to.plotting_text = false;
  to.path.clear();
  to.last_plot = 0;
  return to;
}

void Vdp::select_context(std::uint8_t id) {
  if (contexts_.contains(id)) {
    context_id_ = id;
    activate_context();
    return;
  }
  std::vector<Context> stack;
  for (const Context& each : contexts_[context_id_]) {
    stack.push_back(copy_context(each));
  }
  contexts_[id] = std::move(stack);
  context_id_ = id;
}

void Vdp::context_command() {
  enum Command : std::uint8_t { Select, Delete, Reset, Save, Restore, SaveAndSelect, RestoreAll, ClearStack };
  const int what = read();
  int id = 0;
  if (what == Select || what == Delete || what == Reset || what == SaveAndSelect) {
    id = read();
  }
  if (what < 0 || id < 0) {
    return;
  }
  const auto number = static_cast<std::uint8_t>(id);
  auto& stack = contexts_[context_id_];
  switch (what) {
  case Select:
    select_context(number);
    send_mode();
    break;
  case Delete:
    if (number != context_id_) {
      contexts_.erase(number);
    }
    break;
  case Reset:
    if (reset_context(number)) {
      send_mode();
    }
    break;
  case Save:
    stack.push_back(copy_context(stack.back()));
    break;
  case Restore:
    if (stack.size() > 1) {
      stack.pop_back();
      activate_context();
    }
    send_mode();
    break;
  case SaveAndSelect:
    if (const auto found = contexts_.find(number); found != contexts_.end()) {
      stack.push_back(copy_context(found->second.back()));
      activate_context();
    } else {
      stack.push_back(copy_context(stack.back()));
    }
    send_mode();
    break;
  case RestoreAll:
    if (stack.size() > 1) {
      stack.erase(stack.begin() + 1, stack.end());
      activate_context();
    }
    send_mode();
    break;
  case ClearStack:
    stack.erase(stack.begin(), stack.end() - 1);
    break;
  default:
    break;
  }
}

} // namespace vitrine::agon
