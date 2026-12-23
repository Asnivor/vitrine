// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The colours are those of MAME's DAI driver (src/mame/dai/dai_v.cpp, BSD-3-Clause, Krzysztof Strzecha, Nathan Woods).

#include "cores/dai/video.h"

#include <algorithm>

namespace vitrine::cores::dai {
namespace {

constexpr int kActiveClocks = 1056; // 48 us
constexpr int kActiveStart = 264;   // after the line's start
constexpr int kLeftBorder = (Video::kVisibleWidth - kActiveClocks) / 2;
constexpr int kFirstVisibleLine = Video::kLines - Video::kVisibleLines;
constexpr int kDotsPerWord = 8;

struct Resolution {
  int words;
  int dot_clocks;
};
constexpr std::array<Resolution, 4> kResolutions = {{{11, 12}, {22, 6}, {44, 3}, {66, 2}}};

constexpr std::uint8_t kSixteenColours = 0x80;
constexpr std::uint8_t kCharacters = 0x40;
constexpr std::uint8_t kSetColour = 0x80;
constexpr std::uint8_t kEveryWord = 0x40;

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000u, 0xFF00008Bu, 0xFFB10095u, 0xFFFF0000u, 0xFF752E50u, 0xFF00B238u, 0xFF986200u, 0xFFAE7A00u,
    0xFF898989u, 0xFFA16FFFu, 0xFFFFA500u, 0xFFFF99FFu, 0xFF9EF4FFu, 0xFFB3FFBBu, 0xFFFFFF28u, 0xFFFFFFFFu};

// The generator's bytes have their leftmost dot in bit 0.
std::uint8_t mirrored(std::uint8_t value) {
  int out = 0;
  for (int bit = 0; bit < 8; ++bit) {
    out |= ((value >> bit) & 1) << (7 - bit);
  }
  return static_cast<std::uint8_t>(out);
}

} // namespace

Video::Video(std::span<const std::uint8_t> ram, std::span<const std::uint8_t> characters, std::uint16_t top)
    : ram_(ram), characters_(characters), top_(top),
      framebuffer_(static_cast<std::size_t>(kVisibleWidth) * kVisibleLines, kBlack) {
  begin_field();
}

void Video::begin_field() {
  line_ = kPageLines;
  column_ = 0;
  next_clock_ = line_ * kLineClocks + kActiveStart;
  address_ = top_;
  strip_line_ = 0;
  strip_lines_ = 0;
}

void Video::step() {
  if (column_ == 0) {
    begin_line();
  }
  const Resolution& resolution = kResolutions[(mode_ >> 4) & 3];
  if (one_word_ && column_ > 0) {
    address_ = strip_;
  }
  const std::uint8_t high = fetch();
  const std::uint8_t low = fetch();
  draw_word(high, low);
  next_clock_ += resolution.dot_clocks * kDotsPerWord;
  if (++column_ == resolution.words) {
    end_line();
  }
}

void Video::begin_line() {
  if (strip_line_ == strip_lines_) {
    mode_ = fetch();
    const std::uint8_t control = fetch();
    if ((control & kSetColour) != 0) {
      palette_[(control >> 4) & 3] = control & 0x0F;
    }
    one_word_ = (control & kEveryWord) == 0;
    strip_ = address_;
    strip_line_ = 0;
    strip_lines_ = (mode_ & 0x0F) + 1;
  } else {
    address_ = strip_;
  }
  character_ = 0;
  background_ = ram_[static_cast<std::uint16_t>(address_ - 1) % ram_.size()] & 0x0F;
}

void Video::end_line() {
  // A line of the two coarse widths takes a word more than it shows, except graphics with a word for each place: the
  // ROM's title counts on it. As MAME's driver has it.
  const bool coarse = ((mode_ >> 4) & 3) < 2;
  if (coarse && ((mode_ & kCharacters) != 0 || one_word_)) {
    static_cast<void>(fetch());
    static_cast<void>(fetch());
  }
  ++strip_line_;
  ++line_;
  column_ = 0;
  // the last line's words end the field: there is nothing more to read before the next begins
  next_clock_ = line_ < kLines ? line_ * kLineClocks + kActiveStart : INT32_MAX;
}

void Video::draw_word(std::uint8_t high, std::uint8_t low) {
  std::uint8_t dots = high;
  if ((mode_ & kCharacters) != 0) {
    dots = character_;
    character_ = mirrored(characters_[static_cast<std::size_t>(high * 16 + strip_line_)]);
  }
  const int dot_clocks = kResolutions[(mode_ >> 4) & 3].dot_clocks;
  const bool visible = line_ >= kFirstVisibleLine;
  std::uint32_t* out = framebuffer_.data();
  if (visible) {
    out += static_cast<std::ptrdiff_t>(line_ - kFirstVisibleLine) * kVisibleWidth + kLeftBorder +
           static_cast<std::ptrdiff_t>(column_) * dot_clocks * kDotsPerWord;
  }
  for (int bit = 7; bit >= 0; --bit) {
    const int dot = (dots >> bit) & 1;
    std::uint8_t colour = 0;
    if ((mode_ & kSixteenColours) == 0) {
      const int pair = (mode_ & kCharacters) != 0 ? (((low >> bit) & 1) << 1) | dot : (dot << 1) | ((low >> bit) & 1);
      colour = palette_[static_cast<std::size_t>(pair)];
    } else if (dot != 0) {
      // the background of the word before stays until the foreground is first used
      background_ = low & 0x0F;
      colour = low >> 4;
    } else {
      colour = background_;
    }
    if (visible) {
      out = std::fill_n(out, dot_clocks, kColours[colour]);
    }
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync("next_clock", next_clock_);
    archive.sync("line", line_);
    archive.sync("column", column_);
    archive.sync("address", address_);
    archive.sync("strip", strip_);
    archive.sync("mode", mode_);
    archive.sync("one_word", one_word_);
    archive.sync("strip_line", strip_line_);
    archive.sync("strip_lines", strip_lines_);
    archive.sync_array("palette", std::span(palette_));
    archive.sync("character", character_);
    archive.sync("background", background_);
  });
}

} // namespace vitrine::cores::dai
