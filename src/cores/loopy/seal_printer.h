// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/rh7500/rh7500.h"
#include "emu/services.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::loopy {

// The Loopy's stickers. The console prints with a head of its own, three colours one after the other; what is on the
// sticker is taken here from the picture that its ROM has been asked to print.
class SealPrinter final : public emu::Printer {
public:
  static constexpr int kMostWidth = 256;
  static constexpr int kMostHeight = 224;

  struct Job {
    std::uint32_t data = 0;    // where the picture is
    std::uint32_t palette = 0; // and its 256 colours, unless it has them itself
    int width = 0;
    int height = 0;
    std::uint8_t format = 0; // 1 for colours, 3 for places in the palette; 10h for pixels of twice the size
  };

  [[nodiscard]] static bool knows(const Job& job) {
    const int kind = job.format & 15;
    return job.format >> 4 <= 1 && (kind == kColors || kind == kIndexed) && job.width > 0 && job.height > 0;
  }
  // `word` reads the console's memory.
  template <class Word>
  void print(const Job& job, const Word& word) {
    if (!knows(job)) {
      return;
    }
    const int size = (job.format >> 4) + 1;
    const bool indexed = (job.format & 15) == kIndexed;
    width_ = std::min(job.width, kMostWidth) * size;
    height_ = std::min(job.height, kMostHeight / size) * size;
    std::size_t place = 0;
    for (int y = 0; y < height_; ++y) {
      for (int x = 0; x < width_; ++x) {
        const auto index = static_cast<std::uint32_t>(y / size * job.width + x / size);
        std::uint32_t color = 0;
        if (indexed) {
          const std::uint32_t at = job.data + index;
          const std::uint32_t both = word(at & ~1U);
          color = word(job.palette + ((at & 1) != 0 ? both & 0xFF : both >> 8) * 2);
        } else {
          color = word(job.data + index * 2);
        }
        pixels_[place++] = devices::Rh7500::shown_color(color);
      }
    }
  }
  void begin_frame() { width_ = height_ = 0; }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] bool prints_pictures() const override { return true; }
  [[nodiscard]] PrintedPicture printed_picture() const override {
    return width_ != 0 ? PrintedPicture{pixels_.data(), width_, height_} : PrintedPicture{};
  }

private:
  static constexpr int kColors = 1, kIndexed = 3;

  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(std::size_t{kMostWidth} * 2 * kMostHeight);
};

} // namespace vitrine::cores::loopy
