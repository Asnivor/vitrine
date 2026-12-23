// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/preview/machine_text.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

// Pictures: the common picture files, and the screens of the machines, saved as they are in memory.
namespace vitrine::media {

struct Picture {
  int width = 0, height = 0;
  double shape = 1;                // a pixel's width over its height, as the machine shows it
  std::vector<std::uint32_t> rgba; // red lowest
};

// One way to see a file. draw() throws std::runtime_error for what is damaged beyond showing.
struct PictureKind {
  std::string name;  // "ILBM picture", "Mode 1 screen"
  bool sure = false; // the file says so, or its size and address leave little else
  std::function<Picture()> draw;
};
// The ways that fit, the likeliest first. `file` has to outlive them.
[[nodiscard]] std::vector<PictureKind> pictures(std::span<const std::uint8_t> file, const FileAbout& about);

// A picture as a PNG file.
[[nodiscard]] std::vector<std::uint8_t> png_file(const Picture& picture);

} // namespace vitrine::media
