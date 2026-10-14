// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace vitrine::frontend {

// Where the floating windows go (the tape and disk panels, the keyboard, the box art, when each is
// set to float): the ones the user has dragged stay where they were left; the rest stack in
// columns from the top right of the free area, each below the last and clear of the dragged ones,
// a new column to the left when one is full. So none overlap, unless the user puts them so.
struct FloatingWindow {
  std::string id;
  float width = 0;   // px, as drawn
  float height = 0;
  std::optional<float> pinned_x;  // where the user left it: a fraction of the free area (0..1)
  std::optional<float> pinned_y;
};

struct WindowArea {
  float left = 0, top = 0, right = 0, bottom = 0;  // px: the window less the menu bar and docked strips
};

struct WindowPlace {
  float x = 0, y = 0;  // px, top left
};

struct WindowRect {
  float x = 0, y = 0, w = 0, h = 0;  // px
};

// One place per window, in the order given. `obstacles`: what else is in the way (a docked keyboard).
[[nodiscard]] std::vector<WindowPlace> stack_windows(const std::vector<FloatingWindow>& windows, const WindowArea& area,
                                                     float gap, const std::vector<WindowRect>& obstacles = {});

// A dragged window's place as fractions of the free area (what FloatingWindow::pinned_* keep), and
// back. Fractions keep it in proportion when the window is resized.
[[nodiscard]] std::pair<float, float> to_fraction(const WindowPlace& place, float width, float height,
                                                  const WindowArea& area);

} // namespace vitrine::frontend
