// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc87/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::kc87 {
namespace {

constexpr std::uint16_t kColourBase = 0xE800;
constexpr std::uint16_t kScreenBase = 0xEC00;

constexpr int kColumns = 40;
constexpr int kTextDots = kColumns * 8;
constexpr int kTextCycles = (kTextDots + kDotsPerCycle - 1) / kDotsPerCycle;

// The colour card's outputs are plain logic levels, so the colours are the full ones, red in bit 0.
constexpr std::array<std::uint32_t, 8> kPalette = {0xFF000000, 0xFFFF0000, 0xFF00FF00, 0xFFFFFF00,
                                                   0xFF0000FF, 0xFFFF00FF, 0xFF00FFFF, 0xFFFFFFFF};
constexpr std::uint8_t kWhiteOnBlack = 0x70;
constexpr std::uint8_t kBlink = 0x80;

// The Robotron board's picture stands in the middle of the text's.
constexpr int kBoardLeft = 32;
constexpr int kBoardDots = 256;
constexpr std::size_t kBoardLine = kBoardDots / 8;
constexpr std::size_t kBoardMemory = 8192;

// The character generator's switches (writes only).
constexpr std::uint16_t kSoftFontMap = 0xEBFC;
constexpr std::uint16_t kSoftFontShow = 0xEBFE;
constexpr std::uint16_t kSoftFontOff = 0xEBFF;

} // namespace

Video::Video(std::vector<std::uint8_t> font, const Setup& setup) : font_(std::move(font)), setup_(setup) {
  dots_.assign(setup.graphics == Graphics::None ? 0 : kBoardMemory, 0);
}

void Video::power_on() {
  // Static RAM comes up with whatever it holds: a fixed mix, which the operating system clears at once.
  for (std::size_t index = 0; index < kBank; ++index) {
    screen_[index] = static_cast<std::uint8_t>(index * 0x9D ^ (index >> 3));
    colours_[index] = static_cast<std::uint8_t>((index * 0x35 ^ (index >> 2)) & 0x7F);
  }
  soft_font_.fill(0);
  std::fill(dots_.begin(), dots_.end(), std::uint8_t{0});
  frame_ = 0;
  reset();
}

void Video::reset() {
  port_a_ = 0;
  dots_mode_ = 0;
  dots_address_ = 0;
  second_font_ = false;
  soft_font_shown_ = false;
  soft_font_mapped_ = false;
}

// ---- the memories ----

std::uint8_t Video::peek(std::uint16_t address) const {
  const std::size_t offset = address & (kBank - 1);
  if (address < kScreenBase) {
    if (soft_font_mapped_) {
      return soft_font_[offset];
    }
    return setup_.colour ? colours_[offset] : 0xFF;
  }
  if (setup_.graphics == Graphics::Krt && dots_on()) {
    return dots_[(dots_mode_ & 7u) * kBank + offset];
  }
  return screen_[offset];
}

void Video::poke(std::uint16_t address, std::uint8_t value) {
  const std::size_t offset = address & (kBank - 1);
  if (address < kScreenBase) {
    (soft_font_mapped_ ? soft_font_ : colours_)[offset] = value;
  } else if (setup_.graphics == Graphics::Krt && dots_on()) {
    dots_[(dots_mode_ & 7u) * kBank + offset] = value;
  } else {
    screen_[offset] = value;
  }
}

void Video::write(std::uint16_t address, std::uint8_t value) {
  if (setup_.soft_characters && (address == kSoftFontMap || address == kSoftFontShow || address == kSoftFontOff)) {
    soft_font_mapped_ = address == kSoftFontMap;
    soft_font_shown_ = address == kSoftFontShow;
  }
  poke(address, value);
}

int Video::wait(int frame_cycle) const {
  const int line = frame_cycle / kLineCycles - kTopBorder;
  if (line < 0 || line >= rows() * lines_per_row() || line % lines_per_row() >= 8) {
    return 0;
  }
  return std::max(0, kTextCycles - frame_cycle % kLineCycles);
}

// ---- the boards' ports ----

bool Video::takes_port(std::uint8_t port) const {
  switch (port) {
  case 0xB8:
    return setup_.graphics != Graphics::None;
  case 0xB9:
  case 0xBA:
    return setup_.graphics == Graphics::Robotron;
  case 0xBB:
    return font_.size() > kFontSize;
  default:
    return false;
  }
}

std::uint8_t Video::read_port(std::uint16_t port) const {
  switch (port & 0xFF) {
  case 0xB8:
    return dots_mode_;
  case 0xBA:
    return dots_[((port & 0xFF00u) | dots_address_) % kBoardMemory];
  default:
    return 0xFF;
  }
}

void Video::write_port(std::uint16_t port, std::uint8_t value) {
  switch (port & 0xFF) {
  case 0xB8:
    dots_mode_ = value;
    break;
  case 0xB9:
    dots_address_ = value;
    break;
  case 0xBA:
    dots_[((port & 0xFF00u) | dots_address_) % kBoardMemory] = value;
    break;
  case 0xBB:
    second_font_ = !second_font_;
    break;
  default:
    break;
  }
}

// ---- the beam ----

void Video::begin_frame() {
  drawn_ = 0;
  ++frame_;
}

void Video::draw_until(int frame_cycle) {
  // The frame begins with its first text column, so the left border of each line is the end of the line before it:
  // counting from kLeftBorder dots earlier keeps a line's picture together.
  const int target = std::min(frame_cycle, kFrameCycles) * kDotsPerCycle + kLeftBorder;
  while (drawn_ < target) {
    const int line = drawn_ / kLineDots;
    if (line >= kVisibleHeight) {
      drawn_ = target;
      return;
    }
    const int from = drawn_ % kLineDots;
    const int to = std::min(kLineDots, from + target - drawn_);
    if (from < kVisibleWidth) {
      draw_line_part(line, from, std::min(to, kVisibleWidth));
    }
    drawn_ += to - from;
  }
}

Video::Cell Video::text_cell(int line, int column) const {
  const int height = lines_per_row();
  const auto offset = static_cast<std::size_t>(line / height * kColumns + column);
  const auto row = static_cast<std::size_t>(line % height);
  Cell cell;
  cell.colour = setup_.colour ? colours_[offset] : kWhiteOnBlack;
  if (setup_.graphics == Graphics::Krt && dots_on()) {
    cell.pattern = dots_[row * kBank + offset];
  } else {
    const std::uint8_t code = screen_[offset];
    if (soft_font_shown_ && code >= 0x80) {
      cell.pattern = soft_font_[(code - 0x80u) * 8 + row];
    } else {
      cell.pattern = font_[(second_font_ ? kFontSize : 0) + code * std::size_t{8} + row];
    }
  }
  // Blinking swaps ink and paper: bit 3 of a counter of frame syncs, eight frames each way.
  if ((cell.colour & kBlink) != 0 && (frame_ & 0x08) != 0) {
    cell.pattern = static_cast<std::uint8_t>(~cell.pattern);
  }
  return cell;
}

void Video::draw_line_part(int line, int from, int to) {
  std::uint32_t* out = pixels_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleWidth;
  const int text_line = line - kTopBorder;
  const bool in_text =
      text_line >= 0 && text_line < rows() * lines_per_row() && text_line % lines_per_row() < 8;
  const bool board = setup_.graphics == Graphics::Robotron && dots_on();
  const bool in_board = text_line >= 0 && text_line < 192;
  const std::uint32_t edge = kPalette[static_cast<std::size_t>(board && (dots_mode_ & 0x80) == 0 ? 0 : border())];

  int x = from;
  while (x < to) {
    const int dot = x - kLeftBorder;
    if (board && in_board && dot >= kBoardLeft && dot < kBoardLeft + kBoardDots) {
      const int column = (dot - kBoardLeft) / 8;
      const std::uint8_t pattern =
          dots_[static_cast<std::size_t>(text_line) * kBoardLine + static_cast<std::size_t>(column)];
      const std::uint8_t mask = static_cast<std::uint8_t>(0x80 >> (dot & 7));
      out[x++] = kPalette[static_cast<std::size_t>((pattern & mask) != 0 ? dots_mode_ >> 4 & 7 : dots_mode_ & 7)];
      continue;
    }
    if (!board && in_text && dot >= 0 && dot < kTextDots) {
      const Cell cell = text_cell(text_line, dot / 8);
      const std::uint32_t ink = kPalette[static_cast<std::size_t>(cell.colour >> 4 & 7)];
      const std::uint32_t paper = kPalette[static_cast<std::size_t>(cell.colour & 7)];
      const int end = std::min(to, (dot / 8 + 1) * 8 + kLeftBorder);
      for (; x < end; ++x) {
        out[x] = ((cell.pattern << ((x - kLeftBorder) & 7)) & 0x80) != 0 ? ink : paper;
      }
      continue;
    }
    out[x++] = edge;
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("kc87_video", 1, [&] {
    archive.sync_array("screen", std::span(screen_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("soft_font", std::span(soft_font_));
    archive.sync_vector("dots", dots_);
    archive.sync("port_a", port_a_);
    archive.sync("dots_mode", dots_mode_);
    archive.sync("dots_address", dots_address_);
    archive.sync("second_font", second_font_);
    archive.sync("soft_font_shown", soft_font_shown_);
    archive.sync("soft_font_mapped", soft_font_mapped_);
    archive.sync("frame", frame_);
  });
}

} // namespace vitrine::cores::kc87
