// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rainbow/graphics.h"

#include <algorithm>
#include <numeric>

namespace vitrine::cores::rainbow {
namespace {

constexpr std::int64_t kCpuClock = 4'814'680;
constexpr std::int64_t kFineClock = 1'949'250; // the chip's, from 31.188 MHz; half of it for the coarse picture
constexpr std::uint32_t kDark = 0xFF000000;
constexpr int kWordDots = 16;

constexpr std::uint8_t mirror(std::uint8_t value) {
  int bits = 0;
  for (int bit = 0; bit < 8; ++bit) {
    bits |= (value >> bit & 1) << (7 - bit);
  }
  return static_cast<std::uint8_t>(bits);
}

// The program sees the leftmost dot in the highest bit of the first byte, the chip in the lowest of its word.
constexpr std::uint16_t word_of(std::uint8_t first, std::uint8_t second) {
  return static_cast<std::uint16_t>(mirror(first) | mirror(second) << 8);
}

} // namespace

Graphics::Graphics(bool coarse)
    : coarse_(coarse), memory_(kPlanes * kPlaneWords), picture_(static_cast<std::size_t>(kWidth) * kHeight, kDark) {
  gdc_.entry_clocks = 8; // Digital's test wants a burst of commands to fill the FIFO
}

void Graphics::power_on() {
  std::ranges::fill(memory_, std::uint16_t{0});
  levels_.fill(0xFF);
  std::iota(scroll_.begin(), scroll_.end(), std::uint8_t{0});
  gdc_.reset();
  mode_ = 0;
  reset();
  set_colours();
}

void Graphics::reset() {
  selected_ = 0;
  buffer_at_ = 0;
  scroll_at_ = 0;
  levels_at_ = 0;
  repeated_ = 0;
  interrupt_ = false;
}

// ---- its registers ----

std::uint8_t Graphics::read(int port) {
  constexpr int kScrollMap = 0x80;
  switch (port & 7) {
  case 0:
    return mode_;
  case 1:
    return (selected_ & kScrollMap) != 0 ? scroll_[scroll_at_++] : std::uint8_t{0xFF};
  case 6:
    return status();
  case 7:
    return gdc_.read_data();
  default:
    return 0xFF;
  }
}

std::uint8_t Graphics::status() const {
  const auto& timing = gdc_.timing();
  int status = gdc_.status();
  const std::int64_t left = next_line_ - gdc_clock_;
  const bool next = left < std::int64_t{timing.words_per_line() - timing.active_words} * 2;
  if (next) {
    status |= Gdc::kHorizontalBlank;
  }
  // The vertical sync comes and goes with the blank between two lines: Digital's test counts 260 blanks from the end of
  // one to the start of the next.
  const int line = line_ + (next ? 1 : 0);
  const int sync = timing.active_lines + timing.vertical_front;
  if (line >= sync && line < sync + timing.vertical_sync) {
    status |= Gdc::kVerticalSync;
  }
  return static_cast<std::uint8_t>(status);
}

void Graphics::write(int port, std::uint8_t value) {
  switch (port & 7) {
  case 0:
    reset();
    break;
  case 1:
    write_selected(value);
    break;
  case 2:
    buffer_[buffer_at_] = value;
    buffer_at_ = (buffer_at_ + 1) % buffer_.size();
    break;
  case 3:
    selected_ = static_cast<std::uint8_t>(~value);
    if ((selected_ & 0x20) != 0) {
      levels_at_ = 0;
    }
    if ((selected_ & 0x80) != 0) {
      scroll_at_ = 0;
    }
    break;
  case 4:
    kept_bits_ = static_cast<std::uint16_t>((kept_bits_ & 0x00FF) | mirror(value) << 8);
    break;
  case 5:
    kept_bits_ = static_cast<std::uint16_t>((kept_bits_ & 0xFF00) | mirror(value));
    break;
  case 6:
    gdc_.write_parameter(value);
    gdc_.run_to(gdc_clock_);
    break;
  default:
    gdc_.write_command(value);
    gdc_.run_to(gdc_clock_);
    break;
  }
}

void Graphics::write_selected(std::uint8_t value) {
  const auto selected = [&](int bit) { return (selected_ >> bit & 1) != 0; };
  if (selected(0)) {
    buffer_at_ = 0;
  }
  if (selected(1)) {
    repeats_ = static_cast<std::uint8_t>(16 - (value & 0x0F));
    repeated_ = 0;
  }
  if (selected(2)) {
    pattern_ = value;
    repeated_ = 0;
  }
  if (selected(3)) {
    colours_ = value;
  }
  if (selected(4)) {
    planes_ = value;
  }
  if (selected(5)) {
    levels_[levels_at_] = value;
    levels_at_ = (levels_at_ + 1) % levels_.size();
    set_colours();
  }
  if (selected(6)) {
    mode_ = value;
    if ((mode_ & kInterrupts) == 0) {
      interrupt_ = false;
    }
    set_colours();
  }
  if (selected(7) && (mode_ & kScrollKept) == 0) {
    scroll_[scroll_at_++] = value;
  }
}

// ---- its memory ----

std::uint16_t Graphics::read_word(std::uint32_t address) const {
  const auto plane = static_cast<std::size_t>(mode_ >> 2 & 3);
  const std::uint16_t word = memory_[plane * kPlaneWords + place(address)];
  return word_of(static_cast<std::uint8_t>(word), static_cast<std::uint8_t>(word >> 8));
}

std::uint16_t Graphics::take_word() {
  const std::uint16_t word = word_of(buffer_[buffer_at_], buffer_[buffer_at_ | 1U]);
  buffer_at_ = (buffer_at_ + 2) % buffer_.size();
  return static_cast<std::uint16_t>(~word);
}

bool Graphics::take_pattern_bit() {
  const bool bit = (pattern_ & 1) != 0;
  if (++repeated_ >= repeats_) {
    repeated_ = 0;
    pattern_ = static_cast<std::uint8_t>(pattern_ >> 1 | pattern_ << 7);
  }
  return bit;
}

void Graphics::write_word(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  std::uint16_t source = 0;
  std::uint16_t written = 0;
  if ((mode_ & kVector) != 0) {
    // In a cycle that reads all ones, the chip leaves noughts where the dots go.
    const bool clears = operation == Gdc::kReset || operation == Gdc::kComplement;
    written = clears ? data : operation == Gdc::kReplace ? static_cast<std::uint16_t>(mask & ~data) : std::uint16_t{0};
    source = take_pattern_bit() ? 0xFFFF : 0;
  } else {
    written = static_cast<std::uint16_t>(~kept_bits_);
    source = take_word();
  }
  if ((mode_ & kWrites) == 0) {
    return;
  }
  enum { kReplace = 0, kComplement = 1 };
  const int function = planes_ >> 4 & 3;
  const std::size_t at = place(address);
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if ((planes_ >> plane & 1) != 0) {
      continue;
    }
    const int ones = (colours_ >> (4 + plane) & 1) != 0 ? 0xFFFF : 0;
    const int noughts = (colours_ >> plane & 1) != 0 ? 0xFFFF : 0;
    std::uint16_t& word = memory_[plane * kPlaneWords + at];
    // Digital's test shows that the background's colour takes part in all three, and that the second changes the dots
    // whose colour is nought; its guide has both otherwise.
    const int colour = (source & ones) | (~source & noughts);
    const int made = function == kReplace ? colour : function == kComplement ? word ^ ~colour : word | colour;
    word = static_cast<std::uint16_t>((made & written) | (word & ~written));
  }
}

// ---- its picture ----

void Graphics::set_monitor(Monitor monitor, int red, int green, int blue) {
  monitor_ = monitor;
  phosphor_ = {red, green, blue};
  set_colours();
}

void Graphics::set_colours() {
  const auto full = [](int level) { return static_cast<std::uint32_t>((15 - level) * 255 / 15); };
  constexpr std::uint32_t kFull = 255;
  for (std::size_t pen = 0; pen < pens_.size(); ++pen) {
    const int first = levels_[pen];
    const int second = levels_[pen + pens_.size()];
    const int brightness = second >> 4;
    const std::uint32_t mono = full(coarse_ ? (brightness & 3) * 5 : brightness);
    if (monitor_ == Monitor::Monochrome) {
      const auto part = [&](std::size_t gun) { return static_cast<std::uint32_t>(phosphor_[gun]) * mono / kFull; };
      pens_[pen] = kDark | part(0) << 16 | part(1) << 8 | part(2);
      continue;
    }
    const std::uint32_t red = shown() ? full(first >> 4) : 0;
    const std::uint32_t blue = shown() ? full(second & 0x0F) : 0;
    const std::uint32_t green = monitor_ == Monitor::Colour ? mono : shown() ? full(first & 0x0F) : 0;
    pens_[pen] = kDark | red << 16 | green << 8 | blue;
  }
}

void Graphics::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    const std::int64_t rate = (mode_ & kFine) != 0 ? kFineClock : kFineClock / 2;
    // No further than the next line, in whole clocks of the 8088.
    const std::int64_t left = std::max<std::int64_t>(next_line_ - gdc_clock_, 1);
    const std::int64_t step = std::min(clock - clock_, (left * kCpuClock - part_ + rate - 1) / rate);
    clock_ += step;
    part_ += step * rate;
    gdc_clock_ += part_ / kCpuClock;
    part_ %= kCpuClock;
    gdc_.run_to(gdc_clock_);
    if (gdc_clock_ >= next_line_) {
      begin_line();
    }
  }
}

void Graphics::begin_line() {
  const auto& timing = gdc_.timing();
  if (++line_ >= std::max(timing.lines_per_field(), 16)) {
    line_ = 0;
    begin_field();
  }
  const bool blank = line_ >= timing.active_lines;
  gdc_.begin_line(gdc_clock_, blank);
  if (!blank) {
    draw_line(line_);
  } else if (line_ == timing.active_lines + timing.vertical_front && (mode_ & kInterrupts) != 0) {
    interrupt_ = true;
  }
  next_line_ += std::int64_t{std::max(timing.words_per_line(), 8)} * 2;
}

void Graphics::begin_field() {
  shown_fine_ = (mode_ & kFine) != 0;
  gdc_.begin_field();
}

void Graphics::draw_line(int row) {
  const Gdc::Line line = gdc_.next_line();
  if (row >= kHeight) {
    return;
  }
  const auto dots = std::span(picture_).subspan(static_cast<std::size_t>(row) * kWidth, kWidth);
  if (!gdc_.display_enabled()) {
    std::ranges::fill(dots, kDark);
    return;
  }
  const std::size_t width = shown_fine_ ? 800 : 384;
  const std::size_t planes = shown_fine_ ? 2 : 4;
  std::uint32_t address = line.address;
  for (std::size_t dot = 0; dot < width; dot += kWordDots) {
    const std::size_t at = place(address++);
    std::array<int, kPlanes> words{};
    for (std::size_t plane = 0; plane < planes; ++plane) {
      words[plane] = memory_[plane * kPlaneWords + at];
    }
    for (std::size_t bit = 0; bit < kWordDots; ++bit) {
      const int pen =
          (words[0] >> bit & 1) | (words[1] >> bit & 1) << 1 | (words[2] >> bit & 1) << 2 | (words[3] >> bit & 1) << 3;
      dots[dot + bit] = pens_[static_cast<std::size_t>(pen)];
    }
  }
}

emu::VideoView Graphics::view() const {
  constexpr int kVirtualWidth = 640;
  constexpr int kVirtualHeight = 480;
  return {picture_.data(), shown_fine_ ? kWidth : 384, kHeight, kWidth, kVirtualWidth, kVirtualHeight};
}

void Graphics::sync_state(emu::StateArchive& archive) {
  archive.section("graphics", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("selected", selected_);
    archive.sync("mode", mode_);
    archive.sync("planes", planes_);
    archive.sync("colours", colours_);
    archive.sync("kept_bits", kept_bits_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("buffer_at", buffer_at_);
    archive.sync_array("scroll", std::span(scroll_));
    archive.sync("scroll_at", scroll_at_);
    archive.sync_array("levels", std::span(levels_));
    archive.sync("levels_at", levels_at_);
    archive.sync("pattern", pattern_);
    archive.sync("repeats", repeats_);
    archive.sync("repeated", repeated_);
    archive.sync("interrupt", interrupt_);
    archive.sync("clock", clock_);
    archive.sync("gdc_clock", gdc_clock_);
    archive.sync("part", part_);
    archive.sync("next_line", next_line_);
    archive.sync("line", line_);
    archive.sync("shown_fine", shown_fine_);
    archive.sync_array("picture", std::span(picture_));
    gdc_.sync_state(archive);
  });
  set_colours();
}

} // namespace vitrine::cores::rainbow
