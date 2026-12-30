// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agon/vdp_context.h"

#include <algorithm>

namespace vitrine::agon {

namespace {

void sync_point(emu::StateArchive& ar, Point& point) {
  ar.sync("x", point.x);
  ar.sync("y", point.y);
}

void sync_rect(emu::StateArchive& ar, Rect& rect) {
  ar.sync("x1", rect.x1);
  ar.sync("y1", rect.y1);
  ar.sync("x2", rect.x2);
  ar.sync("y2", rect.y2);
}

// Writes a thing the first time that it comes, and its number every time. 0 is none.
template <class T, class Body>
void sync_shared(emu::StateArchive& ar, std::vector<std::shared_ptr<T>>& seen, std::shared_ptr<T>& thing, Body body) {
  std::uint32_t number = 0;
  if (thing != nullptr) {
    number = static_cast<std::uint32_t>(std::ranges::find(seen, thing) - seen.begin()) + 1;
  }
  ar.sync("number", number);
  if (number == 0) {
    thing.reset();
    return;
  }
  if (number <= seen.size()) {
    thing = seen[number - 1];
    return;
  }
  if (ar.is_reading()) {
    thing = std::make_shared<T>();
  }
  seen.push_back(thing);
  body(*thing);
}

} // namespace

void SharedState::block(emu::StateArchive& ar, BlockPtr& block) {
  sync_shared(ar, blocks_, block, [&](Block& b) {
    ar.sync_vector("bytes", b.bytes);
    ar.sync("written", b.written);
    ar.sync("writable", b.writable);
  });
}

void SharedState::font(emu::StateArchive& ar, FontPtr& font) {
  sync_shared(ar, fonts_, font, [&](Font& f) {
    ar.sync("width", f.width);
    ar.sync("height", f.height);
    ar.sync("ascent", f.ascent);
    ar.sync("flags", f.flags);
    block(ar, f.glyphs);
    block(ar, f.offsets);
  });
}

void Sprite::sync_state(emu::StateArchive& ar) {
  ar.sync("x", x);
  ar.sync("y", y);
  auto count = static_cast<std::uint32_t>(frames.size());
  ar.sync("frames", count);
  if (ar.is_reading()) {
    frames.assign(std::min<std::uint32_t>(count, 65536), 0);
  }
  for (auto& bitmap : frames) {
    ar.sync("bitmap", bitmap);
  }
  ar.sync("frame", frame);
  ar.sync("visible", visible);
  ar.sync("hardware", hardware);
  ar.sync("mode", mode);
}

void Context::sync_state(emu::StateArchive& ar, SharedState& shared) {
  shared.font(ar, font);
  shared.font(ar, text_font);
  shared.font(ar, graphics_font);
  ar.sync("text_active", text_active);
  ar.sync("view_is_graphics", view_is_graphics);
  sync_point(ar, text_cursor);
  ar.sync("behaviour", behaviour);
  ar.sync("cursor_enabled", cursor_enabled);
  ar.sync("cursor_flashing", cursor_flashing);
  ar.sync("cursor_hidden", cursor_hidden);
  ar.sync("flash_ms", flash_ms);
  ar.sync("flashed_at", flashed_at);
  ar.sync("cursor_top", cursor_top);
  ar.sync("cursor_bottom", cursor_bottom);
  ar.sync("cursor_left", cursor_left);
  ar.sync("cursor_right", cursor_right);
  ar.sync("shape_x", shape.x);
  ar.sync("shape_y", shape.y);
  ar.sync("shape_width", shape.width);
  ar.sync("shape_height", shape.height);
  ar.sync("shape_colour", shape.colour);
  ar.sync("shape_visible", shape.visible);
  ar.sync("pause", pause);
  ar.sync("wait_frames", wait_frames);
  ar.sync("idle_frames", idle_frames);
  ar.sync("control_pause_frames", control_pause_frames);
  ar.sync("paged", paged);
  ar.sync("page_rows_left", page_rows_left);
  ar.sync("page_context", page_context);
  sync_rect(ar, whole);
  sync_rect(ar, text_view);
  sync_rect(ar, graphics_view);
  graphics_paint.sync_state(ar);
  graphics_back_paint.sync_state(ar);
  text_paint.sync_state(ar);
  ar.sync("graphics_colour", graphics_colour);
  ar.sync("graphics_back", graphics_back);
  ar.sync("text_colour", text_colour);
  ar.sync("text_back", text_back);
  ar.sync("graphics_number", graphics_number);
  ar.sync("graphics_back_number", graphics_back_number);
  ar.sync("text_number", text_number);
  ar.sync("text_back_number", text_back_number);
  ar.sync("line_thickness", line_thickness);
  ar.sync_array("pattern", std::span(pattern));
  ar.sync("pattern_length", pattern_length);
  ar.sync("bitmap", bitmap);
  ar.sync("transform", transform);
  ar.sync_array("characters", std::span(characters));
  ar.sync("plotting_text", plotting_text);
  ar.sync("logical", logical);
  sync_point(ar, origin);
  sync_point(ar, program_origin);
  sync_point(ar, p1);
  sync_point(ar, p2);
  sync_point(ar, p3);
  sync_point(ar, step);
  sync_point(ar, program);
  auto points = static_cast<std::uint32_t>(path.size());
  ar.sync("path", points);
  if (ar.is_reading()) {
    path.assign(std::min<std::uint32_t>(points, 1U << 20), {});
  }
  for (Point& point : path) {
    sync_point(ar, point);
  }
  ar.sync("last_plot", last_plot);
}

} // namespace vitrine::agon
