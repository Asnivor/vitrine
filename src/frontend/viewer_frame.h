// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::frontend {

// Where a picture sits in the window (pixels): fitted to it with a margin, zoomed about a point,
// dragged. Kept apart from the UI so it can be tested.
class ViewerFrame {
public:
  static constexpr float kMargin = 0.92f;  // a fitted picture fills this much of the window
  static constexpr float kMaxScale = 8.0f;  // zoomed in at most this far: 8 window pixels per picture pixel

  void fit(float window_w, float window_h, float picture_w, float picture_h);
  void resize(float window_w, float window_h);  // a new window size: fitted again
  // Zooms by `factor` keeping the picture point under (x, y) where it is.
  void zoom_at(float factor, float x, float y);
  void pan(float dx, float dy);
  // Fitted <-> one picture pixel per window pixel, about (x, y).
  void toggle_actual_size(float x, float y);
  [[nodiscard]] bool contains(float x, float y) const;

  [[nodiscard]] float left() const { return left_; }
  [[nodiscard]] float top() const { return top_; }
  [[nodiscard]] float width() const { return picture_w_ * scale_; }
  [[nodiscard]] float height() const { return picture_h_ * scale_; }
  [[nodiscard]] float scale() const { return scale_; }
  [[nodiscard]] float fit_scale() const;

private:
  void keep_in_view();

  float window_w_ = 0, window_h_ = 0;
  float picture_w_ = 1, picture_h_ = 1;
  float scale_ = 1, left_ = 0, top_ = 0;
};

} // namespace vitrine::frontend
