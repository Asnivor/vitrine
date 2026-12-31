// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"

#include <optional>

namespace vitrine::host {

// The part of `view` in `area` (buffer pixels, kept inside the picture), its display size in proportion.
[[nodiscard]] emu::VideoView crop_view(const emu::VideoView& view, const emu::VideoView::Area& area);

// The smallest area of the picture's own shape round `used`, centred on it as far as the picture's edges allow, on
// even pixels and whole scanlines. Never under 60% of the picture, so a title in a narrow strip isn't blown up.
[[nodiscard]] emu::VideoView::Area crop_area(const emu::VideoView& view, const emu::VideoView::Area& used);

// The borders cropped off a running machine's picture, where the core says which part is in use (VideoView::used). The
// crop widens at once when something is drawn outside it, and moves in only after a second of the same picture, so a
// screen change doesn't make it jump about.
class PictureCrop {
public:
  // One new frame: the part of it to show (all of it, if the core gives no area). `framed`: it is shown in the frame of
  // a television or monitor, which may hide what theirs hid.
  [[nodiscard]] emu::VideoView frame(const emu::VideoView& view, bool framed = false);
  // The crop in force, if there is one.
  [[nodiscard]] const std::optional<emu::VideoView::Area>& current() const { return current_; }
  void reset() { *this = {}; }

private:
  static constexpr int kSettle = 50; // frames

  std::optional<emu::VideoView::Area> current_;
  emu::VideoView::Area wanted_;
  int steady_ = 0; // frames `wanted_` has been the same
  int width_ = 0, height_ = 0;
  bool framed_ = false;
};

// The same for a recording, which has no frame round it and must not lose anything that the machine displays: the crop
// only ever widens, and takes a television's hidden edge for part of the picture. Its size can change, as a machine's
// own can (AvDumper scales such a picture or starts another file).
class RecordingCrop {
public:
  // `start`: the crop to begin with, as a window has it.
  explicit RecordingCrop(std::optional<emu::VideoView::Area> start = std::nullopt) : area_(start) {}
  [[nodiscard]] emu::VideoView frame(const emu::VideoView& view);

private:
  std::optional<emu::VideoView::Area> area_;
  int width_ = 0, height_ = 0;
};

} // namespace vitrine::host
