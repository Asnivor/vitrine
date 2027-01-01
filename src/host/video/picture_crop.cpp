// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/picture_crop.h"

#include <algorithm>
#include <cmath>

namespace vitrine::host {

emu::VideoView crop_view(const emu::VideoView& view, const emu::VideoView::Area& area) {
  const int x = std::clamp(area.x, 0, view.width);
  const int y = std::clamp(area.y, 0, view.height);
  const int w = std::min(area.w, view.width - x);
  const int h = std::min(area.h, view.height - y);
  if (w <= 0 || h <= 0) {
    return view;
  }
  emu::VideoView out = view;
  out.pixels = view.pixels + static_cast<std::ptrdiff_t>(y) * view.pitch + x;
  out.width = w;
  out.height = h;
  out.virtual_width = static_cast<int>(std::lround(static_cast<double>(view.virtual_width) * w / view.width));
  out.virtual_height = static_cast<int>(std::lround(static_cast<double>(view.virtual_height) * h / view.height));
  out.used = out.unframed = {};
  return out;
}

emu::VideoView::Area crop_area(const emu::VideoView& view, const emu::VideoView::Area& used) {
  constexpr double kSmallest = 0.6;
  const double scale = std::clamp(
      std::max(static_cast<double>(used.w) / view.width, static_cast<double>(used.h) / view.height), kSmallest, 1.0);
  const int step = std::max(view.rows_per_line, 1) * (view.rows_per_line % 2 != 0 ? 2 : 1);
  const auto up_to = [](double size, int multiple, int limit) {
    return std::min(static_cast<int>(std::ceil(size / multiple)) * multiple, limit);
  };
  const int w = up_to(view.width * scale, 2, view.width);
  const int h = up_to(view.height * scale, step, view.height);
  const auto place = [](int from, int length, int size, int multiple, int limit) {
    return std::clamp((from + (length - size) / 2) / multiple * multiple, 0, limit - size);
  };
  return {place(used.x, used.w, w, 2, view.width), place(used.y, used.h, h, step, view.height), w, h};
}

emu::VideoView PictureCrop::frame(const emu::VideoView& view, bool framed) {
  if (view.used.w <= 0 || view.used.h <= 0) {
    reset();
    return view;
  }
  if (view.width != width_ || view.height != height_ || framed != framed_) {
    reset();
    width_ = view.width;
    height_ = view.height;
    framed_ = framed;
  }
  const bool exact = view.used == view.unframed;
  if ((!framed || exact) && view.unframed.w > 0 && view.unframed.h > 0) {
    current_ = view.unframed;
    return crop_view(view, *current_);
  }
  const auto area = crop_area(view, view.used);
  steady_ = area == wanted_ ? steady_ + 1 : 0;
  wanted_ = area;
  const auto& used = view.used;
  const auto shows = [&](const emu::VideoView::Area& a) {
    return used.x >= a.x && used.y >= a.y && used.x + used.w <= a.x + a.w && used.y + used.h <= a.y + a.h;
  };
  if (!current_ || !shows(*current_) || steady_ >= kSettle) {
    current_ = area;
  }
  return crop_view(view, *current_);
}

emu::VideoView RecordingCrop::frame(const emu::VideoView& view) {
  if (view.unframed.w > 0 && view.unframed.h > 0 && (view.fixed || view.used != view.unframed)) {
    return crop_view(view, view.unframed);
  }
  const auto& used = view.used;
  if (used.w <= 0 || used.h <= 0) {
    return view;
  }
  if (width_ != 0 && (view.width != width_ || view.height != height_)) {
    area_.reset();
  }
  width_ = view.width;
  height_ = view.height;
  if (!area_) {
    area_ = crop_area(view, used);
  }
  const int x = std::min(area_->x, used.x), y = std::min(area_->y, used.y);
  const int right = std::max(area_->x + area_->w, used.x + used.w);
  const int bottom = std::max(area_->y + area_->h, used.y + used.h);
  if (right - x > area_->w || bottom - y > area_->h) {
    area_ = crop_area(view, {x, y, right - x, bottom - y});
  }
  return crop_view(view, *area_);
}

} // namespace vitrine::host
