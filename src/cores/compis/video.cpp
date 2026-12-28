// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/compis/hrg.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/compis/video.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::compis {
namespace {

// The chip's 2xWCLK, 2.2525 MHz, over the CPU's 7.68 MHz.
constexpr std::int64_t kGdcClocks = 901;
constexpr std::int64_t kCpuClocks = 3072;

constexpr std::uint32_t kDark = 0xFF000000;
constexpr std::size_t kHrgBytes = 0x8000;
constexpr std::size_t kUhrgBytes = 0x20000;

} // namespace

Video::Video(bool ultra)
    : memory_(ultra ? kUhrgBytes : kHrgBytes), picture_(static_cast<std::size_t>(kMostWidth) * kMostHeight, kDark),
      ultra_(ultra) {}

void Video::reset() {
  gdc_.reset();
  fast_ = false;
  board_status_ = 0;
}

void Video::clear() { std::ranges::fill(memory_, std::uint8_t{0}); }

std::uint16_t Video::Bus::gdc_read(std::uint32_t address) const {
  const std::size_t at = video.offset(address);
  return static_cast<std::uint16_t>(video.memory_[at] | video.memory_[at + 1] << 8);
}

void Video::Bus::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  int word = gdc_read(address);
  switch (operation) {
  case Gdc::kReplace:
    word = (word & ~mask) | data;
    break;
  case Gdc::kComplement:
    word ^= data;
    break;
  case Gdc::kReset:
    word &= ~data;
    break;
  default:
    word |= data;
    break;
  }
  const std::size_t at = video.offset(address);
  video.memory_[at] = static_cast<std::uint8_t>(word);
  video.memory_[at + 1] = static_cast<std::uint8_t>(word >> 8);
}

// ---- the raster ----

void Video::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    const std::int64_t to = std::min(clock, std::max(next_line_, clock_));
    gdc_part_ += (to - clock_) * kGdcClocks * (fast_ ? 4 : 1);
    gdc_clock_ += gdc_part_ / kCpuClocks;
    gdc_part_ %= kCpuClocks;
    clock_ = to;
    gdc_.run_to(gdc_clock_);
    if (clock_ < next_line_) {
      continue;
    }
    if (line_ == 0) {
      begin_field();
    }
    gdc_.begin_line(gdc_clock_, line_ < blank_lines_);
    if (line_ >= blank_lines_) {
      draw_line(line_ - blank_lines_);
    }
    ++line_;
    next_line_ = field_start_ + std::int64_t{line_} * kFrameClocks / lines_;
    if (line_ == lines_) {
      line_ = 0;
      field_start_ += kFrameClocks;
    }
  }
}

// However the chip is set, a picture takes a fiftieth of a second: the monitor would follow nothing else. UHRG's 800
// lines are interlaced, in two fields of 400 (a hundred a second); they are drawn here in one go, from the top down.
void Video::begin_field() {
  constexpr int kInterlaced = 0x09; // both bits of the mode
  const auto& timing = gdc_.timing();
  const int fields = (timing.mode & kInterlaced) == kInterlaced ? 2 : 1;
  lines_ = std::clamp(timing.lines_per_field() * fields, 100, 2000);
  height_ = std::clamp(timing.active_lines * fields, 16, std::min(kMostHeight, lines_ - 1));
  width_ = std::clamp(timing.active_words * 16, 16, kMostWidth);
  blank_lines_ = lines_ - height_;
  gdc_.begin_field();
}

void Video::draw_line(int row) {
  const Gdc::Line line = gdc_.next_line();
  if (row >= height_) {
    return;
  }
  const auto dots = std::span(picture_).subspan(static_cast<std::size_t>(row) * static_cast<std::size_t>(width_),
                                                static_cast<std::size_t>(width_));
  if (!gdc_.display_enabled()) {
    std::ranges::fill(dots, kDark);
    return;
  }
  std::uint32_t address = line.address;
  for (std::size_t dot = 0; dot < dots.size(); dot += 16) {
    const int word = bus_.gdc_read(address++);
    for (std::size_t bit = 0; bit < 16; ++bit) {
      dots[dot + bit] = (word >> bit & 1) != 0 ? lit_ : kDark;
    }
  }
}

// ---- ports ----

std::uint8_t Video::read(int port) {
  switch (port >> 1 & 7) {
  case 0: {
    const auto& timing = gdc_.timing();
    int status = gdc_.status();
    const int current = (line_ == 0 ? lines_ - 1 : line_ - 1) % std::max(timing.lines_per_field(), 1);
    if (current >= timing.vertical_front && current < timing.vertical_front + timing.vertical_sync) {
      status |= Gdc::kVerticalSync;
    }
    const std::int64_t line_clocks = kFrameClocks / lines_;
    const std::int64_t left = next_line_ - clock_;
    const int blank_words = timing.words_per_line() - timing.active_words;
    if (left * timing.words_per_line() < line_clocks * blank_words) {
      status |= Gdc::kHorizontalBlank;
    }
    return static_cast<std::uint8_t>(status);
  }
  case 1:
    return gdc_.read_data();
  case 2:
    // Something of the board's that goes round, which the ROM waits for.
    switch (board_status_) {
    case 0x04:
      board_status_ = 0x44;
      break;
    case 0x44:
      board_status_ = 0x64;
      break;
    default:
      board_status_ = 0x04;
      break;
    }
    return board_status_;
  default:
    return 0;
  }
}

void Video::write(int port, std::uint8_t value) {
  switch (port >> 1 & 7) {
  case 0:
    gdc_.write_parameter(value);
    break;
  case 1:
    gdc_.write_command(value);
    break;
  case 2:
    fast_ = ultra_ && (value & 0x80) != 0;
    break;
  default:
    break;
  }
  gdc_.run_to(gdc_clock_);
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("fast", fast_);
    archive.sync("board_status", board_status_);
    archive.sync("clock", clock_);
    archive.sync("gdc_clock", gdc_clock_);
    archive.sync("gdc_part", gdc_part_);
    archive.sync("field_start", field_start_);
    archive.sync("next_line", next_line_);
    archive.sync("line", line_);
    archive.sync("lines", lines_);
    archive.sync("blank_lines", blank_lines_);
    archive.sync("width", width_);
    archive.sync("height", height_);
    archive.sync_array("picture", std::span(picture_));
    gdc_.sync_state(archive);
  });
}

} // namespace vitrine::cores::compis
