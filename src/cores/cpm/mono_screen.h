// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/settings.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::cpm {

// The setting "phosphor", with the machine's own colour as its default: "Green", "White" or "Amber".
void add_phosphor_setting(emu::SettingsSchema& schema, std::string_view own);

// The picture of a monochrome monitor: dots that are dark, dim or bright, inside the tube's dark border, on a screen of
// 4 by 3.
class MonoScreen {
public:
  enum Ink : std::size_t { kDark = 0, kDim = 1, kBright = 2 };

  MonoScreen(int width, int height, int border_x, int border_y);

  // "phosphor" of the settings above.
  void set_phosphor(std::string_view name);
  [[nodiscard]] std::uint32_t ink(std::size_t shade) const { return inks_[shade]; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  // The first dot of a line of the picture, which is `width` dots.
  [[nodiscard]] std::uint32_t* line(int y) {
    return pixels_.data() + static_cast<std::ptrdiff_t>(y + border_y_) * view_width() + border_x_;
  }
  void clear_line(int y);
  [[nodiscard]] emu::VideoView view() const;

private:
  [[nodiscard]] int view_width() const { return width_ + 2 * border_x_; }

  int width_;
  int height_;
  int border_x_;
  int border_y_;
  std::array<std::uint32_t, 3> inks_{};
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::cpm
