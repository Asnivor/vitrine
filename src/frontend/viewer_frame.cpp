// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/viewer_frame.h"

#include <algorithm>
#include <cmath>

namespace vitrine::frontend {

float ViewerFrame::fit_scale() const {
  return std::min(window_w_ * kMargin / picture_w_, window_h_ * kMargin / picture_h_);
}

void ViewerFrame::fit(float window_w, float window_h, float picture_w, float picture_h) {
  window_w_ = window_w;
  window_h_ = window_h;
  picture_w_ = std::max(picture_w, 1.0f);
  picture_h_ = std::max(picture_h, 1.0f);
  scale_ = fit_scale();
  left_ = (window_w_ - width()) / 2;
  top_ = (window_h_ - height()) / 2;
}

void ViewerFrame::resize(float window_w, float window_h) { fit(window_w, window_h, picture_w_, picture_h_); }

void ViewerFrame::zoom_at(float factor, float x, float y) {
  const float scale = std::clamp(scale_ * factor, std::min(fit_scale(), 1.0f) * 0.5f, std::max(fit_scale(), kMaxScale));
  // the picture point under (x, y) stays there
  const float px = (x - left_) / scale_;
  const float py = (y - top_) / scale_;
  scale_ = scale;
  left_ = x - px * scale_;
  top_ = y - py * scale_;
  keep_in_view();
}

void ViewerFrame::pan(float dx, float dy) {
  left_ += dx;
  top_ += dy;
  keep_in_view();
}

void ViewerFrame::toggle_actual_size(float x, float y) {
  if (std::abs(scale_ - fit_scale()) < 1e-3f) {
    zoom_at(1.0f / scale_, x, y);  // one picture pixel per window pixel
  } else {
    fit(window_w_, window_h_, picture_w_, picture_h_);
  }
}

bool ViewerFrame::contains(float x, float y) const {
  return x >= left_ && y >= top_ && x < left_ + width() && y < top_ + height();
}

// A picture smaller than the window stays centred on that axis; a bigger one can't be dragged so far
// that a gap opens at its edge.
void ViewerFrame::keep_in_view() {
  const auto axis = [](float& pos, float size, float window) {
    if (size <= window) {
      pos = (window - size) / 2;
    } else {
      pos = std::clamp(pos, window - size, 0.0f);
    }
  };
  axis(left_, width(), window_w_);
  axis(top_, height(), window_h_);
}

} // namespace vitrine::frontend
