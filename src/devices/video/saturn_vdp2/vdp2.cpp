// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp2_regs.hpp,vdp2_defs.hpp,vdp_state.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

// The registers, the memory and the beam. vdp2_draw.cpp has the picture.

#include "devices/video/saturn_vdp2/vdp2.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kNothing = 0xFFFFFFFF;

// How many dots a line has of picture, of its right border with the sync, and of its left border. The last four modes
// are those for monitors of 31 kHz, whose borders nobody has measured.
struct LineParts {
  int picture, right, left;
};
constexpr std::array<LineParts, 8> kLineParts{{{320, 80, 27},
                                               {352, 80, 23},
                                               {640, 160, 54},
                                               {704, 160, 46},
                                               {160, 40, 13},
                                               {176, 24, 12},
                                               {320, 80, 26},
                                               {352, 48, 24}}};

// The line at which each part of the picture ends, for a whole picture or the first field; the second field has a line
// less, or two more on a monitor of 31 kHz.
using PhaseEnds = std::array<int, 6>;
constexpr std::array<PhaseEnds, 2> kNtsc{{{224, 232, 237, 255, 262, 263}, {240, 240, 245, 255, 262, 263}}};
constexpr std::array<PhaseEnds, 3> kPal{
    {{224, 256, 259, 281, 312, 313}, {240, 264, 267, 289, 312, 313}, {256, 272, 275, 297, 312, 313}}};
constexpr std::array<PhaseEnds, 2> kMonitor{{{480, 496, 506, 509, 524, 525}, {480, 496, 506, 546, 561, 562}}};

[[nodiscard]] int phase_end(std::uint8_t mode, bool pal, bool second_field, unsigned phase) {
  const bool monitor = (mode & 4) != 0;
  const unsigned size = mode >> 4 & 3;
  const PhaseEnds& ends = monitor ? kMonitor[mode & 1] : pal ? kPal[std::min(size, 2U)] : kNtsc[size & 1];
  return ends[phase] + (second_field && phase >= 4 ? (monitor ? 2 : -1) : 0);
}

[[nodiscard]] constexpr std::uint32_t widened(std::uint16_t colour) {
  return static_cast<std::uint32_t>(colour & 0x8000) << 16 | static_cast<std::uint32_t>(colour & 0x7C00) << 9 |
         static_cast<std::uint32_t>(colour & 0x03E0) << 6 | static_cast<std::uint32_t>(colour & 0x001F) << 3;
}

} // namespace

SaturnVdp2::SaturnVdp2(Console& console, SaturnVdp1& sprites, bool pal)
    : console_(console), sprites_(sprites), pal_(pal) {
  power_on(0);
}

void SaturnVdp2::power_on(std::int64_t now) {
  std::fill(memory_.begin(), memory_.end(), std::uint8_t{0});
  colours_.fill(0);
  std::fill(pixels_.begin(), pixels_.end(), 0xFF000000U);
  finished_ = 0;
  reset(now);
}

void SaturnVdp2::reset(std::int64_t now) {
  registers_.fill(0);
  part_ = Part::Picture;
  phase_ = Phase::Picture;
  line_ = 0;
  odd_ = second_field_ = hblank_ = vblank_ = latched_ = false;
  shown_ = back_border_ = false;
  mode_ = 0;
  beam_x_ = 0;
  beam_y_ = 0x3FF;
  line_skip_ = 0;
  scrolled_ = {};
  turned_ = {};
  fetches_ = {};
  colours_stale_ = accesses_stale_ = true;
  set_mode();
  next_ = now + kLineParts[0].picture * 4;
}

// ---- memory ----

void SaturnVdp2::write_memory(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  offset &= kMemory - 2;
  if ((mask & 0xFF00) != 0)
    memory_[offset] = static_cast<std::uint8_t>(value >> 8);
  if ((mask & 0x00FF) != 0)
    memory_[offset + 1] = static_cast<std::uint8_t>(value);
}

// With colours of 24 bits, the two halves of each lie in different halves of the memory.
std::size_t SaturnVdp2::colour_place(std::uint32_t offset) const {
  offset &= kColours - 2;
  return colour_mode() < 2 ? offset : (offset & 2) << 10 | (offset >> 1 & 0x7FE);
}

std::uint16_t SaturnVdp2::read_colour(std::uint32_t offset) const {
  const std::size_t at = colour_place(offset);
  return static_cast<std::uint16_t>(colours_[at] << 8 | colours_[at + 1]);
}

void SaturnVdp2::write_colour(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  const std::size_t at = colour_place(offset);
  const auto store = [&](std::size_t place) {
    if ((mask & 0xFF00) != 0)
      colours_[place] = static_cast<std::uint8_t>(value >> 8);
    if ((mask & 0x00FF) != 0)
      colours_[place + 1] = static_cast<std::uint8_t>(value);
    if (colour_mode() < 2)
      ready_colours_[place / 2] = widened(static_cast<std::uint16_t>(colours_[place] << 8 | colours_[place + 1]));
  };
  store(at);
  if (colour_mode() == 0) // a thousand colours, twice
    store(at ^ 0x800);
  if (colour_mode() >= 2) {
    const std::uint32_t low = offset & (kColours - 4);
    ready_colours_[low / 4] = ready_colours_[low / 4 + 0x400] =
        static_cast<std::uint32_t>(read_colour(low)) << 16 | read_colour(low + 2);
  }
}

void SaturnVdp2::make_colours() {
  colours_stale_ = false;
  for (std::uint32_t at = 0; at < ready_colours_.size(); ++at) {
    if (colour_mode() < 2) {
      ready_colours_[at] = widened(static_cast<std::uint16_t>(colours_[at * 2] << 8 | colours_[at * 2 + 1]));
    } else {
      const std::uint32_t place = at * 4 & (kColours - 4);
      ready_colours_[at] = static_cast<std::uint32_t>(read_colour(place)) << 16 | read_colour(place + 2);
    }
  }
}

// ---- the registers ----

std::uint16_t SaturnVdp2::read(std::uint32_t offset, std::int64_t now) {
  offset &= 0x1FE;
  switch (offset) {
  case 0x02: // looking at it notes where the beam is
    if (!bit(0x02, 9)) {
      const LineParts& parts = kLineParts[mode_ & 7];
      const auto left = static_cast<int>((next_ - now) / ((mode_ & 2) != 0 ? 2 : 4));
      const int until = part_ == Part::Picture       ? parts.picture
                        : part_ == Part::RightBorder ? parts.picture + parts.right
                                                     : parts.picture + parts.right + parts.left;
      const int dot = std::max(until - left, 0);
      beam_x_ = static_cast<std::uint16_t>((mode_ & 2) != 0 ? dot & 0x3FF : dot * 2 & 0x3FE);
      beam_y_ = static_cast<std::uint16_t>((line_ << (double_density() ? 1 : 0)) + line_skip_);
      if (double_density() && !odd_)
        beam_y_ |= 1;
    }
    return reg(0x02);
  case 0x04: {
    const bool odd = odd_ != interlaced(), blank = vblank_ || !bit(0x00, 15);
    return static_cast<std::uint16_t>((std::exchange(latched_, false) ? 0x200 : 0) | (blank ? 8 : 0) |
                                      (hblank_ ? 4 : 0) | (odd ? 2 : 0) | (pal_ ? 1 : 0));
  }
  case 0x08:
    return beam_x_;
  case 0x0A:
    return beam_y_;
  default:
    return offset < 0x120 ? reg(offset) : std::uint16_t{0};
  }
}

void SaturnVdp2::write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  offset &= 0x1FE;
  if (offset >= 0x120 || offset == 0x04 || offset == 0x08 || offset == 0x0A || offset == 0x0C)
    return;
  std::uint16_t& place = registers_[offset / 2];
  const std::uint16_t before = place;
  place = static_cast<std::uint16_t>((place & ~mask) | (value & mask));
  switch (offset) {
  case 0x00:
    place &= 0x81F7;
    shown_ = shown_ && (place & 0x8000) != 0;
    break;
  case 0x02:
    place &= 0x0303;
    break;
  case 0x06:
    place &= 0x8000;
    break;
  default:
    break;
  }
  if (place == before)
    return;
  if (offset <= 0x2A || offset == 0x98 || offset == 0x9A)
    accesses_stale_ = true;
  if (offset == 0x0E && ((place ^ before) & 0x3000) != 0)
    colours_stale_ = true;
}

void SaturnVdp2::latch(unsigned x, unsigned y) {
  if (!bit(0x02, 9))
    return;
  latched_ = x < static_cast<unsigned>(dots_) && y < static_cast<unsigned>(lines_);
  const bool narrow = (mode_ & 2) == 0;
  beam_x_ = latched_ ? static_cast<std::uint16_t>((x + 32) * (narrow ? 2 : 1) & 0x3FF) : (narrow ? 0x1FE : 0xFF);
  beam_y_ = latched_ ? static_cast<std::uint16_t>(y) : std::uint16_t{0x1FF};
}

// ---- the beam ----

SaturnVdp1::Screen SaturnVdp2::screen() const {
  return {.wide = (mode_ & 1) != 0, .double_density = double_density(), .lines = static_cast<unsigned>(lines_)};
}

void SaturnVdp2::step() {
  const std::int64_t now = next_;
  const LineParts& parts = kLineParts[mode_ & 7];
  const int clocks = (mode_ & 2) != 0 ? 2 : 4;
  switch (part_) {
  case Part::Picture: // the picture's end in this line
    part_ = Part::RightBorder;
    next_ += parts.right * clocks;
    hblank_ = true;
    console_.hblank(vblank_, now);
    if (line_ == phase_end(mode_, pal_, second_field_, 0)) {
      sprites_.begin_blank();
      odd_ = !interlaced() || !odd_;
      second_field_ = interlaced() && odd_;
    }
    break;
  case Part::RightBorder: {
    part_ = Part::LeftBorder;
    next_ += parts.left * clocks;
    if (phase_ == Phase::LastLine) {
      const int blank = phase_end(mode_, pal_, second_field_, 4) - phase_end(mode_, pal_, second_field_, 0);
      constexpr int kLost = 113; // of each line for clearing the VDP1's picture
      const int whole = (mode_ & 4) != 0 ? ((mode_ & 1) != 0 ? 848 : 852) : (mode_ & 1) != 0 ? 1820 : 1708;
      sprites_.end_blank(screen(), static_cast<unsigned>(blank * (whole - kLost)));
    }
    hblank_ = false;
    next_line();
    break;
  }
  case Part::LeftBorder: // the next line's picture begins
    part_ = Part::Picture;
    next_ += parts.picture * clocks;
    if (phase_ == Phase::Picture) {
      if (line_ == phase_end(mode_, pal_, second_field_, 0) - 16)
        console_.before_vblank(now);
      y_ = line_;
      draw_line();
    }
    break;
  }
}

void SaturnVdp2::next_line() {
  ++line_;
  while (line_ >= phase_end(mode_, pal_, second_field_, static_cast<unsigned>(phase_))) {
    if (phase_ == Phase::LastLine) {
      line_ = 0;
      phase_ = Phase::Picture;
    } else {
      phase_ = static_cast<Phase>(static_cast<unsigned>(phase_) + 1);
    }
    begin_phase();
  }
}

void SaturnVdp2::begin_phase() {
  const std::int64_t now = next_;
  switch (phase_) {
  case Phase::Picture:
    line_skip_ = 0;
    break;
  case Phase::BottomBorder:
    vblank_ = true;
    console_.vblank(true, now);
    break;
  case Phase::Blank:
    ++finished_;
    sprites_.end_picture(screen());
    break;
  case Phase::Skip: { // the counter jumps so that it ends with all bits set
    const int lines = (mode_ & 4) != 0 ? ((mode_ & 1) != 0 ? 562 : 525) : pal_ ? 313 : 263;
    const int field = interlaced() && !odd_ ? 1 : 0;
    line_skip_ = static_cast<std::uint16_t>((mode_ & 4) != 0 ? (0x400 - lines) / 2 - field : 0x200 - lines + field);
    break;
  }
  case Phase::TopBorder:
    set_mode();
    shown_ = bit(0x00, 15);
    back_border_ = bit(0x00, 8);
    break;
  case Phase::LastLine:
    begin_picture();
    vblank_ = false;
    console_.vblank(false, now);
    break;
  }
}

void SaturnVdp2::set_mode() {
  mode_ = static_cast<std::uint8_t>(reg(0x00) & 0x37);
  constexpr std::array<int, 4> kDots{320, 352, 640, 704}, kLines{224, 240, 256, 256};
  const int dots = kDots[mode_ & 3];
  const bool monitor = (mode_ & 4) != 0;
  const int lines = monitor ? 480 : kLines[mode_ >> 4 & (pal_ ? 3 : 1)] * (interlaced() ? 2 : 1);
  if (dots != dots_ || lines != lines_)
    std::fill(pixels_.begin(), pixels_.end(), 0xFF000000U);
  dots_ = dots;
  lines_ = lines;
}

void SaturnVdp2::begin_picture() {
  const bool lower = double_density() && odd_;
  for (unsigned plane = 0; plane < 4; ++plane) {
    Scrolled& scrolled = scrolled_[plane];
    scrolled.x = 0;
    scrolled.y = !lower ? 0 : plane < 2 ? bits(0x7C + plane * 16, 0, 3) << 8 | bits(0x7E + plane * 16, 8, 8) : 0x100;
    scrolled.mosaic_line = 0;
    if (plane < 2)
      scrolled.table = table_address(0xA0 + plane * 4) & ~3U;
  }
}

void SaturnVdp2::sync_state(emu::StateArchive& archive) {
  archive.section("VDP2", 1, [this, &archive] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("next", next_);
    archive.sync("part", part_);
    archive.sync("phase", phase_);
    archive.sync("line", line_);
    archive.sync("odd", odd_);
    archive.sync("second field", second_field_);
    archive.sync("hblank", hblank_);
    archive.sync("vblank", vblank_);
    archive.sync("latched", latched_);
    archive.sync("shown", shown_);
    archive.sync("back border", back_border_);
    archive.sync("mode", mode_);
    archive.sync("beam x", beam_x_);
    archive.sync("beam y", beam_y_);
    archive.sync("line skip", line_skip_);
    archive.sync("dots", dots_);
    archive.sync("lines", lines_);
    archive.sync("finished", finished_);
    for (Scrolled& scrolled : scrolled_) {
      archive.sync("scrolled x", scrolled.x);
      archive.sync("scrolled y", scrolled.y);
      archive.sync("scrolled step", scrolled.step);
      archive.sync("scrolled table", scrolled.table);
      archive.sync("cell scroll", scrolled.cell_scroll);
      archive.sync("mosaic line", scrolled.mosaic_line);
    }
    for (Turned& turned : turned_) {
      archive.sync("turned x", turned.x);
      archive.sync("turned y", turned.y);
      archive.sync("coefficient", turned.coefficient);
    }
    for (Fetch& fetch : fetches_) {
      archive.sync("current pattern", fetch.current);
      archive.sync("next pattern", fetch.next);
    }
    if (lines_ > 256) // half of the next picture is this one's other field
      archive.sync_array("pixels", std::span(pixels_));
    if (archive.is_reading()) {
      dots_ = std::clamp(dots_, 0, kMostDots);
      lines_ = std::clamp(lines_, 0, kMostLines);
      if (part_ > Part::LeftBorder || phase_ > Phase::LastLine || line_ < 0)
        throw emu::StateError("The VDP2's beam is nowhere in this state.");
      for (Fetch& fetch : fetches_)
        fetch.index = fetch.cell = fetch.address = kNothing;
      colours_stale_ = accesses_stale_ = true;
    }
  });
}

} // namespace vitrine::devices
