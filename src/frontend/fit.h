// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>

namespace vitrine::frontend {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;

  friend constexpr bool operator==(const Rect&, const Rect&) = default;
};

// Where the emulated picture goes in a window: the core's virtual (aspect-correct) size, scaled to
// fit and centred. With integer scaling, the largest whole multiple of the virtual size that fits
// is used when there is one; otherwise (or with it off) the picture fills the window's limiting
// axis. Header-only and SDL-free so it is unit-tested directly.
[[nodiscard]] constexpr Rect fit_picture(int virtual_w, int virtual_h, int window_w, int window_h,
                                         bool integer_scaling) {
  if (virtual_w <= 0 || virtual_h <= 0 || window_w <= 0 || window_h <= 0) {
    return {};
  }
  int w = 0;
  int h = 0;
  const int whole = std::min(window_w / virtual_w, window_h / virtual_h);
  if (integer_scaling && whole >= 1) {
    w = virtual_w * whole;
    h = virtual_h * whole;
  } else if (static_cast<long long>(window_w) * virtual_h <= static_cast<long long>(window_h) * virtual_w) {
    w = window_w;  // width-limited
    h = static_cast<int>(static_cast<long long>(window_w) * virtual_h / virtual_w);
  } else {
    h = window_h;  // height-limited
    w = static_cast<int>(static_cast<long long>(window_h) * virtual_w / virtual_h);
  }
  return {(window_w - w) / 2, (window_h - h) / 2, w, h};
}

// The part of a picture (in UV units, u0 v0 u1 v1) that, stretched over the whole window, fills it
// without distortion - cropping whichever axis overflows. Used for the blurred menu background.
struct UvRect {
  float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
};

[[nodiscard]] constexpr UvRect cover_uv(int virtual_w, int virtual_h, int window_w, int window_h) {
  if (virtual_w <= 0 || virtual_h <= 0 || window_w <= 0 || window_h <= 0) {
    return {};
  }
  const double picture = static_cast<double>(virtual_w) / virtual_h;
  const double window = static_cast<double>(window_w) / window_h;
  if (window > picture) {
    const auto visible = static_cast<float>(picture / window);  // fraction of the height shown
    return {0.0f, (1.0f - visible) / 2, 1.0f, (1.0f + visible) / 2};
  }
  const auto visible = static_cast<float>(window / picture);  // fraction of the width shown
  return {(1.0f - visible) / 2, 0.0f, (1.0f + visible) / 2, 1.0f};
}

} // namespace vitrine::frontend
