// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/mda.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::size_t kMdaBytes = 0x1000;
constexpr std::size_t kHerculesBytes = 0x10000;
// The first half of IBM's character generator: rows 0 to 7 of each character, then rows 8 to 13.
constexpr std::size_t kFontBytes = 0x1000;
constexpr int kUnderlineRow = 12;

// The window of the raster of 882 dots by 370 lines that is shown.
constexpr int kFirstDot = 136;
constexpr int kFirstLine = 16;
constexpr int kVirtualHeight = 552; // 720 by 350 dots fill a picture of four to three

constexpr int kEarliestLineEnd = 800;
constexpr int kLatestLineEnd = 960;
constexpr int kEarliestFieldEnd = 300;
constexpr int kLatestFieldEnd = 410;

constexpr int kCursorBlinkFields = 8;
constexpr int kTextBlinkFields = 16;

// As the CGA's, counted in this card's dots.
constexpr std::array<int, 16> kWaitDots{14, 13, 12, 11, 10, 9, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15};

std::array<std::uint32_t, 3> shades(Mda::Phosphor phosphor) {
  switch (phosphor) {
  case Mda::Phosphor::kAmber:
    return {0xFF000000, 0xFFC87A10, 0xFFFFC04A};
  case Mda::Phosphor::kWhite:
    return {0xFF000000, 0xFFB0B4B8, 0xFFFFFFFF};
  default:
    return {0xFF000000, 0xFF1FA63A, 0xFF62FF7E};
  }
}

} // namespace

Mda::Mda(bool hercules, std::span<const std::uint8_t> font, bool character_memory)
    : hercules_(hercules), shades_(shades(Phosphor::kGreen)), font_(kFontBytes),
      characters_(character_memory ? kCharacterBytes : 0), memory_(hercules ? kHerculesBytes : kMdaBytes),
      crtc_(devices::Crtc6845<Mda>::Type::Type2, *this), screen_(static_cast<std::size_t>(kLineDots) * kLines),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000) {
  if (font.size() >= kFontBytes) {
    std::copy_n(font.begin(), kFontBytes, font_.begin());
  }
  crtc_.hard_reset();
}

void Mda::set_phosphor(Phosphor phosphor) { shades_ = shades(phosphor); }

void Mda::reset() {
  crtc_.reset();
  mode_ = 0;
  configuration_ = 0;
}

std::int64_t Mda::wait_ticks(std::int64_t cycle_start) {
  return kWaitDots[static_cast<std::size_t>((cycle_start / kMonochromeDotTicks + 7) & 15)] * kMonochromeDotTicks;
}

void Mda::run_to(std::int64_t time) {
  const std::int64_t dot = time / kMonochromeDotTicks;
  while (character_start_ + character_width_ <= dot) {
    draw_character();
    next_character();
  }
}

void Mda::next_character() {
  beam_x_ += character_width_;
  character_start_ += character_width_;
  crtc_.clock();
  character_width_ = graphics() ? 16 : 9;
  if (crtc_.vsync() && !vsync_ && beam_y_ >= kEarliestFieldEnd) {
    end_field();
  }
  vsync_ = crtc_.vsync();
  if ((crtc_.hsync() && !hsync_ && beam_x_ >= kEarliestLineEnd) || beam_x_ >= kLatestLineEnd) {
    end_line();
  }
  hsync_ = crtc_.hsync();
}

void Mda::end_line() {
  beam_x_ = 0;
  if (++beam_y_ >= kLatestFieldEnd) {
    end_field();
  }
}

void Mda::end_field() {
  for (int y = 0; y < kHeight; ++y) {
    const std::uint8_t* dots = screen_.data() + static_cast<std::size_t>(y + kFirstLine) * kLineDots + kFirstDot;
    std::uint32_t* target = pixels_.data() + static_cast<std::size_t>(y) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      target[x] = shades_[dots[x]];
    }
  }
  std::fill(screen_.begin(), screen_.end(), std::uint8_t{0});
  beam_y_ = 0;
  ++fields_;
}

emu::VideoView Mda::video() const { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kVirtualHeight, 1}; }

void Mda::draw_character() {
  lit_ = false;
  if (!crtc_.disptmg() || (mode_ & 0x08) == 0 || beam_y_ >= kLines) {
    return;
  }
  std::uint8_t* line = screen_.data() + static_cast<std::size_t>(beam_y_) * kLineDots + beam_x_;
  if (character_width_ == 16) {
    const std::size_t address =
        static_cast<std::size_t>((mode_ & 0x80) << 8 | (crtc_.ra() & 3) << 13 | (crtc_.vma() & 0x0FFF) << 1);
    const int word = memory_[address] << 8 | memory_[address + 1];
    for (int x = 0; x < 16; ++x) {
      line[x] = static_cast<std::uint8_t>(word >> (15 - x) & 1);
    }
    lit_ = (word & 1) != 0;
    return;
  }

  const std::size_t address = static_cast<std::size_t>(crtc_.vma() << 1) & (hercules_ ? 0x3FFF : 0x0FFF);
  const std::uint8_t character = memory_[address];
  const std::uint8_t attribute = memory_[address + 1];
  const int ra = crtc_.ra() & 15;
  const bool blinking = (mode_ & 0x20) != 0;
  const bool reverse = (attribute & 0x77) == 0x70;
  const bool shown = (attribute & 0x77) != 0;
  int row = font_[static_cast<std::size_t>((ra & 8) << 8 | character << 3 | (ra & 7))];
  // The box drawing characters go on into the ninth dot.
  row = row << 1 | ((character & 0xE0) == 0xC0 ? row & 1 : 0);
  if (has_character_memory()) {
    const auto at = static_cast<std::size_t>((character << 4 | ra) << 1);
    row = characters_[at] << 1 | (characters_[at + 1] & 1);
  }
  if ((attribute & 0x07) == 1 && ra == kUnderlineRow) {
    row = 0x1FF;
  }
  if (!shown || (blinking && (attribute & 0x80) != 0 && (fields_ / kTextBlinkFields & 1) != 0)) {
    row = 0;
  }
  if (crtc_.cudisp() && (fields_ / kCursorBlinkFields & 1) == 0) {
    row = 0x1FF;
  }
  const auto bright = static_cast<std::uint8_t>((attribute & 0x08) != 0 ? 2 : 1);
  const std::uint8_t background = !reverse                               ? std::uint8_t{0}
                                  : !blinking && (attribute & 0x80) != 0 ? std::uint8_t{2}
                                                                         : std::uint8_t{1};
  const std::uint8_t foreground = reverse ? static_cast<std::uint8_t>(bright == 2 ? 2 : 0) : bright;
  for (int x = 0; x < 9; ++x) {
    line[x] = (row >> (8 - x) & 1) != 0 ? foreground : background;
  }
  lit_ = line[8] != 0;
}

std::uint8_t Mda::peek_port(int port) const {
  if (port < 8) {
    return (port & 1) != 0 ? crtc_.reg(crtc_.index()) : std::uint8_t{0xFF};
  }
  if (port == 0x0A) {
    // Bit 7 is the Hercules': low during the vertical sync pulse.
    const int top = hercules_ && !crtc_.vsync() ? 0x80 : hercules_ ? 0 : 0x80;
    return static_cast<std::uint8_t>(top | 0x70 | (lit_ ? 8 : 0) | (crtc_.hsync() ? 1 : 0));
  }
  return 0xFF;
}

std::uint8_t Mda::read_port(int port) {
  return port < 8 && (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : peek_port(port);
}

void Mda::write_port(int port, std::uint8_t value) {
  if (port < 8) {
    if ((port & 1) != 0) {
      crtc_.write_data(value);
    } else {
      crtc_.write_index(value);
    }
  } else if (port == 0x08) {
    // The configuration switch says what a Hercules card lets through.
    const int allowed = 0x29 | ((configuration_ & 1) != 0 ? 0x02 : 0) | ((configuration_ & 2) != 0 ? 0x80 : 0);
    mode_ = static_cast<std::uint8_t>(value & (hercules_ ? allowed : 0x29));
  } else if (port == 0x0F && hercules_) {
    configuration_ = value & 3;
  }
}

void Mda::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  run_to(time);
  memory_[address & (memory_.size() - 1)] = value;
}

void Mda::write_character(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  run_to(time);
  characters_[address & (kCharacterBytes - 1)] = value;
}

void Mda::sync_state(emu::StateArchive& archive) {
  archive.section("MDA", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    crtc_.sync_state(archive);
    archive.sync("mode", mode_);
    archive.sync("configuration", configuration_);
    archive.sync("character_start", character_start_);
    archive.sync("character_width", character_width_);
    archive.sync("beam_x", beam_x_);
    archive.sync("beam_y", beam_y_);
    archive.sync("hsync", hsync_);
    archive.sync("vsync", vsync_);
    archive.sync("lit", lit_);
    archive.sync("fields", fields_);
    archive.sync_array("screen", std::span(screen_));
    if (has_character_memory()) {
      archive.sync_array("characters", std::span(characters_));
    }
  });
}

} // namespace vitrine::cores::ibmpc
