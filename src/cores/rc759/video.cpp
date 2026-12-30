// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rc759/video.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::rc759 {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kAddressMask = 0xFFFFF;
// The reference clock in fifths of the CPU's: 1.25 MHz and 750 kHz.
constexpr int kFastClock = 24;
constexpr int kSlowClock = 40;
// Lines and their clocks before the program has set them.
constexpr int kFastLine = 57;
constexpr int kSlowLine = 48;
constexpr int kFastFrame = 376;
constexpr int kSlowFrame = 312;
constexpr int kFastWidth = 720;
constexpr int kSlowWidth = 560;
constexpr int kFastHeight = 350;
constexpr int kSlowHeight = 250;

} // namespace

Video::Video(std::span<std::uint8_t> ram, std::span<const std::uint8_t> rom, bool fast_monitor)
    : ram_(ram), rom_(rom), fast_(fast_monitor), pixels_(kPixelBytes),
      drawn_(static_cast<std::size_t>(kMostWidth) * kMostHeight, kBlack), shown_(drawn_),
      shown_width_(fast_monitor ? kFastWidth : kSlowWidth), shown_height_(fast_monitor ? kFastHeight : kSlowHeight) {
  set_tube(Tube::kColour);
}

std::uint16_t Video::Bus::text_read(std::uint32_t address) const {
  const std::size_t at = address & kAddressMask & ~std::uint32_t{1};
  const auto word = [at](const auto& memory, std::size_t start) {
    return static_cast<std::uint16_t>(memory[at - start] | memory[at - start + 1] << 8);
  };
  if (at < video.ram_.size()) {
    return word(video.ram_, 0);
  }
  if (at >= kRomStart) {
    return word(video.rom_, kRomStart);
  }
  if (at >= kPixelStart) {
    return static_cast<std::uint16_t>(video.pixels_[at % kPixelBytes] | video.pixels_[at % kPixelBytes + 1] << 8);
  }
  return 0xFFFF;
}

void Video::Bus::text_write(std::uint32_t address, std::uint16_t value) const {
  const std::size_t at = address & kAddressMask & ~std::uint32_t{1};
  const auto put = [&](std::uint8_t* memory) {
    memory[0] = static_cast<std::uint8_t>(value);
    memory[1] = static_cast<std::uint8_t>(value >> 8);
  };
  if (at < video.ram_.size()) {
    put(&video.ram_[at]);
  } else if (at >= kPixelStart && at < kRomStart) {
    put(&video.pixels_[at % kPixelBytes]);
  }
}

void Video::clear() {
  std::ranges::fill(pixels_, std::uint8_t{0});
  palette_.fill(0);
  for (std::size_t cell = 0; cell < palette_.size(); ++cell) {
    make_colour(cell);
  }
}

void Video::reset() {
  chip_.reset();
  graphics_ = false;
  idle_line_ = 0;
}

bool Video::take_frame() {
  const bool ended = frame_ended_;
  frame_ended_ = false;
  return ended;
}

std::int64_t Video::line_time() const {
  const int clocks = chip_.running() ? chip_.timing().line_length + 1 : fast_ ? kFastLine : kSlowLine;
  return std::int64_t{clocks} * (fast_ ? kFastClock : kSlowClock);
}

int Video::hold_bus(std::int64_t clock) {
  if (!chip_.wants_bus() || clock < next_burst_) {
    return 0;
  }
  chip_.take_bus_word();
  if (const int space = chip_.burst_space(); space != 0 && ++burst_words_ >= chip_.burst_length()) {
    burst_words_ = 0;
    next_burst_ = clock + kBusClocks + space;
  }
  return kBusClocks;
}

void Video::run_to(std::int64_t clock) {
  const std::int64_t now = clock * kFine;
  while (line_end_ <= now) {
    line_end_ += line_time();
    if (!chip_.running()) {
      in_sync_ = idle_line_ < 3;
      if (++idle_line_ >= (fast_ ? kFastFrame : kSlowFrame)) {
        idle_line_ = 0;
        std::ranges::fill(drawn_, kBlack);
        show();
      }
      continue;
    }
    const Chip::Scan scan = chip_.scan();
    in_sync_ = scan.line < chip_.timing().vertical_sync_stop;
    draw(scan);
    if (scan.frame_ended) {
      show();
    }
  }
}

// What is seen: from the border's start to its end, and the field's lines with those of the status row.
void Video::draw(const Chip::Scan& scan) {
  const Chip::Timing& timing = chip_.timing();
  const int row = scan.line - timing.first_line;
  if (row < 0 || row >= kMostHeight) {
    return;
  }
  const int width = std::min((timing.field_stop - timing.field_start) * kDots, kMostWidth);
  std::uint32_t* const line = &drawn_[static_cast<std::size_t>(row) * kMostWidth];
  std::fill_n(line, kMostWidth, kBlack);
  if (scan.field && width > 0) {
    draw_characters(scan, line, width);
  }
}

void Video::draw_characters(const Chip::Scan& scan, std::uint32_t* line, int width) {
  constexpr int kLineWords = 16;
  constexpr std::uint16_t kLowResolution = 0x4000;
  int x = 0;
  for (const auto& character : scan.characters) {
    if (character.tab != 0) {
      const int to = (character.tab - chip_.timing().field_start) * kDots;
      if (to < x) {
        return; // the tab is behind already: the rest of the line stays dark
      }
      x = to;
    }
    if (x >= width) {
      return;
    }
    const std::size_t at = (static_cast<std::size_t>(character.data & 0x3FF) * kLineWords + (character.line & 15)) * 2;
    const unsigned word = pixels_[at] | static_cast<unsigned>(pixels_[at + 1]) << 8;
    const std::size_t choice = character.data >> 10 & 0x1F;
    if (!graphics_) {
      // The ones at the right end say how narrow the character is, after a zero.
      const int narrow = std::min(std::countr_one(word), 8);
      const int dots = kDots - 1 - narrow;
      const unsigned lit = (character.blank ? 0U : word) ^ (character.reverse ? 0xFFFFU : 0U);
      for (int i = 0; i < dots && x < width; ++i, ++x) {
        line[x] = colours_[choice * 2 + (lit >> (15 - i) & 1)];
      }
      continue;
    }
    if (character.blank) {
      x += kDots;
    } else if ((character.data & kLowResolution) != 0) {
      // Two bits a dot: the first of them picks the palette's upper half.
      for (int i = 0; i < kDots && x < width; ++i, ++x) {
        const unsigned pair = word >> (14 - (i & ~1)) & 3;
        line[x] = colours_[(choice & 15) * 2 + (pair & 1) + (pair >> 1) * 32];
      }
    } else {
      for (int i = 0; i < kDots && x < width; ++i, ++x) {
        line[x] = colours_[(choice & 15) * 2 + (word >> (15 - i) & 1)];
      }
    }
  }
}

void Video::show() {
  frame_ended_ = true;
  if (chip_.running()) {
    const Chip::Timing& timing = chip_.timing();
    const int width = (timing.field_stop - timing.field_start) * kDots;
    const int height = timing.stop_line - timing.first_line;
    if (width > 0 && height > 0) {
      shown_width_ = std::min(width, kMostWidth);
      shown_height_ = std::min(height + (timing.frame_length - timing.stop_line) / 2, kMostHeight);
    }
  }
  for (int row = 0; row < shown_height_; ++row) {
    std::copy_n(&drawn_[static_cast<std::size_t>(row) * kMostWidth], shown_width_,
                &shown_[static_cast<std::size_t>(row) * static_cast<std::size_t>(shown_width_)]);
  }
}

// Two cells in a byte, each with intensity, red, green and blue.
void Video::write_palette(int cell_pair, std::uint8_t value) {
  const std::size_t cell = static_cast<std::size_t>(cell_pair & 31) * 2;
  palette_[cell] = value & 15;
  palette_[cell + 1] = value >> 4;
  make_colour(cell);
  make_colour(cell + 1);
}

void Video::set_tube(Tube tube) {
  tube_ = tube;
  for (std::size_t cell = 0; cell < palette_.size(); ++cell) {
    make_colour(cell);
  }
}

// The 15 kHz monitors don't know the intensity, and a monochrome one only has the wire for red.
void Video::make_colour(std::size_t cell) {
  constexpr std::uint8_t kIntense = 8;
  constexpr std::uint8_t kRed = 4;
  constexpr std::uint8_t kGreen = 2;
  constexpr std::uint8_t kBlue = 1;
  constexpr std::uint8_t kDarkYellow = kRed | kGreen;
  const std::uint8_t value = palette_[cell];
  const bool intense = fast_ && (value & kIntense) != 0;
  const auto level = [&](std::uint8_t bit) -> std::uint32_t {
    if (!fast_) {
      return (value & bit) != 0 ? 0xFF : 0;
    }
    return ((value & bit) != 0 ? 0xAA : 0) + (intense ? 0x55 : 0);
  };
  std::uint32_t red = level(kRed);
  std::uint32_t green = level(kGreen);
  std::uint32_t blue = level(kBlue);
  if (tube_ == Tube::kColour) {
    if (fast_ && value == kDarkYellow) {
      green = 0x55; // these monitors make brown of it
    }
  } else {
    const std::uint32_t light = red;
    const std::uint32_t tint = tube_ == Tube::kGreen ? 0x40FF70 : tube_ == Tube::kAmber ? 0xFFB000 : 0xF0F0F0;
    red = (tint >> 16) * light / 255;
    green = (tint >> 8 & 255) * light / 255;
    blue = (tint & 255) * light / 255;
  }
  colours_[cell] = kBlack | red << 16 | green << 8 | blue;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("pixels", std::span(pixels_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("graphics", graphics_);
    archive.sync("in_sync", in_sync_);
    archive.sync("line_end", line_end_);
    archive.sync("next_burst", next_burst_);
    archive.sync("burst_words", burst_words_);
    archive.sync("idle_line", idle_line_);
    chip_.sync_state(archive);
    if (archive.is_reading()) {
      set_tube(tube_);
    }
  });
}

} // namespace vitrine::cores::rc759
