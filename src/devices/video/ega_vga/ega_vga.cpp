// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/trs/vis.cpp (vis_vga_device, for the VIS's own modes), copyright-holders
// Carl

#include "devices/video/ega_vga/ega_vga.h"

#include <algorithm>
#include <bit>
#include <span>

#include "common/least.h"

namespace vitrine::devices {
namespace {

// CRT controller registers.
enum Crtc : std::size_t {
  kHorizontalTotal = 0x00,
  kHorizontalEnd = 0x01,
  kVerticalTotal = 0x06,
  kOverflow = 0x07,
  kPresetRow = 0x08,
  kLastRow = 0x09,
  kCursorStart = 0x0A,
  kCursorEnd = 0x0B,
  kStartHigh = 0x0C,
  kStartLow = 0x0D,
  kCursorHigh = 0x0E,
  kCursorLow = 0x0F,
  kRetraceStart = 0x10, // when read on an EGA, the light pen
  kRetraceEnd = 0x11,
  kVerticalEnd = 0x12,
  kOffset = 0x13,
  kUnderline = 0x14,
  kBlankStart = 0x15,
  kMode = 0x17,
  kLineCompare = 0x18,
  // The ET4000's.
  kExtendedStart = 0x33,
  kCompatibility = 0x34,
  kExtendedVertical = 0x35,
  kExtendedHorizontal = 0x3F,
  // The VIS's.
  kTandyMode = 0x30,
};
constexpr std::size_t kVgaCrtcRegisters = 0x19;
constexpr std::size_t kFirstExtended = 0x32;

enum Sequencer : std::size_t { kClocking = 1, kMapMask = 2, kFontSelect = 3, kMemoryMode = 4, kAuxiliary = 7 };
// The VIS's sequencer registers: two windows on the memory in units of 64 bytes, the high byte first.
enum TandySequencer : std::size_t {
  kWindowA = 0x18,
  kWindowB = 0x1C,
  kWindowSelect = 0x1E,
  kLinearBytes = 0x1F,
  kTandyControl = 0x25
};
constexpr std::uint8_t kLinearWindow = 0x40; // in kTandyControl
constexpr std::uint32_t kTandyMemoryMask = 0x3FFFF;

enum Graphics : std::size_t {
  kSetReset = 0,
  kEnableSetReset = 1,
  kCompare = 2,
  kFunction = 3,
  kReadMap = 4,
  kGraphicsMode = 5,
  kMiscellaneous = 6,
  kIgnore = 7,
  kBitMask = 8
};
enum Attribute : std::size_t {
  kAttributeMode = 0x10,
  kOverscan = 0x11,
  kPlaneEnable = 0x12,
  kPanning = 0x13,
  kColorSelect = 0x14
};

// How many fields the cursor and a blinking character stay on, and off.
constexpr std::uint32_t kCursorBlinkFields = 8;
constexpr std::uint32_t kTextBlinkFields = 16;

constexpr int kFewestLines = 100;
constexpr int kScreenWidth = 640; // what every mode fills
constexpr int kScreenHeight = 480;

// The comparators on the VGA's outputs trip at 0.35 V, half of white: 63 is 0.7 V.
constexpr int kSenseLevel = 0x20;

// The planes' bytes as bits 0 to 3 of eight dots, the leftmost in the lowest byte.
constexpr std::array<std::uint64_t, 256> kSpread = [] {
  std::array<std::uint64_t, 256> table{};
  for (std::size_t value = 0; value < table.size(); ++value) {
    for (std::size_t dot = 0; dot < 8; ++dot) {
      if ((value >> (7 - dot) & 1) != 0) {
        table[value] |= std::uint64_t{1} << dot * 8;
      }
    }
  }
  return table;
}();

std::uint32_t scale(int value, int most) { return static_cast<std::uint32_t>((value * 255 + most / 2) / most); }

std::uint32_t rgb(std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
  return 0xFF000000U | red << 16 | green << 8 | blue;
}

} // namespace

EgaVga::EgaVga(const Config& config)
    : kind_(config.kind), monitor_(config.monitor), dot_ticks_(config.dot_ticks), memory_(config.memory),
      group_mask_(config.memory / 4 - 1), drawing_(static_cast<std::size_t>(kMostWidth) * kMostHeight, 0xFF000000U),
      shown_(drawing_) {
  reset(0);
}

void EgaVga::reset(std::int64_t time) {
  misc_ = 0;
  feature_ = 0;
  sequencer_index_ = crtc_index_ = graphics_index_ = attribute_index_ = 0;
  sequencer_.fill(0);
  crtc_.fill(0);
  graphics_.fill(0);
  attribute_.fill(0);
  attribute_data_ = false;
  segment_ = 0;
  key_ = 0;
  unlocked_ = false;
  dac_mask_ = 0xFF;
  dac_read_ = dac_write_ = 0;
  dac_component_ = 0;
  dac_reading_ = false;
  latches_.fill(0);
  more_sequencer_.fill(0);
  dac_type_ = 0;
  dac_mask_reads_ = 0;
  odd_field_ = false;
  frame_line_ = 0;
  yuv_y_ = yuv_u_ = yuv_v_ = 0;
  interrupt_ = false;
  time_ = line_start_ = time;
  column_ = line_ = 0;
  row_scan_ = 0;
  second_scan_ = false;
  row_start_ = counter_ = frame_start_ = 0;
  retrace_ = false;
  last_color_ = 0;
  y_ = -1;
  update_timing();
  update_window();
  update_palette();
}

void EgaVga::clear_memory() { std::ranges::fill(memory_, std::uint8_t{0}); }

emu::VideoView EgaVga::video() const {
  emu::VideoView view;
  view.pixels = shown_.data();
  view.width = width_;
  view.height = height_;
  view.pitch = kMostWidth;
  view.virtual_width = kScreenWidth;
  view.virtual_height = kScreenHeight;
  return view;
}

std::int64_t EgaVga::field_ticks() const { return line_ticks_ * field_lines_; }

// ---- what follows from the registers ----

void EgaVga::update_timing() {
  const auto overflow = [this](int bit) { return (crtc_[kOverflow] >> bit & 1); };
  const auto extended = [this](std::size_t index, int bit) { return et4000() ? crtc_[index] >> bit & 1 : 0; };

  std::size_t clock = misc_ >> 2 & 3;
  if (et4000()) {
    clock |= static_cast<std::size_t>(crtc_[kCompatibility] >> 1 & 1) << 2;
  }
  const int dots = (sequencer_[kClocking] & 0x01) != 0 ? 8 : 9;
  const int repeat = (sequencer_[kClocking] & 0x08) != 0 ? 2 : 1;
  character_dots_ = dots * repeat;
  character_ticks_ = std::max<std::int64_t>(1, dot_ticks_[clock] * character_dots_);
  if (interlaced()) {
    // A television's lines: twice as long.
    if (direct_color() || linear_bytes()) {
      character_dots_ = dots_per_character() * repeat;
    }
    character_ticks_ = std::max<std::int64_t>(1, dot_ticks_[clock] * character_dots_ * 2);
  } else if (linear_bytes() && !direct_color()) {
    character_dots_ = dots; // with the clock halved there are half as many, each twice as long
  }
  constexpr int kFiveCycles = 16; // dots of the undivided clock
  processor_turn_ =
      std::max<std::int64_t>(1, dot_ticks_[clock] * kFiveCycles / ((sequencer_[kClocking] & 0x02) != 0 ? 3 : 1));
  line_characters_ = crtc_[kHorizontalTotal] + (extended(kExtendedHorizontal, 0) << 8) + (vga() ? 5 : 2);
  columns_ = std::min(crtc_[kHorizontalEnd] + 1, line_characters_);
  line_ticks_ = character_ticks_ * line_characters_;

  const bool wide = vga(); // the tenth bits
  field_lines_ = crtc_[kVerticalTotal] + (overflow(0) << 8) + (wide ? overflow(5) << 9 : 0) +
                 (extended(kExtendedVertical, 1) << 10) + 2;
  shown_lines_ = crtc_[kVerticalEnd] + (overflow(1) << 8) + (wide ? overflow(6) << 9 : 0) +
                 (extended(kExtendedVertical, 2) << 10) + 1;
  retrace_line_ = crtc_[kRetraceStart] + (overflow(2) << 8) + (wide ? overflow(7) << 9 : 0) +
                  (extended(kExtendedVertical, 3) << 10);
  blank_line_ = crtc_[kBlankStart] + (overflow(3) << 8) + (wide ? (crtc_[kLastRow] >> 5 & 1) << 9 : 0) +
                (extended(kExtendedVertical, 0) << 10);
  split_line_ = crtc_[kLineCompare] + (overflow(4) << 8) + (wide ? (crtc_[kLastRow] >> 6 & 1) << 9 : 0) +
                (extended(kExtendedVertical, 4) << 10);
  if (tandy() && (more_sequencer_[kTandyControl] & kLinearWindow) != 0) {
    split_line_ |= 0x400;
  }
}

void EgaVga::update_window() {
  constexpr std::array<std::uint32_t, 4> kStarts = {0xA0000, 0xA0000, 0xB0000, 0xB8000};
  constexpr std::array<std::uint32_t, 4> kSizes = {0x20000, 0x10000, 0x8000, 0x8000};
  const std::size_t map = graphics_[kMiscellaneous] >> 2 & 3;
  window_start_ = kStarts[map];
  window_size_ = kSizes[map];
}

void EgaVga::set_color(std::size_t index) {
  if (vga()) {
    colors_[index] = rgb(scale(dac_[index * 3], 63), scale(dac_[index * 3 + 1], 63), scale(dac_[index * 3 + 2], 63));
    return;
  }
  const auto value = static_cast<int>(index & 63);
  // The Enhanced Color Display takes all six lines in its 350-line mode, which the sync pulse's polarity tells it, and
  // otherwise four like the Color Display: intensity on the line for the second green. Both make brown of dark yellow.
  const bool six = monitor_ == EgaMonitor::kEnhanced && (misc_ & 0x80) != 0;
  if (monitor_ == EgaMonitor::kMonochrome) {
    constexpr std::array<std::uint32_t, 4> kLevels = {0xFF000000, 0xFF29CC44, 0xFF145522, 0xFF5CFF7C};
    colors_[index] = kLevels[static_cast<std::size_t>(value >> 3 & 1) | static_cast<std::size_t>(value >> 4 & 1) << 1];
    return;
  }
  const auto level = [value](int primary, int secondary) {
    return scale((value >> primary & 1) * 2 + (value >> secondary & 1), 3);
  };
  if (six) {
    colors_[index] = rgb(level(2, 5), level(1, 4), level(0, 3));
    return;
  }
  const bool brown = (value & 0x17) == 0x06;
  const int bright = value >> 4 & 1;
  const auto line = [value, bright](int bit) { return scale((value >> bit & 1) * 2 + bright, 3); };
  colors_[index] = rgb(line(2), brown ? 0x55 : line(1), line(0));
}

void EgaVga::update_palette() {
  for (std::size_t index = 0; index < colors_.size(); ++index) {
    set_color(index);
  }
  for (std::size_t index = 0; index < palette_.size(); ++index) {
    std::uint8_t value = attribute_[index] & 0x3F;
    if (vga()) {
      const std::uint8_t select = attribute_[kColorSelect];
      if ((attribute_[kAttributeMode] & 0x80) != 0) {
        value = static_cast<std::uint8_t>((value & 0x0F) | (select & 0x03) << 4);
      }
      value |= static_cast<std::uint8_t>((select & 0x0C) << 4);
    }
    palette_[index] = value;
  }
}

// ---- the beam ----

void EgaVga::run_to(std::int64_t time) {
  while (time_ <= time) {
    if (column_ == 0) {
      start_line();
    }
    // What isn't displayed goes by at once.
    if (column_ > columns_ || y_ < 0 || line_ >= shown_lines_) {
      const std::int64_t left = (time - time_) / character_ticks_ + 1;
      const auto characters = static_cast<int>(std::min<std::int64_t>(left, line_characters_ - column_));
      column_ += characters;
      time_ += characters * character_ticks_;
    } else {
      draw_character();
      ++column_;
      time_ += character_ticks_;
    }
    if (column_ >= line_characters_) {
      end_line();
    }
  }
}

void EgaVga::start_field() {
  if (field_lines_ < kFewestLines) {
    return; // the program hasn't set the registers yet, and no monitor would show this
  }
  std::swap(drawing_, shown_);
  width_ = drawn_width_;
  height_ = drawn_height_;
  ++fields_;
  drawn_width_ = std::min(columns_ * character_dots_ + 2 * kSideBorder, kMostWidth);
  drawn_height_ = std::min(shown_lines_ + 2 * kEndBorder, kMostHeight);
  if (interlaced()) {
    // The field before stays between this one's lines.
    drawn_height_ = std::min(shown_lines_ * 2 + 2 * kEndBorder, kMostHeight);
  }
  if (interlaced() && drawn_width_ == width_ && drawn_height_ == height_) {
    std::ranges::copy(shown_, drawing_.begin());
  } else {
    for (int row = 0; row < drawn_height_; ++row) {
      std::fill_n(drawing_.begin() + static_cast<std::ptrdiff_t>(row) * kMostWidth, drawn_width_, 0xFF000000U);
    }
  }
  frame_start_ = static_cast<std::uint32_t>(crtc_[kStartHigh] << 8 | crtc_[kStartLow]);
  if (et4000()) {
    frame_start_ |= static_cast<std::uint32_t>(crtc_[kExtendedStart] & 3) << 16;
  }
}

void EgaVga::start_line() {
  line_start_ = time_;
  const int above = line_ - (field_lines_ - kEndBorder);
  y_ = above >= 0 ? above : line_ + kEndBorder;
  if (interlaced()) {
    y_ = above >= 0 ? above : line_ * 2 + (odd_field_ ? 1 : 0) + kEndBorder;
  }
  const bool blanked = above < 0 && line_ > std::min(blank_line_, shown_lines_ + kEndBorder - 1);
  if (blanked || y_ >= drawn_height_ || (sequencer_[kClocking] & 0x20) != 0) {
    y_ = -1;
  }
  counter_ = row_start_ + (vga() ? crtc_[kPresetRow] >> 5 & 3 : 0);
  const bool split = line_ > split_line_ && (attribute_[kAttributeMode] & 0x20) != 0;
  pan_ = split ? 0 : attribute_[kPanning] & 15;
  if (y_ < 0) {
    return;
  }
  // The border, and what is drawn of the picture goes over it.
  border(0, line_ >= shown_lines_ ? drawn_width_ : kSideBorder);
}

void EgaVga::end_line() {
  column_ = 0;
  if (y_ >= 0 && line_ < shown_lines_) {
    border(kSideBorder + columns_ * character_dots_, drawn_width_);
  }
  last_color_ = attribute_[kOverscan];

  advance_row();
  if (interlaced()) {
    advance_row(); // the other field's
  }
  ++line_;
  if (line_ >= field_lines_) {
    line_ = 0;
    frame_line_ = 0;
    row_start_ = frame_start_;
    row_scan_ = crtc_[kPresetRow] & 0x1F;
    second_scan_ = false;
    odd_field_ = interlaced() && !odd_field_;
    if (odd_field_) {
      advance_row();
    }
  }
  if (retrace_ && (line_ & 15) == (crtc_[kRetraceEnd] & 15)) {
    retrace_ = false;
  }
  if (line_ == retrace_line_) {
    retrace_ = true;
    if ((crtc_[kRetraceEnd] & 0x10) != 0 && (crtc_[kRetraceEnd] & 0x20) == 0) {
      interrupt_ = true;
    }
    start_field();
  }
}

// The row counter and the address go on by a line of the picture.
void EgaVga::advance_row() {
  const int last_row = crtc_[kLastRow] & 0x1F;
  const bool twice = vga() && (crtc_[kLastRow] & 0x80) != 0;
  if (twice && !second_scan_) {
    second_scan_ = true;
  } else {
    second_scan_ = false;
    if (row_scan_ == last_row) {
      row_scan_ = 0;
      const int offset = crtc_[kOffset] + (et4000() ? (crtc_[kExtendedHorizontal] >> 7 & 1) << 8 : 0);
      row_start_ += static_cast<std::uint32_t>(offset) * 2;
    } else {
      row_scan_ = (row_scan_ + 1) & 0x1F;
    }
  }

  if (frame_line_ == split_line_) {
    row_start_ = 0;
    row_scan_ = 0;
    second_scan_ = false;
  }
  ++frame_line_;
}

void EgaVga::border(int from, int to) {
  std::uint32_t* row = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth;
  const std::uint8_t color = attribute_[kOverscan];
  const int first = std::min(from, drawn_width_);
  std::fill(row + first, row + std::clamp(to, first, drawn_width_), colors_[vga() ? color & dac_mask_ : color & 0x3F]);
}

void EgaVga::plot(int x, int dots, std::uint8_t color) {
  std::uint32_t* row = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth;
  const std::uint32_t shade = colors_[color & dac_mask_];
  const int end = least(x + dots, kSideBorder + columns_ * character_dots_, drawn_width_);
  for (int at = std::max(x, kSideBorder); at < end; ++at) {
    row[at] = shade;
  }
}

// The ET4000's own modes of 256 colours, with a byte for each dot of its clock.
bool EgaVga::eight_bytes() const {
  return et4000() && (graphics_[kGraphicsMode] & 0x40) != 0 && (attribute_[kAttributeMode] & 0x40) == 0;
}

std::uint32_t EgaVga::display_address(std::uint32_t counter) const {
  const std::uint8_t mode = crtc_[kMode];
  std::uint32_t address = counter;
  if (vga() && (crtc_[kUnderline] & 0x40) != 0) {
    // The ET4000 has its bytes one after another, so a counter's step of one is a group of four there already.
    address = et4000() ? counter : counter << 2 | (counter >> 14 & 3);
  } else if ((mode & 0x40) == 0) {
    address = counter << 1 | (counter >> ((mode & 0x20) != 0 ? 15 : 13) & 1);
  }
  if ((mode & 0x01) == 0) {
    address = (address & ~0x2000U) | static_cast<std::uint32_t>(row_scan_ & 1) << 13;
  }
  if ((mode & 0x02) == 0) {
    address = (address & ~0x4000U) | static_cast<std::uint32_t>(row_scan_ >> 1 & 1) << 14;
  }
  return address;
}

// One character more than the line has is fetched, for what panning brings in at the right.
void EgaVga::draw_character() {
  const int x = kSideBorder + column_ * character_dots_;
  if ((attribute_index_ & 0x20) == 0) {
    plot(x, character_dots_, attribute_[kOverscan]); // the processor has the palette
    return;
  }
  if (direct_color() || linear_bytes()) {
    fetch_linear(x);
    return;
  }
  if ((graphics_[kMiscellaneous] & 0x01) == 0) {
    fetch_text(counter_, x);
  } else if ((graphics_[kGraphicsMode] & 0x40) != 0 && vga()) {
    fetch_bytes(x);
  } else {
    fetch_graphics(x);
  }
  // The counter's clock can be divided by two or four. The ET4000's own modes ask for both, in its BIOS's tables, and
  // get eight bytes for each character all the same.
  const bool by_four = vga() && (crtc_[kUnderline] & 0x20) != 0;
  const int divider = eight_bytes() ? 1 : by_four ? 4 : (crtc_[kMode] & 0x08) != 0 ? 2 : 1;
  if ((column_ + 1) % divider == 0) {
    ++counter_;
  }
}

void EgaVga::fetch_text(std::uint32_t address, int x) {
  const std::size_t group = (display_address(address) & group_mask_) * 4;
  const std::uint8_t code = memory_[group];
  const std::uint8_t look = memory_[group + 1];

  const std::uint8_t select = sequencer_[kFontSelect];
  const bool second = (look & 0x08) != 0;
  std::size_t font = static_cast<std::size_t>(second ? select >> 2 & 3 : select & 3) << 14;
  if (vga()) {
    font |= static_cast<std::size_t>(select >> (second ? 5 : 4) & 1) << 13;
  }
  const std::size_t place = (font + code * std::size_t{32} + static_cast<std::size_t>(row_scan_)) & group_mask_;
  int bits = memory_[place * 4 + 2];

  std::uint8_t ink = look & 0x0F;
  std::uint8_t paper = look >> 4;
  if ((attribute_[kAttributeMode] & 0x08) != 0) {
    paper &= 7;
    if ((look & 0x80) != 0 && (fields_ / kTextBlinkFields & 1) != 0) {
      ink = paper;
    }
  }
  if ((crtc_[kUnderline] & 0x1F) == row_scan_ && (look & 0x77) == 0x01) {
    bits = 0xFF;
  }

  // The cursor's last line is one before its end on the EGA.
  const auto cursor = static_cast<std::uint32_t>(crtc_[kCursorHigh] << 8 | crtc_[kCursorLow]) +
                      (et4000() ? static_cast<std::uint32_t>(crtc_[kExtendedStart] >> 2 & 3) << 16 : 0) +
                      static_cast<std::uint32_t>(crtc_[kCursorEnd] >> 5 & 3);
  if (address == cursor && (fields_ / kCursorBlinkFields & 1) == 0 && !(vga() && (crtc_[kCursorStart] & 0x20) != 0)) {
    const int first = crtc_[kCursorStart] & 0x1F;
    const int last = crtc_[kCursorEnd] & 0x1F;
    const bool inside = vga()          ? row_scan_ >= first && row_scan_ <= last
                        : first < last ? row_scan_ >= first && row_scan_ < last
                                       : row_scan_ >= first || row_scan_ < last;
    if (inside) {
      bits = 0xFF;
    }
  }

  const int dots = (sequencer_[kClocking] & 0x01) != 0 ? 8 : 9;
  // The ninth dot repeats the eighth for the line-drawing characters.
  const bool joined = (attribute_[kAttributeMode] & 0x04) != 0 && (code & 0xE0) == 0xC0;
  bits = bits << 1 | (joined || bits == 0xFF ? bits & 1 : 0);
  // With nine dots, a panning value of 8 means none, and 0 is one to the left.
  const int pan = dots == 9 ? (pan_ >= 8 ? 0 : pan_ + 1) : pan_ & 7;
  const int repeat = character_dots_ / dots;
  const std::uint8_t mask = attribute_[kPlaneEnable] & 15;
  const std::uint8_t on = palette_[ink & mask];
  const std::uint8_t off = palette_[paper & mask];
  if (pan == 0 && repeat == 1 && column_ < columns_ && x + dots <= drawn_width_) {
    const std::array<std::uint32_t, 2> shades{colors_[off & dac_mask_], colors_[on & dac_mask_]};
    std::uint32_t* out = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth + x;
    for (int dot = 0; dot < dots; ++dot) {
      out[dot] = shades[static_cast<std::size_t>(bits >> (8 - dot) & 1)];
    }
    last_color_ = (bits >> (9 - dots) & 1) != 0 ? on : off;
    return;
  }
  for (int dot = 0; dot < dots; ++dot) {
    last_color_ = (bits >> (8 - dot) & 1) != 0 ? on : off;
    plot(x + (dot - pan) * repeat, repeat, last_color_);
  }
}

void EgaVga::fetch_graphics(int x) {
  const std::uint8_t* bytes = &memory_[(display_address(counter_) & group_mask_) * 4];
  std::array<std::uint8_t, 8> dots{};
  if ((graphics_[kGraphicsMode] & 0x20) != 0) {
    // The CGA's four colours: two bits of a byte are a dot's.
    for (std::size_t dot = 0; dot < 8; ++dot) {
      const std::size_t plane = dot >> 2;
      const std::size_t shift = 6 - (dot & 3) * 2;
      dots[dot] = static_cast<std::uint8_t>((bytes[plane] >> shift & 3) | (bytes[plane + 2] >> shift & 3) << 2);
    }
  } else {
    const std::uint64_t spread =
        kSpread[bytes[0]] | kSpread[bytes[1]] << 1 | kSpread[bytes[2]] << 2 | kSpread[bytes[3]] << 3;
    dots = std::bit_cast<std::array<std::uint8_t, 8>>(spread);
  }
  const int repeat = (sequencer_[kClocking] & 0x08) != 0 ? 2 : 1;
  const int pan = pan_ & 7;
  const std::uint8_t mask = attribute_[kPlaneEnable] & 15;
  // With blinking on, the eight upper colours take turns with the lower.
  const bool swapped = (attribute_[kAttributeMode] & 0x08) != 0 && (fields_ / kTextBlinkFields & 1) != 0;
  if (pan == 0 && repeat == 1 && column_ < columns_ && x + 8 <= drawn_width_) {
    std::uint32_t* out = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth + x;
    for (std::size_t dot = 0; dot < 8; ++dot) {
      const std::uint8_t value = dots[dot] & mask;
      out[dot] = colors_[palette_[swapped ? value & 7 : value] & dac_mask_];
    }
    last_color_ = palette_[dots[7] & mask];
    return;
  }
  for (int dot = 0; dot < 8; ++dot) {
    const std::uint8_t value = dots[static_cast<std::size_t>(dot)] & mask;
    last_color_ = palette_[swapped ? value & 7 : value];
    plot(x + (dot - pan) * repeat, repeat, last_color_);
  }
}

// 256 colours: a byte is one dot, of two of the dot clock's. The ET4000's own modes have one of each, and take eight
// bytes for a character.
void EgaVga::fetch_bytes(int x) {
  const bool fine = eight_bytes();
  const int width = fine ? 1 : 2;
  const int groups = fine ? 2 : 1;
  const int pan = fine ? pan_ & 7 : (pan_ & 7) >> 1;
  const int repeat = ((sequencer_[kClocking] & 0x08) != 0 ? 2 : 1) * width;
  for (int part = 0; part < groups; ++part) {
    if (part != 0) {
      ++counter_;
    }
    const std::uint8_t* bytes = &memory_[(display_address(counter_) & group_mask_) * 4];
    if (pan == 0 && repeat == 2 && column_ < columns_ && x + 8 <= drawn_width_) {
      std::uint32_t* out = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth + x;
      for (std::size_t dot = 0; dot < 8; ++dot) {
        out[dot] = colors_[bytes[dot / 2] & dac_mask_];
      }
      last_color_ = bytes[3];
      continue;
    }
    for (int dot = 0; dot < 4; ++dot) {
      last_color_ = bytes[dot];
      plot(x + (part * 4 + dot - pan) * repeat, repeat, last_color_);
    }
  }
}

// ---- the VIS's own modes ----

bool EgaVga::interlaced() const { return tandy() && (crtc_[kTandyMode] & 0x10) != 0; }

// 256 colours from bytes one after another.
bool EgaVga::linear_bytes() const { return tandy() && (more_sequencer_[kLinearBytes] & 0x10) != 0; }

int EgaVga::dots_per_character() const {
  const bool halved = interlaced() ? (more_sequencer_[kTandyControl] & 0x20) == 0 : (crtc_[kTandyMode] & 0x80) != 0;
  const bool slow = linear_bytes() && !direct_color() && (sequencer_[kClocking] & 0x08) != 0;
  return halved || slow ? 4 : 8;
}

std::uint32_t EgaVga::linear_place(std::uint32_t address, bool writing) const {
  const bool first = writing || (more_sequencer_[kWindowSelect] & 0x0F) == 3;
  const std::size_t window = first ? kWindowA : kWindowB;
  const auto start = static_cast<std::uint32_t>(more_sequencer_[window] << 8 | more_sequencer_[window + 1]);
  constexpr std::uint32_t kUnit = 64;
  return (address - 0xA0000 + start * kUnit) & kTandyMemoryMask;
}

void EgaVga::put(int x, int dots, std::uint32_t shade) {
  std::uint32_t* row = drawing_.data() + static_cast<std::ptrdiff_t>(y_) * kMostWidth;
  const int end = least(x + dots, kSideBorder + columns_ * character_dots_, drawn_width_);
  for (int at = std::max(x, kSideBorder); at < end; ++at) {
    row[at] = shade;
  }
}

// Four bytes are four dots: a step of the brightness each, by a table, and a step of each colour difference for all.
// In Tandy's other form they are two dots' brightness and the pair's differences as they are.
std::array<std::uint32_t, 4> EgaVga::decode_yuv(const std::array<std::uint8_t, 4>& bytes, bool first) {
  const auto color = [](int y, int u, int v) {
    // In 1024ths: 1.371, 0.337, 0.698 and 1.733.
    const auto level = [](int value) { return static_cast<std::uint32_t>(std::clamp(value, 0, 255)); };
    u -= 128;
    v -= 128;
    return rgb(level(y + v * 1404 / 1024), level(y - u * 345 / 1024 - v * 715 / 1024), level(y + u * 1775 / 1024));
  };
  std::array<std::uint32_t, 4> dots{};
  if ((dac_type_ & 7) == 3) {
    const std::uint8_t u = bytes[1];
    const std::uint8_t v = bytes[3];
    const std::uint32_t left = color(bytes[0], first ? u : (yuv_u_ + u) / 2, first ? v : (yuv_v_ + v) / 2);
    const std::uint32_t right = color(bytes[2], u, v);
    yuv_u_ = u;
    yuv_v_ = v;
    return {left, left, right, right};
  }
  constexpr std::array<std::uint8_t, 32> kSteps = {0,   1,   2,   3,   4,   5,   6,   9,   12,  17,  22,
                                                   29,  38,  50,  66,  91,  128, 165, 190, 206, 218, 227,
                                                   234, 239, 244, 247, 250, 251, 252, 253, 254, 255};
  const auto step = [&](int index) { return kSteps[static_cast<std::size_t>(index & 31)]; };
  std::array<std::uint8_t, 4> y{};
  std::uint8_t u = 0;
  std::uint8_t v = 0;
  if (first) {
    y[0] = static_cast<std::uint8_t>((bytes[0] & 0x1F) << 3);
    yuv_u_ = u = static_cast<std::uint8_t>((bytes[0] >> 2 & 0x18) | (bytes[1] & 0xE0));
    yuv_v_ = v = static_cast<std::uint8_t>((bytes[2] >> 2 & 0x18) | (bytes[3] & 0xE0));
  } else {
    y[0] = static_cast<std::uint8_t>(step(bytes[0]) + yuv_y_);
    u = static_cast<std::uint8_t>(step((bytes[0] >> 5 & 3) | (bytes[1] >> 3 & 0x1C)) + yuv_u_);
    v = static_cast<std::uint8_t>(step((bytes[2] >> 5 & 3) | (bytes[3] >> 3 & 0x1C)) + yuv_v_);
  }
  for (std::size_t dot = 1; dot < 4; ++dot) {
    y[dot] = static_cast<std::uint8_t>(step(bytes[dot]) + y[dot - 1]);
  }
  // Two bits say at which dot the colour changes; that one is halfway.
  const std::size_t change = (bytes[0] >> 7) | (bytes[2] >> 6 & 2);
  for (std::size_t dot = 0; dot < 4; ++dot) {
    const int dot_u = dot < change ? yuv_u_ : dot == change ? (yuv_u_ + u) / 2 : u;
    const int dot_v = dot < change ? yuv_v_ : dot == change ? (yuv_v_ + v) / 2 : v;
    dots[dot] = color(y[dot], dot_u, dot_v);
  }
  yuv_y_ = y[3];
  yuv_u_ = u;
  yuv_v_ = v;
  return dots;
}

// The bytes of a row are one after another: one, two or three for a dot, or four dots of YUV in four.
void EgaVga::fetch_linear(int x) {
  const int dots = dots_per_character();
  const int width = std::max(1, character_dots_ / dots);
  const int type = dac_type_ & 7;
  const bool yuv = direct_color() && (dac_type_ & 0x40) != 0 && (type == 3 || type == 4);
  const int bytes = !direct_color() || yuv ? 1 : (dac_type_ & 0x40) != 0 && type == 5 ? 3 : 2;
  const std::uint32_t start = row_start_ * 4 + static_cast<std::uint32_t>(column_ * dots * bytes);
  const auto byte = [&](int offset) {
    return memory_[(start + static_cast<std::uint32_t>(offset)) & kTandyMemoryMask & (memory_.size() - 1)];
  };
  if (yuv) {
    for (int dot = 0; dot < dots; dot += 4) {
      const auto shades =
          decode_yuv({byte(dot), byte(dot + 1), byte(dot + 2), byte(dot + 3)}, column_ == 0 && dot == 0);
      for (int part = 0; part < 4; ++part) {
        put(x + (dot + part) * width, width, shades[static_cast<std::size_t>(part)]);
      }
    }
    return;
  }
  for (int dot = 0; dot < dots; ++dot) {
    const int at = dot * bytes;
    std::uint32_t shade = 0xFF000000;
    if (bytes == 1) {
      last_color_ = byte(at);
      shade = colors_[last_color_ & dac_mask_];
    } else if (bytes == 3) {
      shade = rgb(byte(at + 2), byte(at + 1), byte(at));
    } else {
      const int value = byte(at) | byte(at + 1) << 8;
      const bool sixteen = (dac_type_ & 0x40) != 0;
      shade = sixteen ? rgb(scale(value >> 11 & 31, 31), scale(value >> 5 & 63, 63), scale(value & 31, 31))
                      : rgb(scale(value >> 10 & 31, 31), scale(value >> 5 & 31, 31), scale(value & 31, 31));
      if (sixteen && type == 6) {
        shade = 0xFF000000; // the converter is off
      }
    }
    put(x + dot * width, width, shade);
  }
}

// ---- memory ----

EgaVga::Place EgaVga::place(std::uint32_t address, bool writing) const {
  std::uint32_t offset = address - window_start_;
  if (vga() && (sequencer_[kMemoryMode] & 0x08) != 0) {
    const unsigned plane = 1U << (offset & 3);
    if (et4000()) {
      offset = (offset | static_cast<std::uint32_t>(writing ? segment_ & 15 : segment_ >> 4) << 16) >> 2;
    } else {
      offset &= ~3U;
    }
    return {(offset & group_mask_) * 4, plane};
  }
  if (et4000()) {
    offset |= static_cast<std::uint32_t>(writing ? segment_ & 15 : segment_ >> 4) << 16;
  }
  const bool alternate = writing ? (sequencer_[kMemoryMode] & 0x04) == 0 : (graphics_[kGraphicsMode] & 0x10) != 0;
  unsigned planes = 15;
  if (alternate) {
    planes = (offset & 1) != 0 ? 0b1010 : 0b0101;
  }
  if ((graphics_[kMiscellaneous] & 0x02) != 0) {
    // The lowest address line comes from the page bit, or the seventeenth where the window has one.
    const std::uint32_t low = window_size_ == 0x20000 ? offset >> 16 & 1 : (misc_ & 0x20) != 0 ? 0 : 1;
    offset = (offset & ~1U) | low;
  }
  if (!et4000()) {
    offset &= 0xFFFF;
  }
  return {(offset & group_mask_) * 4, planes};
}

std::uint8_t EgaVga::read_memory(std::uint32_t address) {
  if (tandy() && (more_sequencer_[kTandyControl] & kLinearWindow) != 0) {
    return peek_memory(address);
  }
  const Place at = place(address, false);
  for (std::size_t plane = 0; plane < 4; ++plane) {
    latches_[plane] = memory_[at.offset + plane];
  }
  return peek_memory(address);
}

std::uint8_t EgaVga::peek_memory(std::uint32_t address) const {
  if (tandy() && (more_sequencer_[kTandyControl] & kLinearWindow) != 0) {
    return memory_[linear_place(address, false) & (memory_.size() - 1)];
  }
  const Place at = place(address, false);
  if ((graphics_[kGraphicsMode] & 0x08) != 0) {
    // Which dots have the colour asked for, in the planes that count.
    unsigned different = 0;
    for (std::size_t plane = 0; plane < 4; ++plane) {
      if ((graphics_[kIgnore] >> plane & 1) != 0) {
        const unsigned wanted = (graphics_[kCompare] >> plane & 1) != 0 ? 0xFF : 0;
        different |= memory_[at.offset + plane] ^ wanted;
      }
    }
    return static_cast<std::uint8_t>(~different);
  }
  std::size_t plane = graphics_[kReadMap] & 3;
  if (at.planes != 15) {
    // An address of its own picks the plane, or one of the two that the map select leaves.
    plane = std::has_single_bit(at.planes) ? static_cast<std::size_t>(std::countr_zero(at.planes))
                                           : (plane & 2) | (at.planes == 0b1010 ? 1 : 0);
  }
  return memory_[at.offset + plane];
}

std::uint8_t EgaVga::combine(std::uint8_t value, int plane) const {
  const std::uint8_t latch = latches_[static_cast<std::size_t>(plane)];
  switch (graphics_[kFunction] >> 3 & 3) {
  case 1:
    return value & latch;
  case 2:
    return value | latch;
  case 3:
    return value ^ latch;
  default:
    return value;
  }
}

void EgaVga::write_memory(std::uint32_t address, std::uint8_t value) {
  if (tandy() && (more_sequencer_[kTandyControl] & kLinearWindow) != 0) {
    memory_[linear_place(address, true) & (memory_.size() - 1)] = value;
    return;
  }
  const Place at = place(address, true);
  const unsigned planes = at.planes & sequencer_[kMapMask];
  const int mode = graphics_[kGraphicsMode] & 3; // the EGA has no 3
  const int turned = std::rotr(value, graphics_[kFunction] & 7);
  for (int plane = 0; plane < 4; ++plane) {
    if ((planes >> plane & 1) == 0) {
      continue;
    }
    std::uint8_t& cell = memory_[at.offset + static_cast<std::size_t>(plane)];
    const std::uint8_t latch = latches_[static_cast<std::size_t>(plane)];
    const std::uint8_t fill = (graphics_[kSetReset] >> plane & 1) != 0 ? 0xFF : 0x00;
    std::uint8_t mask = graphics_[kBitMask];
    std::uint8_t data = 0;
    switch (mode) {
    case 1:
      cell = latch;
      continue;
    case 2:
      data = (value >> plane & 1) != 0 ? 0xFF : 0x00;
      break;
    case 3:
      mask &= static_cast<std::uint8_t>(turned);
      data = fill;
      break;
    default:
      data = (graphics_[kEnableSetReset] >> plane & 1) != 0 ? fill : static_cast<std::uint8_t>(turned);
      break;
    }
    cell = static_cast<std::uint8_t>((combine(data, plane) & mask) | (latch & ~mask));
  }
}

// ---- ports ----

std::uint8_t EgaVga::status() const {
  const bool displaying = line_ < shown_lines_ && column_ < columns_;
  int value = (displaying ? 0 : 0x01) | (retrace_ ? 0x08 : 0);
  // Two of the colour's lines come back, for the self-test.
  constexpr std::array<std::array<int, 2>, 4> kLines = {{{0, 2}, {4, 5}, {1, 3}, {6, 7}}};
  const auto& lines = kLines[attribute_[kPlaneEnable] >> 4 & 3];
  value |= (last_color_ >> lines[0] & 1) << 4 | (last_color_ >> lines[1] & 1) << 5;
  return static_cast<std::uint8_t>(value | (vga() ? 0 : 0x04)); // the EGA's light pen switch isn't pressed
}

// The switches of an EGA, one at a time by the clock select bits; a VGA has comparators on its three outputs.
bool EgaVga::sense() const {
  if (vga()) {
    const std::size_t color = std::size_t{last_color_} * 3;
    return dac_[color] < kSenseLevel && dac_[color + 1] < kSenseLevel && dac_[color + 2] < kSenseLevel;
  }
  // The first adapter of the machine, with an Enhanced Color Display, a Color Display or a Monochrome Display.
  constexpr std::array<int, 3> kSwitches = {0b1001, 0b1000, 0b1011};
  return (kSwitches[static_cast<std::size_t>(monitor_)] & 8 >> (misc_ >> 2 & 3)) != 0;
}

std::uint8_t EgaVga::read_crtc() const {
  const std::size_t index = crtc_index_ & 0x3F;
  if (!vga()) {
    return index >= kStartHigh && index <= kCursorLow ? crtc_[index] : 0;
  }
  if (index < kVgaCrtcRegisters || (et4000() && index >= kFirstExtended) || (tandy() && index == kTandyMode)) {
    return crtc_[index];
  }
  return 0xFF;
}

std::uint8_t EgaVga::read_port(int port) {
  const bool crtc_here = (port & 0x3F0) == ((misc_ & 0x01) != 0 ? 0x3D0 : 0x3B0);
  switch (port) {
  case 0x3B4:
  case 0x3D4:
    return crtc_here && vga() ? crtc_index_ : std::uint8_t{0xFF};
  case 0x3B5:
  case 0x3D5:
    return crtc_here ? read_crtc() : std::uint8_t{0xFF};
  case 0x3BA:
  case 0x3DA:
    if (!crtc_here) {
      return 0xFF;
    }
    attribute_data_ = false;
    return status();
  case 0x3C2:
    return static_cast<std::uint8_t>((interrupt_ ? 0x80 : 0) | (sense() ? 0x10 : 0) | (vga() ? 0 : 0x60));
  default:
    break;
  }
  if (!vga()) {
    return 0xFF; // the rest can only be written
  }
  switch (port) {
  case 0x3C0:
    return attribute_index_;
  case 0x3C1:
    return (attribute_index_ & 31) < attribute_.size() ? attribute_[attribute_index_ & 31] : std::uint8_t{0};
  case 0x3C3:
    return 1;
  case 0x3C4:
    return sequencer_index_;
  case 0x3C5:
    if (tandy() && (sequencer_index_ & 0x3F) >= sequencer_.size()) {
      return more_sequencer_[sequencer_index_ & 0x3F];
    }
    return sequencer_[sequencer_index_ & 7];
  case 0x3C6:
    if (tandy()) {
      constexpr int kKnocks = 4;
      if (dac_mask_reads_ == kKnocks) {
        dac_mask_reads_ = 0;
        return dac_type_;
      }
      ++dac_mask_reads_;
    }
    return dac_mask_;
  case 0x3C7:
    return dac_reading_ ? 3 : 0;
  case 0x3C8:
    return dac_write_;
  case 0x3C9: {
    const std::uint8_t value = dac_[dac_read_ * std::size_t{3} + static_cast<std::size_t>(dac_component_)];
    if (++dac_component_ == 3) {
      dac_component_ = 0;
      ++dac_read_;
    }
    return value;
  }
  case 0x3CA:
    return feature_;
  case 0x3CC:
    return misc_;
  case 0x3CD:
    return et4000() ? segment_ : std::uint8_t{0xFF};
  case 0x3CE:
    return graphics_index_;
  case 0x3CF:
    return graphics_[graphics_index_ & 15];
  default:
    return 0xFF;
  }
}

void EgaVga::write_port(int port, std::uint8_t value) {
  const bool crtc_here = (port & 0x3F0) == ((misc_ & 0x01) != 0 ? 0x3D0 : 0x3B0);
  switch (port) {
  case 0x3B4:
  case 0x3D4:
    if (crtc_here) {
      crtc_index_ = value;
    }
    break;
  case 0x3B5:
  case 0x3D5:
    if (crtc_here) {
      write_crtc(value);
    }
    break;
  case 0x3BA:
  case 0x3DA:
    if (crtc_here) {
      feature_ = value;
    }
    break;
  case 0x3BF: // the way to the ET4000's own registers: 3 here, then A0h to the mode register
    key_ = value;
    break;
  case 0x3B8:
  case 0x3D8:
    if (et4000()) {
      unlocked_ = key_ == 0x03 && value == 0xA0;
    }
    break;
  case 0x3C0:
    write_attribute(value);
    break;
  case 0x3C1: // the EGA's own BIOS writes an index and its value as a word would go
    if (!vga()) {
      write_attribute(value);
    }
    break;
  case 0x3C2:
    misc_ = value;
    update_timing();
    if (!vga()) {
      update_palette(); // the sync pulse's polarity changes what the monitor makes of the colours
    }
    break;
  case 0x3C4:
    sequencer_index_ = value;
    break;
  case 0x3C5:
    if (tandy() && (sequencer_index_ & 0x3F) >= sequencer_.size()) {
      more_sequencer_[sequencer_index_ & 0x3F] = value;
      update_timing();
    } else if ((sequencer_index_ & 7) < 5 || et4000()) {
      sequencer_[sequencer_index_ & 7] = value;
      update_timing();
    }
    break;
  case 0x3C6:
    if (tandy() && dac_mask_reads_ == 4) {
      dac_mask_reads_ = 0;
      if ((value & 0xC7) != 0xC7) { // which programs write to look for another make of converter
        dac_type_ = value;
        update_timing();
      }
      break;
    }
    dac_mask_ = vga() ? value : std::uint8_t{0xFF};
    break;
  case 0x3C7:
    dac_read_ = value;
    dac_component_ = 0;
    dac_reading_ = true;
    break;
  case 0x3C8:
    dac_write_ = value;
    dac_component_ = 0;
    dac_reading_ = false;
    break;
  case 0x3C9:
    if (vga()) {
      write_palette(value);
    }
    break;
  case 0x3CD:
    segment_ = value;
    break;
  case 0x3CE:
    graphics_index_ = value;
    break;
  case 0x3CF:
    graphics_[graphics_index_ & 15] = value;
    update_window();
    break;
  default:
    break;
  }
}

void EgaVga::write_palette(std::uint8_t value) {
  dac_[dac_write_ * std::size_t{3} + static_cast<std::size_t>(dac_component_)] = value & 0x3F;
  if (++dac_component_ == 3) {
    set_color(dac_write_);
    dac_component_ = 0;
    ++dac_write_;
  }
}

void EgaVga::write_crtc(std::uint8_t value) {
  const std::size_t index = crtc_index_ & 0x3F;
  if (index >= kVgaCrtcRegisters && !(tandy() && index == kTandyMode) &&
      !(et4000() && index >= kFirstExtended && (unlocked_ || index == kExtendedStart))) {
    return;
  }
  // A bit protects the horizontal timing and the overflow register, but for the split's bit.
  if (vga() && index <= kOverflow && (crtc_[kRetraceEnd] & 0x80) != 0) {
    if (index == kOverflow) {
      crtc_[kOverflow] = static_cast<std::uint8_t>((crtc_[kOverflow] & ~0x10) | (value & 0x10));
      update_timing();
    }
    return;
  }
  crtc_[index] = value;
  if (index == kRetraceEnd && (value & 0x10) == 0) {
    interrupt_ = false;
  }
  update_timing();
}

void EgaVga::write_attribute(std::uint8_t value) {
  attribute_data_ = !attribute_data_;
  if (attribute_data_) {
    attribute_index_ = value & 0x3F;
    return;
  }
  const std::size_t index = attribute_index_ & 31;
  if (index < (vga() ? attribute_.size() : std::size_t{kColorSelect}) &&
      (index >= 16 || (attribute_index_ & 0x20) == 0)) {
    attribute_[index] = value;
    update_palette();
  }
}

void EgaVga::sync_state(emu::StateArchive& archive) {
  archive.section("EgaVga", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("misc", misc_);
    archive.sync("feature", feature_);
    archive.sync("sequencer_index", sequencer_index_);
    archive.sync("crtc_index", crtc_index_);
    archive.sync("graphics_index", graphics_index_);
    archive.sync("attribute_index", attribute_index_);
    archive.sync_array("sequencer", std::span(sequencer_));
    archive.sync_array("crtc", std::span(crtc_));
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("attribute", std::span(attribute_));
    archive.sync("attribute_data", attribute_data_);
    archive.sync("segment", segment_);
    archive.sync("key", key_);
    archive.sync("unlocked", unlocked_);
    archive.sync_array("dac", std::span(dac_));
    archive.sync("dac_mask", dac_mask_);
    archive.sync("dac_read", dac_read_);
    archive.sync("dac_write", dac_write_);
    archive.sync("dac_component", dac_component_);
    archive.sync("dac_reading", dac_reading_);
    archive.sync_array("latches", std::span(latches_));
    if (tandy()) {
      archive.sync_array("more_sequencer", std::span(more_sequencer_));
      archive.sync("dac_type", dac_type_);
      archive.sync("dac_mask_reads", dac_mask_reads_);
      archive.sync("odd_field", odd_field_);
      archive.sync("yuv_y", yuv_y_);
      archive.sync("yuv_u", yuv_u_);
      archive.sync("yuv_v", yuv_v_);
      archive.sync("frame_line", frame_line_);
    }
    archive.sync("interrupt", interrupt_);
    archive.sync("time", time_);
    archive.sync("line_start", line_start_);
    archive.sync("column", column_);
    archive.sync("line", line_);
    archive.sync("row_scan", row_scan_);
    archive.sync("second_scan", second_scan_);
    archive.sync("row_start", row_start_);
    archive.sync("counter", counter_);
    archive.sync("frame_start", frame_start_);
    archive.sync("pan", pan_);
    archive.sync("retrace", retrace_);
    archive.sync("last_color", last_color_);
    archive.sync("fields", fields_);
    archive.sync("width", width_);
    archive.sync("height", height_);
    archive.sync("drawn_width", drawn_width_);
    archive.sync("drawn_height", drawn_height_);
    archive.sync("y", y_);
    if (!tandy()) {
      frame_line_ = line_;
    }
    update_timing();
    // A frame ends with the picture, so there is only one half drawn if the program has left out the retrace. With two
    // fields to a picture there is always the one before.
    const bool part = line_ < std::min(retrace_line_, shown_lines_);
    const int rows = interlaced() ? drawn_height_ : part ? std::clamp(y_ + 1, 0, drawn_height_) : 0;
    for (int row = 0; row < rows; ++row) {
      archive.sync_array("row", std::span(drawing_).subspan(static_cast<std::size_t>(row) * kMostWidth,
                                                            static_cast<std::size_t>(drawn_width_)));
    }
  });
  update_window();
  update_palette();
}

} // namespace vitrine::devices
