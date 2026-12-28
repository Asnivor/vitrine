// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/videl.c
//   Videl emulation, (C) 2001-2008 ARAnyM developer team, (C) Hatari developers
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#include "cores/falcon030/videl.h"

#include "cores/atari030/clocks.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::cores::falcon030 {
namespace {
using atari030::BeamEvents;
using atari030::kMasterClock;

constexpr std::uint32_t kBlack = 0xff000000;
constexpr std::int64_t kVgaClock = 25175000;

// The registers, from FF8200.
constexpr int kBaseHigh = 0x01;
constexpr int kBaseMiddle = 0x03;
constexpr int kCounterHigh = 0x05;
constexpr int kCounterMiddle = 0x07;
constexpr int kCounterLow = 0x09;
constexpr int kSync = 0x0a;
constexpr int kBaseLow = 0x0d;
constexpr int kLineOffset = 0x0e;
constexpr int kLineWidth = 0x10;
constexpr int kStPalette = 0x40;
constexpr int kStPaletteEnd = 0x60;
constexpr int kStShift = 0x60;
constexpr int kScroll = 0x65;
constexpr int kShift = 0x66; // the Falcon's own mode
constexpr int kHorizontalCounter = 0x80;
constexpr int kHht = 0x82; // half a line, less two
constexpr int kHbb = 0x84; // the right border begins to be blank
constexpr int kHbe = 0x86; // the left border begins to show
constexpr int kHde = 0x8a; // the display ends
constexpr int kHss = 0x8c; // the sync pulse begins
constexpr int kVerticalCounter = 0xa0;
constexpr int kVft = 0xa2; // the vertical ones, in half-lines
constexpr int kVbb = 0xa4;
constexpr int kVbe = 0xa6;
constexpr int kVdb = 0xa8;
constexpr int kVde = 0xaa;
constexpr int kVss = 0xac;
constexpr int kControl = 0xc0;
constexpr int kMode = 0xc2;

// An RGB monitor's picture starts so long after the sync pulses begin: where TOS's own modes end their blanking.
constexpr int kRgbLeft = 316; // 32 MHz clocks
constexpr int kPalTop = 53;   // half-lines
constexpr int kNtscTop = 29;
constexpr int kPalHalfLines = 580; // a field longer than this is a 50 Hz one
constexpr int kRgbPixel = 2;       // clocks to each column of the screen
constexpr int kRgbWidth = 840;
constexpr int kPalHeight = 568;
constexpr int kNtscHeight = 492;
// The whole of a 4:3 tube is 52 us across: these are the shapes of the parts above, in square pixels.
constexpr int kPalShape = 773;
constexpr int kNtscShape = 640;

// A VGA monitor's, with a little black round a 640 x 480 picture, and round a larger one.
constexpr int kVgaWidth = 704;
constexpr int kVgaHeight = 528;
constexpr int kMonoHeight = 440;
constexpr int kLargeWidth = Videl::kMaxWidth;
constexpr int kLargeHeight = Videl::kMaxHeight;

// What the monitor gets before a program has set the chip: nothing that it could show, but fields go by.
constexpr int kIdleLine = 2048;
constexpr int kIdleHalfLines = 626;
constexpr int kShortestLine = 512;
constexpr int kLongestLine = 8192;
constexpr int kFewestHalfLines = 200;

std::uint32_t widen(std::uint32_t value, int bits) { return value << (8 - bits) | value >> (2 * bits - 8); }
} // namespace

Videl::Videl(Monitor monitor) : monitor_(monitor), screen_(static_cast<std::size_t>(kMaxWidth) * kMaxHeight, kBlack) {}

void Videl::reset(std::int64_t now) {
  registers_.fill(0);
  palette_.fill(0);
  st_shifter_ = false;
  phase_ = Phase::kStart;
  half_line_ = 0;
  second_ = false;
  display_ = false;
  fetched_ = 0;
  address_ = 0;
  fraction_ = 0;
  line_end_ = now;
  width_ = 0;
  begin_field();
  begin_line();
  schedule();
}

void Videl::blank() { std::ranges::fill(screen_, kBlack); }

int Videl::take_fetched() { return std::exchange(fetched_, 0); }

void Videl::set_word(int offset, int value) {
  registers_[static_cast<std::size_t>(offset)] = static_cast<std::uint8_t>(value >> 8);
  registers_[static_cast<std::size_t>(offset + 1)] = static_cast<std::uint8_t>(value);
}

int Videl::planes() const {
  if (st_shifter_) {
    const int mode = registers_[kStShift] & 3;
    return mode == 0 ? 4 : (mode == 1 ? 2 : 1);
  }
  const int mode = word(kShift);
  if ((mode & 0x400) != 0) {
    return 1;
  }
  if ((mode & 0x100) != 0) {
    return 16;
  }
  return (mode & 0x10) != 0 ? 8 : 4;
}

std::uint32_t Videl::base() const {
  return static_cast<std::uint32_t>(registers_[kBaseHigh] << 16 | registers_[kBaseMiddle] << 8 | registers_[kBaseLow]);
}

std::uint32_t Videl::advance() const {
  return static_cast<std::uint32_t>((word(kLineWidth) & 0x3ff) + (word(kLineOffset) & 0x1ff)) * 2;
}

// The horizontal registers count in units of the pixel clock: sixteen clocks when the ST shifter is in use, else a
// pixel's length but no less than two, except in true colour. (Hatari has this for an RGB monitor; on a VGA one it
// follows from TOS's register values, which all give a line of 800 clocks: EmuTOS bios/videl.c.)
//
// The chip takes some time to fill its pipeline, so the display comes a fixed time after its edges. Its end is the
// firmer of the two in TOS's values, so the start is found from there and the words that a line has.
Videl::Shape Videl::shape() const {
  Shape now{};
  now.base_clock = (word(kControl) & 4) != 0 ? kVgaClock : kMasterClock;
  const int mode = word(kMode);
  now.pixel = (mode & 0x0c) == 0 ? 4 : ((mode & 0x0c) == 4 ? 2 : 1);
  now.planes = planes();
  if (monitor_ == Monitor::kMono && now.planes == 1) {
    now.pixel = 1; // the SM124's 640 fill a line of 896 clocks, though the mode register names the longest pixel
  }
  int unit = now.pixel;
  if (st_shifter_) {
    unit = 16;
  } else if (now.planes != 16) {
    unit = std::max(now.pixel, 2);
  }
  const int half = (word(kHht) & 0x1ff) + 2;
  now.line = 2 * half * unit;
  now.half_lines = (word(kVft) & 0x7ff) + 1;
  if (now.line < kShortestLine || now.line > kLongestLine || now.half_lines < kFewestHalfLines) {
    now.line = kIdleLine;
    now.half_lines = kIdleHalfLines;
    now.base_clock = kMasterClock;
    now.display_start = now.line / 4;
    now.pixel = 1;
    now.sync_start = now.line - 1;
    return now;
  }
  now.words = word(kLineWidth) & 0x3ff;
  now.display_length = std::min(now.words * 16 / now.planes * now.pixel, now.line);
  const int late = now.planes == 16 ? 0 : (128 / now.planes + 2) * now.pixel / unit;
  const int end = (half + (word(kHde) & 0x1ff) + late) * unit;
  now.display_start = std::clamp(end - now.display_length, 0, now.line - now.display_length);
  now.border_start = (word(kHbe) & 0x1ff) * unit;
  now.border_end = (half + (word(kHbb) & 0x1ff)) * unit;
  now.sync_start = std::min((half + (word(kHss) & 0x1ff)) * unit, now.line);
  now.interlaced = (mode & 2) != 0;
  now.doubled = (mode & 1) != 0;
  return now;
}

std::int64_t Videl::line_rate() const { return shape_.base_clock * 100 / shape_.line; }
std::int64_t Videl::field_rate() const { return line_rate() * 2 / shape_.half_lines; }
std::int64_t Videl::field_length() const {
  return shape_.line * static_cast<std::int64_t>(shape_.half_lines) * kMasterClock / (2 * shape_.base_clock);
}

bool Videl::in_display() const {
  const int first = word(kVdb) & 0x7ff;
  const int last = word(kVde) & 0x7ff;
  return shape_.words > 0 && half_line_ >= first && half_line_ < last;
}

bool Videl::in_borders() const { return half_line_ >= (word(kVbe) & 0x7ff) && half_line_ < (word(kVbb) & 0x7ff); }

void Videl::begin_field() {
  address_ = base();
  second_ = false;
  shape_ = shape();
  if (shape_.interlaced) {
    // the field whose lines are the odd ones starts a line further into the memory
    const int offset = half_line_ - (word(kVdb) & 0x7ff);
    if ((offset & 1) != 0) {
      address_ += advance();
    }
  }
  lay_out();
}

void Videl::begin_line() {
  shape_ = shape();
  line_start_ = line_end_;
  const std::int64_t length = shape_.line * kMasterClock + fraction_;
  line_end_ = line_start_ + length / shape_.base_clock;
  fraction_ = length % shape_.base_clock;
}

void Videl::schedule() {
  const auto at = [this](int clocks) { return line_start_ + clocks * kMasterClock / shape_.base_clock; };
  switch (phase_) {
  case Phase::kStart:
    next_ = at(shape_.display_start);
    break;
  case Phase::kDisplay:
    next_ = at(shape_.display_start + shape_.display_length);
    break;
  case Phase::kEnd:
    next_ = line_end_;
    break;
  }
}

// Where the picture goes on the screen, once a field.
void Videl::lay_out() {
  const int old_top = top_;
  int width = kRgbWidth;
  int height = shape_.half_lines > kPalHalfLines ? kPalHeight : kNtscHeight;
  if (monitor_ == Monitor::kRgb || monitor_ == Monitor::kTelevision) {
    // the VFT + 1 half-lines count from after the sync pulse: what is between it and the counter's end comes first
    const int before = shape_.half_lines - (word(kVss) & 0x7ff);
    top_ = (height == kPalHeight ? kPalTop : kNtscTop) - before;
    left_ = static_cast<int>(kRgbLeft * shape_.base_clock / kMasterClock) - (shape_.line - shape_.sync_start);
  } else {
    const int rows = ((word(kVde) & 0x7ff) - (word(kVdb) & 0x7ff)) / (shape_.interlaced ? 1 : 2);
    const int columns = shape_.display_length;
    const bool large = columns > kVgaWidth || rows > kVgaHeight;
    width = large ? kLargeWidth : kVgaWidth;
    height = large ? kLargeHeight : (monitor_ == Monitor::kMono ? kMonoHeight : kVgaHeight);
    top_ = (word(kVdb) & 0x7ff) - (height - rows) / 2 * (shape_.interlaced ? 1 : 2);
    left_ = shape_.display_start - (width - columns) / 2;
  }
  // a picture that has moved leaves nothing behind in the rows that no line reaches now
  if (width != width_ || height != height_ || top_ != old_top) {
    width_ = width;
    height_ = height;
    blank();
  }
}

std::uint32_t Videl::colour(int index) const {
  if (st_shifter_) {
    const int value = word(kStPalette + index * 2);
    // each gun's lowest bit is its top one, as on the STE
    const auto gun = [value](int shift) {
      const int bits = value >> shift;
      return static_cast<std::uint32_t>(((bits & 7) << 1 | (bits >> 3 & 1)) * 17);
    };
    return kBlack | gun(8) << 16 | gun(4) << 8 | gun(0);
  }
  const std::uint32_t value = palette_[static_cast<std::size_t>(index)];
  const auto gun = [value](int shift) { return widen(value >> (shift + 2) & 63, 6); };
  return kBlack | gun(24) << 16 | gun(16) << 8 | gun(0);
}

void Videl::draw_pixels(std::span<const std::uint8_t> ram, std::span<std::uint32_t> line) const {
  std::uint32_t address = address_ & ~1u;
  const auto next = [&]() -> std::uint32_t {
    const std::uint32_t at = address;
    address += 2;
    return at + 1 < ram.size() ? static_cast<std::uint32_t>(ram[at] << 8 | ram[at + 1]) : 0;
  };
  const int scroll = registers_[kScroll] & 15;
  if (shape_.planes == 16) {
    address += static_cast<std::uint32_t>(scroll) * 2;
    for (auto& pixel : line) {
      const std::uint32_t value = next();
      pixel = kBlack | widen(value >> 11, 5) << 16 | widen(value >> 5 & 63, 6) << 8 | widen(value & 31, 5);
    }
    return;
  }
  std::array<std::uint32_t, 256> colours{};
  for (int i = 0; i < 1 << shape_.planes; ++i) {
    colours[static_cast<std::size_t>(i)] = colour(i);
  }
  if (monitor_ == Monitor::kMono && shape_.planes == 1) {
    // one line, on or off: the palette only turns it round
    const bool turned = (registers_[kStPalette + 1] & 1) == 0;
    colours[0] = turned ? kBlack : 0xffffffff;
    colours[1] = turned ? 0xffffffff : kBlack;
  }
  std::size_t column = 0;
  int bit = 15 - scroll;
  while (column < line.size()) {
    std::array<std::uint32_t, 8> words{};
    for (int plane = 0; plane < shape_.planes; ++plane) {
      words[static_cast<std::size_t>(plane)] = next();
    }
    for (; bit >= 0 && column < line.size(); --bit) {
      std::size_t index = 0;
      for (int plane = 0; plane < shape_.planes; ++plane) {
        index |= static_cast<std::size_t>(words[static_cast<std::size_t>(plane)] >> bit & 1) << plane;
      }
      line[column++] = colours[index];
    }
    bit = 15;
  }
}

void Videl::draw_line(std::span<const std::uint8_t> ram, bool shown) {
  int row = half_line_ - top_;
  const bool rgb = monitor_ == Monitor::kRgb || monitor_ == Monitor::kTelevision;
  int copies = 1;
  if (!shape_.interlaced) {
    if (rgb) {
      row &= ~1;
      copies = 2;
    } else {
      row >>= 1;
    }
  }
  if (row < 0 || row >= height_) {
    return;
  }
  auto* out = screen_.data() + static_cast<std::ptrdiff_t>(row) * kMaxWidth;
  const std::span<std::uint32_t> line(out, static_cast<std::size_t>(width_));
  const int column_clocks = rgb ? kRgbPixel : 1;
  const auto column = [&](int clocks) {
    // on an RGB monitor the columns are of the 32 MHz clock, whichever the chip has
    std::int64_t from = clocks - left_;
    if (rgb && shape_.base_clock != kMasterClock) {
      from = from * kMasterClock / shape_.base_clock;
    }
    return static_cast<int>(std::clamp<std::int64_t>(from / column_clocks, 0, width_));
  };
  std::ranges::fill(line, kBlack);
  if (in_borders() && monitor_ != Monitor::kMono) {
    const int from = column(shape_.border_start);
    const int to = column(shape_.border_end);
    if (from < to) {
      std::ranges::fill(line.subspan(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)), colour(0));
    }
  }
  if (shown) {
    std::array<std::uint32_t, 2048> pixels{};
    const int count = std::min(shape_.display_length / shape_.pixel, static_cast<int>(pixels.size()));
    draw_pixels(ram, std::span(pixels).first(static_cast<std::size_t>(count)));
    const int from = column(shape_.display_start);
    const int to = column(shape_.display_start + shape_.display_length);
    // the step from one column to the next, in base clocks to 32 places
    const std::int64_t scale = rgb ? (shape_.base_clock << 32) / kMasterClock : 1LL << 32;
    const std::int64_t begin = static_cast<std::int64_t>(left_ - shape_.display_start) * (1LL << 32);
    const int shift = 32 + std::countr_zero(static_cast<unsigned>(shape_.pixel));
    for (int x = from; x < to; ++x) {
      const auto pixel = std::clamp<std::int64_t>((begin + x * column_clocks * scale) >> shift, 0, count - 1);
      line[static_cast<std::size_t>(x)] = pixels[static_cast<std::size_t>(pixel)];
    }
  }
  if (copies == 2 && row + 1 < height_) {
    std::copy_n(out, width_, out + kMaxWidth);
  }
}

BeamEvents Videl::step(std::span<const std::uint8_t> ram) {
  BeamEvents events;
  switch (phase_) {
  case Phase::kStart:
    if (in_display() && !display_) {
      display_ = true;
      events.display = true;
    }
    phase_ = Phase::kDisplay;
    break;
  case Phase::kDisplay: {
    const bool shown = in_display();
    draw_line(ram, shown);
    if (shown) {
      fetched_ = (shape_.words + 1) / 2;
      if (!shape_.doubled || second_) {
        address_ += advance() * (shape_.interlaced ? 2 : 1);
      }
      second_ = shape_.doubled && !second_;
    }
    if (display_) {
      display_ = false;
      events.display = true;
    }
    phase_ = Phase::kEnd;
    break;
  }
  case Phase::kEnd:
    events.line = true;
    half_line_ += 2;
    if (half_line_ >= shape_.half_lines) {
      // an odd number of half-lines leaves the next field's lines between this one's
      half_line_ = (half_line_ - shape_.half_lines) & 1;
      begin_field();
      events.field = true;
    }
    begin_line();
    phase_ = Phase::kStart;
    break;
  }
  schedule();
  return events;
}

emu::VideoView Videl::view() const {
  emu::VideoView view{screen_.data(), width_, height_, kMaxWidth, width_, height_, 1};
  if (monitor_ == Monitor::kRgb || monitor_ == Monitor::kTelevision) {
    view.virtual_width = height_ == kPalHeight ? kPalShape : kNtscShape;
    view.rows_per_line = 2;
  }
  return view;
}

// A write to the ST's mode register sets the line's width and the pixel's length as well, for an ST's program.
void Videl::st_mode(int mode) {
  st_shifter_ = true;
  registers_[kStShift] = static_cast<std::uint8_t>(mode & 3);
  const bool vga = monitor_ == Monitor::kVga;
  switch (mode & 3) {
  case 0:
    set_word(kLineWidth, 0x50);
    set_word(kMode, vga ? 5 : 0);
    break;
  case 1:
    set_word(kLineWidth, 0x50);
    set_word(kMode, vga ? 9 : 4);
    break;
  default:
    set_word(kLineWidth, 0x28);
    set_word(kMode, vga ? 8 : (monitor_ == Monitor::kMono ? 0 : 6));
    break;
  }
}

std::uint8_t Videl::read(int offset, std::int64_t now) const {
  const auto gone = std::max<std::int64_t>(now - line_start_, 0) * shape_.base_clock / kMasterClock;
  switch (offset) {
  case kCounterHigh:
  case kCounterMiddle:
  case kCounterLow: {
    std::uint32_t address = address_;
    if (phase_ == Phase::kDisplay && display_ && shape_.display_length > 0) {
      const auto shown = std::clamp<std::int64_t>(gone - shape_.display_start, 0, shape_.display_length);
      address += static_cast<std::uint32_t>(shown * shape_.words / shape_.display_length) * 2;
    }
    return static_cast<std::uint8_t>(address >> (kCounterLow - offset) * 4);
  }
  case kHorizontalCounter:
  case kHorizontalCounter + 1: {
    // as HDB: a count to half a line, and which half
    const std::int64_t half = shape_.line / 2;
    const std::int64_t units = (word(kHht) & 0x1ff) + 2;
    const bool second = gone >= half;
    const auto value = static_cast<int>((second ? gone - half : gone) * units / half) & 0x1ff;
    const int count = value | (second ? 0x200 : 0);
    return static_cast<std::uint8_t>(offset == kHorizontalCounter ? count >> 8 : count);
  }
  case kVerticalCounter:
  case kVerticalCounter + 1: {
    const int count = half_line_ + (gone >= shape_.line / 2 ? 1 : 0);
    return static_cast<std::uint8_t>(offset == kVerticalCounter ? count >> 8 : count);
  }
  default:
    break;
  }
  // what no register answers for reads as ones in some places and as nothing in others (Hatari ioMemTabFalcon.c)
  const bool even_void = offset < kSync && (offset & 1) == 0;
  if (even_void || (offset >= kLineWidth + 2 && offset < kStPalette) || (offset >= 0x92 && offset < kVerticalCounter) ||
      (offset >= kVss + 2 && offset < kControl) || offset > kMode + 1) {
    return 0xff;
  }
  return registers_[static_cast<std::size_t>(offset)];
}

void Videl::write(int offset, std::uint8_t value) {
  const auto count = [&] {
    const int shift = (kCounterLow - offset) * 4;
    address_ = (address_ & ~(0xffu << shift)) | static_cast<std::uint32_t>(value) << shift;
  };
  auto& target = registers_[static_cast<std::size_t>(offset)];
  switch (offset) {
  case kBaseHigh:
  case kBaseMiddle:
    target = value;
    registers_[kBaseLow] = 0; // as on the STE
    break;
  case kCounterHigh:
  case kCounterMiddle:
  case kCounterLow:
    count();
    break;
  case kSync:
    target = value & 3;
    break;
  case kLineOffset:
    target = value & 1;
    break;
  case kLineWidth:
    target = value & 3;
    break;
  case kStShift:
    st_mode(value);
    break;
  case kShift:
  case kShift + 1:
    target = value;
    st_shifter_ = false;
    break;
  case 0x0b:
  case 0x0c:
  case 0x61:
  case 0x62:
  case 0x63:
  case kHorizontalCounter:
  case kHorizontalCounter + 1:
  case kVerticalCounter:
  case kVerticalCounter + 1:
    break;
  default:
    if (offset >= kStPalette && offset < kStPaletteEnd && (offset & 1) == 0) {
      value &= 0x0f;
    }
    if (offset > kShift + 1 && offset < kHorizontalCounter) {
      return;
    }
    target = value;
    break;
  }
}

std::uint8_t Videl::read_palette(int offset) const {
  return static_cast<std::uint8_t>(palette_[static_cast<std::size_t>(offset / 4)] >> (3 - (offset & 3)) * 8);
}

void Videl::write_palette(int offset, std::uint8_t value) {
  auto& entry = palette_[static_cast<std::size_t>(offset / 4)];
  const int shift = (3 - (offset & 3)) * 8;
  entry = ((entry & ~(0xffu << shift)) | static_cast<std::uint32_t>(value) << shift) & 0xfcfc00fc;
}

void Videl::sync_state(emu::StateArchive& archive) {
  archive.section("Videl", 1, [&] {
    archive.sync_array("Registers", std::span(registers_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("StShifter", st_shifter_);
    archive.sync("BaseClock", shape_.base_clock);
    archive.sync("LineLength", shape_.line);
    archive.sync("HalfLines", shape_.half_lines);
    archive.sync("DisplayStart", shape_.display_start);
    archive.sync("DisplayLength", shape_.display_length);
    archive.sync("BorderStart", shape_.border_start);
    archive.sync("BorderEnd", shape_.border_end);
    archive.sync("SyncStart", shape_.sync_start);
    archive.sync("Pixel", shape_.pixel);
    archive.sync("Planes", shape_.planes);
    archive.sync("Words", shape_.words);
    archive.sync("Interlaced", shape_.interlaced);
    archive.sync("Doubled", shape_.doubled);
    archive.sync("Phase", phase_);
    archive.sync("HalfLine", half_line_);
    archive.sync("Second", second_);
    archive.sync("Display", display_);
    archive.sync("Fetched", fetched_);
    archive.sync("Address", address_);
    archive.sync("LineStart", line_start_);
    archive.sync("LineEnd", line_end_);
    archive.sync("Fraction", fraction_);
    archive.sync("Next", next_);
    archive.sync("Width", width_);
    archive.sync("Height", height_);
    archive.sync("Top", top_);
    archive.sync("Left", left_);
  });
  // An interlaced picture keeps the field before it, so the screen is part of the state then.
  bool interlaced = shape_.interlaced;
  archive.sync("Woven", interlaced);
  if (interlaced) {
    archive.sync_array("Screen", std::span(screen_));
  } else if (archive.is_reading()) {
    blank();
  }
}

} // namespace vitrine::cores::falcon030
