// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A rectangle of a layout, in 1/1024 of its units.
struct LayoutRect {
  std::int64_t x = 0;
  std::int64_t y = 0;
  std::int64_t width = 0;
  std::int64_t height = 0;
};

// Something drawn in a view: a picture's file, or the machine's own screen.
struct LayoutItem {
  enum class Blend : std::uint8_t { Over, Multiply, Add };
  std::string element; // its name; empty for a screen
  std::string file;
  int screen = -1;
  LayoutRect place;
  Blend blend = Blend::Over;
  int alpha = 256; // of 256
};

struct LayoutView {
  std::string name;
  std::vector<LayoutItem> items; // the one behind first
};

// The views of a layout file of MAME's (.lay, XML): where each picture and each screen is. Only what lies still is
// taken: pictures that follow a button or an output, text and drawn shapes are left out, and so are groups, which hold
// the case. Throws std::runtime_error for what is no layout.
[[nodiscard]] std::vector<LayoutView> read_mame_layout(std::string_view text);

// The words in a layout's comments and its name, in lower case, by which it may say whose it is.
[[nodiscard]] bool layout_mentions(std::string_view text, std::string_view name);

} // namespace vitrine::devices
