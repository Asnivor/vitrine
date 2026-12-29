// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/mame/pc/pc_t1t.cpp (github.com/mamedev/mame): the two gate arrays' registers, how the page
//   register splits the memory's address, and the pixel formats
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/jr_video.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::size_t kFontRows = 16;
constexpr std::size_t kFontBytes = 256 * kFontRows;
// The PCjr's character ROM has eight rows to a character; the Tandy's gate array holds a row of all 256 at a time.
constexpr std::size_t kSmallFont = 0x800;

constexpr int kVsyncLines = 3;
constexpr int kCursorBlinkFields = 8;
constexpr int kTextBlinkFields = 16;

// The PCjr's mode control 1.
constexpr int kJrWideBand = 0x01;
constexpr int kJrGraphics = 0x02;
constexpr int kJrMonochrome = 0x04;
constexpr int kJrEnable = 0x08;
constexpr int kJrSixteenColors = 0x10;
// Its mode control 2.
constexpr int kJrBlink = 0x02;
constexpr int kJrTwoColors = 0x08;

// The Tandy's 3D8h, the CGA's own.
constexpr int kWideBand = 0x01;
constexpr int kGraphics = 0x02;
constexpr int kMonochrome = 0x04;
constexpr int kEnable = 0x08;
constexpr int kHighResolution = 0x10;
constexpr int kBlink = 0x20;
// Its gate array's mode control.
constexpr int kFourColors640 = 0x08;
constexpr int kSixteenColors = 0x10;

// The later Tandys' own registers of the CRTC's begin here, and those for tests of the chip at 20h.
constexpr int kOwnCrtcRegisters = 0x10;

} // namespace

JrVideo::JrVideo(Kind kind, Output output, std::span<const std::uint8_t> font, std::span<const std::uint8_t> memory)
    : kind_(kind), monitor_(output), font_(kFontBytes), memory_(memory),
      memory_mask_(static_cast<std::uint32_t>(memory.size()) - 1),
      half_bandwidth_(kind == Kind::kPcjr && memory.size() <= 0x10000),
      crtc_(devices::Crtc6845<JrVideo>::Type::Type2, *this) {
  for (std::size_t code = 0; code < 256; ++code) {
    for (std::size_t row = 0; row < kFontRows; ++row) {
      const std::size_t source = kind == Kind::kPcjr ? (code * 8 + (row & 7)) % kSmallFont : row * 256 + code;
      font_[code * kFontRows + row] = source < font.size() ? font[source] : std::uint8_t{0};
    }
  }
  if (kind == Kind::kTandyE) {
    crtc_.set_eight_bit_rows();
  }
  crtc_.hard_reset();
  reset();
}

void JrVideo::reset() {
  crtc_.reset();
  mode_register_ = 0;
  color_register_ = 0;
  mode_control_1_ = 0;
  mode_control_2_ = 0;
  palette_mask_ = 0x0F;
  border_ = 0;
  index_ = 0;
  data_next_ = false;
  for (std::size_t i = 0; i < palette_.size(); ++i) {
    palette_[i] = static_cast<std::uint8_t>(i);
  }
  page_ = 0;
  extended_page_ = 0;
  extended_mode_ = 0;
  mode_selection_ = 0;
  crtc_index_ = 0;
  apply_mode();
  update_addressing();
}

// ---- time ----

void JrVideo::run_to(std::int64_t time) {
  now_ = time / kDotTicks;
  while (character_start_ + character_width_ <= now_) {
    draw_to(character_width_);
    next_character();
  }
}

std::int64_t JrVideo::next_line() const {
  const int left = std::max(1, crtc_.reg(0) - crtc_.c0() + 1);
  return (character_start_ + static_cast<std::int64_t>(left) * character_width_) * kDotTicks;
}

void JrVideo::next_character() {
  monitor_.advance(character_width_, line_mode());
  character_start_ += character_width_;
  drawn_ = 0;
  crtc_.clock();

  const bool hsync = crtc_.hsync();
  if (hsync && !crtc_hsync_ && crtc_.vsync()) {
    ++vsync_lines_;
  }
  crtc_hsync_ = hsync;
  if (crtc_.vsync() && !crtc_vsync_) {
    vsync_lines_ = 0;
  }
  crtc_vsync_ = crtc_.vsync();
  if ((character_start_ & 15) == 0) {
    update_syncs();
    character_width_ = wide_band_ ? 8 : 16;
  }
  fetch();
}

void JrVideo::update_syncs() {
  const std::uint32_t fields = monitor_.fields();
  monitor_.set_syncs(crtc_hsync_, crtc_vsync_ && vsync_lines_ < kVsyncLines, line_mode());
  blink_ += monitor_.fields() - fields;
}

CompositeDecoder::Mode JrVideo::line_mode() const { return {color_burst_, wide_band_ && format_ == Format::kText}; }

bool JrVideo::blink_phase() const { return (blink_ / kTextBlinkFields & 1) != 0; }

// ---- the picture ----

std::uint32_t JrVideo::fetch_address() const {
  const auto row = static_cast<std::uint32_t>(crtc_.ra());
  const std::uint32_t offset = static_cast<std::uint32_t>(crtc_.vma()) << 1;
  const std::uint32_t base = static_cast<std::uint32_t>(page_ & 7) << 14;
  if (format_ == Format::kSixteenColorWide) {
    return (base & 0x10000) | ((offset << 1) & 0xFFFF);
  }
  if (cga_addressing_) {
    return base | (row & 1) << 13 | (offset & 0x1FFF);
  }
  return (base & base_mask_) | ((row << row_shift_) & row_mask_) | (offset & offset_mask_);
}

void JrVideo::fetch() {
  if (!crtc_.disptmg()) {
    return;
  }
  const std::uint32_t address = fetch_address() & memory_mask_;
  odd_byte_ = memory_[address | 1];
  // With half the bandwidth only one byte of the two can be had in 8 dots, and serves for both.
  even_byte_ = half_bandwidth_ && wide_band_ ? odd_byte_ : memory_[address & ~1U];
  if (format_ == Format::kSixteenColorWide) {
    fetch_wide();
    return;
  }
  decode();
}

// Four bytes to a character, and a dot to each half of one. A character is 8 dots wide in this mode, or the picture is
// of the first half of each.
void JrVideo::fetch_wide() {
  const std::uint32_t address = fetch_address() & memory_mask_ & ~3U;
  for (std::size_t x = 0; x < dots_.size(); ++x) {
    const std::uint8_t pair = memory_[address + (x / 2 & 3)];
    dots_[x] = static_cast<std::uint8_t>((x & 1) == 0 ? pair >> 4 : pair & 15);
  }
}

// Works out which palette register each dot of the character takes.
void JrVideo::decode() {
  if (format_ == Format::kText) {
    decode_text();
    return;
  }
  if (format_ == Format::kSixteenColorWide) {
    return; // done as it was fetched
  }
  const int width = character_width_;
  const int word = even_byte_ << 8 | odd_byte_;
  for (int x = 0; x < width; ++x) {
    int color = 0;
    switch (format_) {
    case Format::kTwoColor: {
      const int bit = x * 16 / width;
      const bool lit = (word >> (15 - bit) & 1) != 0;
      color = kind_ == Kind::kPcjr ? static_cast<int>(lit) : (lit ? color_register_ & 15 : 0);
      break;
    }
    case Format::kFourColor: {
      const int pair = word >> (14 - x * 8 / width * 2) & 3;
      color = kind_ == Kind::kPcjr ? pair : cga_colors_[static_cast<std::size_t>(pair)];
      break;
    }
    case Format::kFourColorWide: {
      const int bit = 7 - x * 8 / width;
      color = (even_byte_ >> bit & 1) | (odd_byte_ >> bit & 1) << 1;
      break;
    }
    default:
      color = word >> (12 - x * 4 / width * 4) & 15;
      break;
    }
    if (blinking_ && kind_ == Kind::kPcjr) {
      // The blinking replaces the palette address's top bit.
      color = (color & 7) | (blink_phase() ? 0 : color & 8);
    }
    dots_[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(color);
  }
}

void JrVideo::decode_text() {
  const auto foreground = static_cast<std::uint8_t>(odd_byte_ & 15);
  const auto background = static_cast<std::uint8_t>(odd_byte_ >> 4 & (blinking_ ? 7 : 15));
  std::uint8_t row = font_[even_byte_ * kFontRows + static_cast<std::size_t>(crtc_.ra() & 15)];
  const bool cursor = crtc_.cudisp();
  if (blinking_ && (odd_byte_ & 0x80) != 0 && !cursor && blink_phase()) {
    row = 0;
  }
  if (cursor && (blink_ / kCursorBlinkFields & 1) == 0) {
    row = 0xFF;
  }
  const int shift = character_width_ == 16 ? 1 : 0;
  for (int x = 0; x < character_width_; ++x) {
    dots_[static_cast<std::size_t>(x)] = (row >> (7 - (x >> shift)) & 1) != 0 ? foreground : background;
  }
}

// Draws the character on the beam as far as `dot`.
void JrVideo::draw_to(int dot) {
  const int from = drawn_;
  drawn_ = std::max(drawn_, dot);
  std::uint8_t* line = monitor_.beam();
  if (dot <= from || line == nullptr) {
    return;
  }
  if (!crtc_.disptmg() || !enabled_) {
    const std::uint8_t color = monitor_.blanked() ? std::uint8_t{0} : border_;
    std::fill(line + from, line + dot, color);
    return;
  }
  for (int x = from; x < dot; ++x) {
    line[x] = palette_[dots_[static_cast<std::size_t>(x)] & palette_mask_];
  }
}

// ---- registers ----

void JrVideo::apply_mode() {
  if (kind_ == Kind::kPcjr) {
    const int mode = mode_control_1_;
    wide_band_ = (mode & kJrWideBand) != 0;
    enabled_ = (mode & kJrEnable) != 0;
    color_burst_ = (mode & kJrMonochrome) == 0;
    blinking_ = (mode_control_2_ & kJrBlink) != 0;
    if ((mode & kJrGraphics) == 0) {
      format_ = Format::kText;
    } else if ((mode & kJrSixteenColors) != 0) {
      format_ = Format::kSixteenColor;
    } else if ((mode_control_2_ & kJrTwoColors) != 0) {
      format_ = Format::kTwoColor;
    } else {
      format_ = wide_band_ ? Format::kFourColorWide : Format::kFourColor;
    }
    return;
  }
  const int mode = mode_register_;
  wide_band_ = (mode & kWideBand) != 0;
  enabled_ = (mode & kEnable) != 0;
  color_burst_ = (mode & kMonochrome) == 0;
  blinking_ = (mode & kBlink) != 0;
  if ((mode & kGraphics) == 0) {
    format_ = Format::kText;
  } else if ((mode & kHighResolution) == 0) {
    format_ = (mode_control_2_ & kSixteenColors) != 0 ? Format::kSixteenColor : Format::kFourColor;
  } else if (kind_ == Kind::kTandyE && (mode_control_2_ & kSixteenColors) != 0) {
    format_ = Format::kSixteenColorWide;
  } else {
    format_ = (mode_control_2_ & kFourColors640) != 0 ? Format::kFourColorWide : Format::kTwoColor;
  }
  // The CGA's own graphics modes take no notice of the page register's address mode.
  cga_addressing_ = format_ == Format::kFourColor || format_ == Format::kTwoColor;
  const int bright = (color_register_ & 0x10) >> 1;
  cga_colors_[0] = color_register_ & 15;
  if ((mode & kMonochrome) != 0) {
    cga_colors_[1] = static_cast<std::uint8_t>(3 | bright);
    cga_colors_[2] = static_cast<std::uint8_t>(4 | bright);
    cga_colors_[3] = static_cast<std::uint8_t>(7 | bright);
  } else {
    const int blue = (color_register_ & 0x20) != 0 ? 1 : 0;
    cga_colors_[1] = static_cast<std::uint8_t>(2 | blue | bright);
    cga_colors_[2] = static_cast<std::uint8_t>(4 | blue | bright);
    cga_colors_[3] = static_cast<std::uint8_t>(6 | blue | bright);
  }
}

bool JrVideo::extended_addressing() const {
  return kind_ >= Kind::kTandyX && ((extended_page_ | extended_mode_) & 1) != 0;
}

// The page register's top bits say how many of the row's bits choose a bank of 8 KB: none for text, one or two for
// graphics of 16 and 32 KB.
void JrVideo::update_addressing() {
  const std::uint32_t mode = page_ >> 6;
  row_shift_ = 13;
  row_mask_ = mode << 13;
  base_mask_ = (7U << 14) & ~row_mask_;
  offset_mask_ = 0x3FFF & ~row_mask_;
  if (kind_ < Kind::kTandyX) {
    return;
  }
  if (extended_addressing()) {
    // Segments of 32 KB, one after the other or a pair of them switched on the row's low bit.
    row_shift_ = 15;
    row_mask_ = (mode & 1) << 15;
    base_mask_ = (6U << 14) & ~row_mask_;
    offset_mask_ = 0x7FFF;
  } else if (mode == 2) {
    row_shift_ = 14;
  }
}

void JrVideo::write_gate_array(std::uint8_t value) {
  if ((index_ & 0x10) != 0) {
    palette_[index_ & 15] = value & 15;
    return;
  }
  switch (index_) {
  case 0:
    if (kind_ == Kind::kPcjr) {
      mode_control_1_ = value & 0x1F;
      apply_mode();
    }
    break;
  case 1:
    palette_mask_ = value & 15;
    break;
  case 2:
    border_ = value & 15;
    break;
  case 3:
    mode_control_2_ = value & 0x1F;
    apply_mode();
    break;
  case 5:
    if (kind_ == Kind::kTandyE) {
      extended_mode_ = value;
      update_addressing();
    }
    break;
  case 8:
    if (kind_ == Kind::kTandyE) {
      mode_selection_ = value;
    }
    break;
  default:
    break; // 4 is the PCjr's reset, which holds the picture's timing only for as long as it is set
  }
}

std::uint8_t JrVideo::read_port(int port) {
  if (port < 8) {
    return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : std::uint8_t{0xFF};
  }
  if (port == 0x0A) {
    data_next_ = false;
    // The two disagree about which way round bit 0 is. Bit 4 is a dot of the picture, for the self-test.
    const bool displaying = crtc_.disptmg();
    const bool first = kind_ == Kind::kPcjr ? displaying : !displaying;
    return static_cast<std::uint8_t>((first ? 0x01 : 0) | (light_pen_latched_ ? 0x02 : 0) | 0x04 |
                                     (crtc_vsync_ ? 0x08 : 0) | (first ? 0x10 : 0));
  }
  if (port == 0x0B) {
    light_pen_latched_ = false;
  }
  return 0xFF;
}

void JrVideo::write_crtc(std::uint8_t value) {
  // Beyond the 6845's own the later Tandys' chip has a few that choose fonts and lock the timing; its BIOS writes the
  // same to them in every mode of a colour monitor.
  if (kind_ != Kind::kTandyE || crtc_index_ < kOwnCrtcRegisters) {
    crtc_.write_data(value);
  }
}

void JrVideo::write_port(int port, std::uint8_t value) {
  if (port < 8) {
    if ((port & 1) != 0) {
      write_crtc(value);
    } else {
      crtc_index_ = value;
      crtc_.write_index(value);
    }
    return;
  }
  draw_to(static_cast<int>(now_ - character_start_)); // the rest of this character has the new colours
  const bool pcjr = kind_ == Kind::kPcjr;
  switch (port) {
  case 0x08:
    if (!pcjr) {
      mode_register_ = value;
      apply_mode();
    }
    break;
  case 0x09:
    if (!pcjr) {
      color_register_ = value & 0x3F;
      apply_mode();
    }
    break;
  case 0x0A:
    if (pcjr && data_next_) {
      write_gate_array(value);
    } else {
      index_ = value & 0x1F;
    }
    data_next_ = !data_next_;
    break;
  case 0x0B:
    light_pen_latched_ = false;
    break;
  case 0x0C:
    if (!light_pen_latched_) {
      light_pen_latched_ = true;
      crtc_.light_pen_strobe();
    }
    break;
  case 0x0D:
    extended_page_ = value;
    update_addressing();
    break;
  case 0x0E:
    if (!pcjr) {
      write_gate_array(value);
    }
    break;
  case 0x0F:
    page_ = value;
    update_addressing();
    break;
  default:
    break;
  }
  decode();
}

void JrVideo::sync_state(emu::StateArchive& archive) {
  archive.section("JrVideo", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync("mode_register", mode_register_);
    archive.sync("color_register", color_register_);
    archive.sync("mode_control_1", mode_control_1_);
    archive.sync("mode_control_2", mode_control_2_);
    archive.sync("palette_mask", palette_mask_);
    archive.sync("border", border_);
    archive.sync("index", index_);
    archive.sync("data_next", data_next_);
    archive.sync_array("palette", std::span(palette_));
    archive.sync("page", page_);
    archive.sync("extended_page", extended_page_);
    archive.sync("light_pen_latched", light_pen_latched_);
    archive.sync("now", now_);
    archive.sync("character_start", character_start_);
    archive.sync("character_width", character_width_);
    archive.sync("drawn", drawn_);
    archive.sync("even_byte", even_byte_);
    archive.sync("odd_byte", odd_byte_);
    archive.sync_array("dots", std::span(dots_));
    archive.sync("vsync_lines", vsync_lines_);
    archive.sync("crtc_hsync", crtc_hsync_);
    archive.sync("crtc_vsync", crtc_vsync_);
    archive.sync("blink", blink_);
    if (kind_ == Kind::kTandyE) {
      archive.sync("extended_mode", extended_mode_);
      archive.sync("mode_selection", mode_selection_);
      archive.sync("crtc_index", crtc_index_);
    }
    monitor_.sync_state(archive);
  });
  if (archive.is_reading()) {
    apply_mode();
    update_addressing();
  }
}

} // namespace vitrine::cores::ibmpc
