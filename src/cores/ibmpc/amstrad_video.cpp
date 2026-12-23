// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME src/mame/amstrad/ams40041.cpp (github.com/mamedev/mame): the registers, how the four planes share
//   the memory with the CGA's modes, and the status register
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/amstrad_video.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::size_t kMemoryBytes = 0x10000;
constexpr std::size_t kFontBytes = 0x800;
constexpr int kCursorBlinkFields = 8;
constexpr int kTextBlinkFields = 16;

// The timing, which is the CGA's as IBM's BIOS sets it. The manual has the sync pulses "fixed in hardware".
constexpr int kLineDots = 912;
constexpr int kShownDots = 640;
constexpr int kHorizontalSync = 720;
constexpr int kHorizontalSyncEnd = 880;
constexpr int kFieldLines = 262;
constexpr int kShownLines = 200;
constexpr int kVerticalSync = 224;
constexpr int kVerticalSyncEnd = 240;
// "Frame flyback time starts at the same time as the bottom border and lasts for 46 horizontal scan periods."
constexpr int kFlybackEnd = kShownLines + 46;

enum Register {
  kColumns = 1,
  kRows = 6,
  kLastRaster = 9,
  kCursorStart = 10,
  kCursorEnd = 11,
  kStartHigh = 12,
  kStartLow = 13,
  kCursorHigh = 14,
  kCursorLow = 15,
  kLightPenHigh = 16,
  kLightPenLow = 17
};

// "The total number of 125nS wait states will range from a minimum of 12 to a maximum of 46", the most once a line. The
// manual doesn't say how that comes about. A turn every sixteen dots, with none for a while in each line, gives both.
constexpr int kLeastWait = 12;
constexpr int kMostWait = 46;
constexpr int kTurnDots = 16;
constexpr int kNoTurnStart = kHorizontalSync;
constexpr int kNoTurnEnd = kNoTurnStart + 3 * kTurnDots;

} // namespace

AmstradVideo::AmstradVideo(std::span<const std::uint8_t> font) : font_(kFontBytes), memory_(kMemoryBytes) {
  std::copy_n(font.begin(), std::min(font.size(), kFontBytes), font_.begin());
  timing_[kColumns] = 80;
  timing_[kRows] = 25;
  timing_[kLastRaster] = 7;
}

void AmstradVideo::reset() {
  mode_ = 0;
  color_ = 0;
  write_planes_ = 15;
  read_plane_ = 0;
  border_ = 0;
  toggle_ = false;
  update_colors();
}

// ---- time ----

void AmstradVideo::run_to(std::int64_t time) {
  now_ = time / kDotTicks;
  while (character_start_ + character_width_ <= now_) {
    draw_to(character_width_);
    next_character();
  }
}

void AmstradVideo::next_character() {
  monitor_.advance(character_width_, {});
  character_start_ += character_width_;
  line_dot_ += character_width_;
  drawn_ = 0;
  if (line_dot_ >= kLineDots) {
    line_dot_ = 0;
    next_line();
  }
  if ((line_dot_ & 15) == 0) {
    const std::uint32_t fields = monitor_.fields();
    monitor_.set_syncs(line_dot_ >= kHorizontalSync && line_dot_ < kHorizontalSyncEnd,
                       line_ >= kVerticalSync && line_ < kVerticalSyncEnd, {});
    blink_ += monitor_.fields() - fields;
    character_width_ = text_80() ? 8 : 16;
  }
  fetch();
}

void AmstradVideo::next_line() {
  ++line_;
  if (line_ == kFieldLines) {
    line_ = 0;
    raster_ = 0;
    row_start_ = static_cast<std::uint16_t>(timing_[kStartHigh] << 8 | timing_[kStartLow]);
  } else if (raster_ == timing_[kLastRaster]) {
    raster_ = 0;
    row_start_ = static_cast<std::uint16_t>(row_start_ + kShownDots / (text_80() ? 8 : 16));
  } else {
    raster_ = (raster_ + 1) & 31;
  }
}

bool AmstradVideo::displaying() const {
  return line_dot_ < kShownDots && line_ < kShownLines && timing_[kColumns] != 0 && timing_[kRows] != 0;
}

bool AmstradVideo::on_cursor() const {
  const int cursor = (timing_[kCursorHigh] << 8 | timing_[kCursorLow]) & 0x1FFF;
  return (address() & 0x1FFF) == cursor && raster_ >= timing_[kCursorStart] && raster_ <= timing_[kCursorEnd];
}

int AmstradVideo::wait(std::int64_t time, std::int64_t clock_ticks) const {
  const std::int64_t dot = (time / kDotTicks - character_start_ + line_dot_) % kLineDots;
  std::int64_t turn = (dot + kTurnDots - 1) / kTurnDots * kTurnDots;
  if (turn >= kNoTurnStart && turn < kNoTurnEnd) {
    turn = kNoTurnEnd;
  }
  return std::min(kMostWait, kLeastWait + static_cast<int>((turn - dot) * kDotTicks / clock_ticks));
}

// ---- the picture ----

void AmstradVideo::fetch() {
  if (!graphics()) {
    const auto place = static_cast<std::size_t>((address() & 0x1FFF) << 1);
    planes_[0] = static_cast<std::uint16_t>(memory_[place] << 8 | memory_[place + 1]);
    return;
  }
  const auto word = static_cast<std::size_t>((raster_ & 1) << 15 | (address() & 0x0FFF) << 3);
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    const std::size_t place = word | (plane ^ 3);
    planes_[plane] = static_cast<std::uint16_t>(memory_[place] << 8 | memory_[place | 4]);
  }
}

// Draws the character on the beam as far as `dot`.
void AmstradVideo::draw_to(int dot) {
  const int from = drawn_;
  drawn_ = std::max(drawn_, dot);
  std::uint8_t* line = monitor_.beam();
  if (dot <= from || line == nullptr) {
    return;
  }
  if (!displaying()) {
    const std::uint8_t edge = planar() ? border_ : static_cast<std::uint8_t>(color_ & 15);
    std::fill(line + from, line + dot, monitor_.blanked() ? std::uint8_t{0} : edge);
  } else if (!enabled()) {
    std::fill(line + from, line + dot, std::uint8_t{0});
  } else if (!graphics()) {
    draw_text(from, dot, line);
  } else if (planar()) {
    // The colour register's low four bits let the planes through.
    for (int x = from; x < dot; ++x) {
      int color = 0;
      for (std::size_t plane = 0; plane < kPlanes; ++plane) {
        color |= (planes_[plane] >> (15 - x) & 1) << plane;
      }
      line[x] = static_cast<std::uint8_t>(color & color_);
    }
  } else {
    for (int x = from; x < dot; ++x) {
      line[x] = palette_[static_cast<std::size_t>(planes_[0] >> (14 - (x & ~1)) & 3)];
    }
  }
}

void AmstradVideo::draw_text(int from, int to, std::uint8_t* line) const {
  const int code = planes_[0] >> 8;
  const int attribute = planes_[0] & 0xFF;
  const bool blinking = (mode_ & 0x20) != 0;
  const auto background = static_cast<std::uint8_t>(attribute >> 4 & (blinking ? 7 : 15));
  const bool hidden = blinking && (attribute & 0x80) != 0 && (blink_ / kTextBlinkFields & 1) != 0;
  const auto foreground = hidden ? background : static_cast<std::uint8_t>(attribute & 15);
  std::uint8_t row = font_[static_cast<std::size_t>(code * 8 + (raster_ & 7))];
  if (on_cursor() && (blink_ / kCursorBlinkFields & 1) == 0) {
    row = 0xFF;
  }
  const int shift = character_width_ == 16 ? 1 : 0;
  for (int x = from; x < to; ++x) {
    line[x] = (row >> (7 - (x >> shift)) & 1) != 0 ? foreground : background;
  }
}

// ---- registers ----

// The timing registers aren't there.
void AmstradVideo::write_timing(std::uint8_t value) {
  switch (timing_index_) {
  case kColumns:
  case kRows:
  case kCursorLow:
  case kStartLow:
    timing_[timing_index_] = value;
    break;
  case kLastRaster:
  case kCursorStart:
  case kCursorEnd:
    timing_[timing_index_] = value & 31;
    break;
  case kStartHigh:
  case kCursorHigh:
    timing_[timing_index_] = value & 0x3F;
    break;
  default:
    break;
  }
}

void AmstradVideo::set_mode(std::uint8_t value) {
  const bool was_planar = planar();
  mode_ = value;
  if (planar() && !was_planar) {
    write_planes_ = 15;
    border_ = 0;
  } else if (!planar()) {
    read_plane_ = 0;
  }
  update_colors();
}

void AmstradVideo::update_colors() {
  constexpr std::array<std::array<std::uint8_t, 4>, 3> kPalettes{{{0, 3, 5, 7}, {0, 2, 4, 6}, {0, 3, 4, 7}}};
  // Green, red and brown, unless bit 5 or else the mode register's bit 2 is set.
  const std::size_t which = (color_ & 0x20) != 0 ? 0 : (mode_ & 0x04) != 0 ? 2 : 1;
  const int bright = (color_ & 0x10) >> 1;
  palette_[0] = color_ & 15;
  for (std::size_t i = 1; i < palette_.size(); ++i) {
    palette_[i] = static_cast<std::uint8_t>(kPalettes[which][i] | bright);
  }
}

std::uint8_t AmstradVideo::peek_port(int port) const {
  if (port < 8) {
    const bool readable = (port & 1) != 0 && timing_index_ >= kCursorHigh && timing_index_ <= kLightPenLow;
    return readable ? timing_[timing_index_] : std::uint8_t{0xFF};
  }
  if (port == 0x0A) {
    const bool flyback = line_ >= kShownLines && line_ < kFlybackEnd;
    return static_cast<std::uint8_t>((toggle_ ? 1 : 0) | (light_pen_latched_ ? 2 : 0) | 4 | (flyback ? 8 : 0));
  }
  return 0xFF;
}

std::uint8_t AmstradVideo::read_port(int port) {
  const std::uint8_t value = peek_port(port);
  if (port == 0x0A) {
    toggle_ = !toggle_; // where the CGA has "display enable", which programs wait on: here it only changes
  }
  return value;
}

void AmstradVideo::write_port(int port, std::uint8_t value) {
  if (port < 8) {
    if ((port & 1) != 0) {
      write_timing(value);
    } else {
      timing_index_ = value & 31;
    }
    return;
  }
  draw_to(static_cast<int>(now_ - character_start_)); // the rest of this character is by the new values
  switch (port) {
  case 0x08:
    set_mode(value);
    break;
  case 0x09:
    color_ = value;
    update_colors();
    break;
  case 0x0B:
    light_pen_latched_ = false;
    break;
  case 0x0C:
    if (!light_pen_latched_) {
      light_pen_latched_ = true;
      timing_[kLightPenHigh] = static_cast<std::uint8_t>(address() >> 8 & 0x3F);
      timing_[kLightPenLow] = static_cast<std::uint8_t>(address());
    }
    break;
  case 0x0D:
    if (planar()) {
      write_planes_ = value & 15;
    }
    break;
  case 0x0E:
    if (planar()) {
      read_plane_ = value & 3;
    }
    break;
  case 0x0F:
    border_ = value & 15;
    break;
  default:
    break;
  }
}

// ---- memory ----

std::uint8_t AmstradVideo::read_memory(std::uint32_t address) const {
  const auto offset = static_cast<std::size_t>(address & (kWindowBytes - 1));
  return graphics() ? memory_[offset << 2 | (read_plane_ ^ 3U)] : memory_[offset];
}

void AmstradVideo::write_memory(std::uint32_t address, std::uint8_t value) {
  const auto offset = static_cast<std::size_t>(address & (kWindowBytes - 1));
  if (!graphics()) {
    memory_[offset] = value;
    return;
  }
  const int planes = planar() ? write_planes_ : 15;
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if ((planes >> plane & 1) != 0) {
      memory_[offset << 2 | (plane ^ 3)] = value;
    }
  }
}

void AmstradVideo::sync_state(emu::StateArchive& archive) {
  archive.section("AmstradVideo", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("timing", std::span(timing_));
    archive.sync("timing_index", timing_index_);
    archive.sync("line_dot", line_dot_);
    archive.sync("line", line_);
    archive.sync("raster", raster_);
    archive.sync("row_start", row_start_);
    archive.sync("mode", mode_);
    archive.sync("color", color_);
    archive.sync("write_planes", write_planes_);
    archive.sync("read_plane", read_plane_);
    archive.sync("border", border_);
    archive.sync("toggle", toggle_);
    archive.sync("light_pen_latched", light_pen_latched_);
    archive.sync("now", now_);
    archive.sync("character_start", character_start_);
    archive.sync("character_width", character_width_);
    archive.sync("drawn", drawn_);
    archive.sync_array("planes", std::span(planes_));
    archive.sync("blink", blink_);
    monitor_.sync_state(archive);
  });
  if (archive.is_reading()) {
    update_colors();
  }
}

} // namespace vitrine::cores::ibmpc
