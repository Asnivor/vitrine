// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIS's registers and how it takes a word apart are read off the machine's ROM: its table of start values (&0D42),
// its dot masks for each screen mode and its colour statements. See docs/a5105.md.

#include "cores/a5105/video.h"

#include <algorithm>

namespace vitrine::cores::a5105 {
namespace {

constexpr int kStatusPort = 0x98;  // read: status; written: a parameter
constexpr int kCommandPort = 0x99; // read: data
constexpr int kCharacterDataPort = 0x9C;
constexpr int kRegisterPort = 0x9D;
constexpr int kCharacterPort = 0x9E;

// The VIS's registers: a write's upper four bits choose one.
constexpr std::size_t kMode = 0;
constexpr std::size_t kWidth = 1;
constexpr std::size_t kBorder = 2;
constexpr std::size_t kPaper = 3; // and after it the three colours of the graphics screens
constexpr int kModeBits = 0x03;
constexpr int kGraphicsMode = 1;
constexpr int kColoursMode = 2;
constexpr int kCharacterAccess = 0x01; // of the width register
constexpr int kFortyColumns = 0x02;

// Of a character's upper byte.
constexpr int kInk = 0x0F;
constexpr int kBlink = 0x10;
constexpr int kBackgroundShift = 5;

constexpr int kCharacterRows = 8;
constexpr int kNarrowDots = 8;     // a word's length in the dots of 15 MHz, with 80 to the line
constexpr int kWideDots = 16;      // and with 40
constexpr int kVirtualWidth = 378; // 51.2 us in the square pixels of a 7.375 MHz PAL line

// Red, green and blue at two thirds, and a fourth output that adds a third to all of them.
constexpr std::array<std::uint32_t, 16> kColours = [] {
  constexpr std::uint32_t kFull = 0xAA;
  constexpr std::uint32_t kBright = 0x55;
  std::array<std::uint32_t, 16> colours{};
  for (std::uint32_t colour = 0; colour < colours.size(); ++colour) {
    const std::uint32_t base = (colour & 8) != 0 ? kBright : 0;
    const std::uint32_t blue = base + ((colour & 1) != 0 ? kFull : 0);
    const std::uint32_t green = base + ((colour & 2) != 0 ? kFull : 0);
    const std::uint32_t red = base + ((colour & 4) != 0 ? kFull : 0);
    colours[colour] = 0xFF000000u | red << 16 | green << 8 | blue;
  }
  return colours;
}();

} // namespace

// ---- the controller's memory ----

std::uint16_t Video::Memory::gdc_read(std::uint32_t address) const {
  const std::size_t offset = (address * 2) % kMemorySize;
  return static_cast<std::uint16_t>(bytes[offset] | bytes[offset + 1] << 8);
}

void Video::Memory::gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation) {
  int word = gdc_read(address);
  switch (operation) {
  case Controller::kReplace:
    word = (word & ~mask) | data;
    break;
  case Controller::kComplement:
    word ^= data;
    break;
  case Controller::kReset:
    word &= ~data;
    break;
  default:
    word |= data;
    break;
  }
  const std::size_t offset = (address * 2) % kMemorySize;
  bytes[offset] = static_cast<std::uint8_t>(word);
  bytes[offset + 1] = static_cast<std::uint8_t>(word >> 8);
}

// ---- time ----

Video::Video()
    : shown_(drawn_.size(), 0), framebuffer_(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kColours[0]) {}

void Video::power_on() {
  memory_.bytes.fill(0);
  characters_.fill(0);
  drawn_.fill(0);
}

void Video::reset(std::int64_t now) {
  controller_.reset();
  registers_.fill(0);
  registers_[kWidth] = kFortyColumns;
  character_ = 0;
  character_row_ = 0;
  synced_ = now;
  controller_clock_ = 0;
  left_over_ = 0;
  line_ = 0;
  line_start_ = now;
  next_line_ = now;
  blink_fields_ = 0;
  blink_count_ = 0;
}

int Video::clock_ratio() const { return (registers_[kWidth] & kFortyColumns) != 0 ? 2 : 1; }

void Video::run_controller(std::int64_t now) {
  const std::int64_t cycles = now - synced_ + left_over_;
  synced_ = now;
  controller_clock_ += cycles / clock_ratio();
  left_over_ = static_cast<int>(cycles % clock_ratio());
  controller_.run_to(controller_clock_);
}

void Video::run_to(std::int64_t now) {
  while (next_line_ <= now) {
    run_controller(next_line_);
    line_start_ = next_line_;
    begin_line();
  }
}

bool Video::in_sync() const {
  const auto& timing = controller_.timing();
  const int start = timing.active_lines + timing.vertical_front;
  return line_ >= start && line_ < start + timing.vertical_sync;
}

// The row of the television's picture: the controller's own lines stand in its middle.
int Video::visible_row() const {
  const auto& timing = controller_.timing();
  const int top = (kVisibleLines - timing.active_lines) / 2;
  const bool before_picture = line_ >= timing.active_lines + timing.vertical_front;
  return top + (before_picture ? line_ - timing.lines_per_field() : line_);
}

void Video::begin_line() {
  const auto& timing = controller_.timing();
  if (line_ >= timing.lines_per_field()) {
    line_ = 0;
  }
  const bool active = line_ < timing.active_lines;
  controller_.begin_line(controller_clock_, !active);
  if (line_ == 0) {
    controller_.begin_field();
    if (++blink_fields_ > controller_.cursor().blink_rate) {
      blink_fields_ = 0;
      ++blink_count_;
    }
  }
  if (line_ == timing.active_lines + timing.vertical_front) {
    std::ranges::copy(drawn_, shown_.begin());
    drawn_.fill(0);
  }
  const int row = visible_row();
  if (row >= 0 && row < kVisibleLines && !in_sync()) {
    draw_line(drawn_.data() + static_cast<std::ptrdiff_t>(row) * kVisibleDots);
  } else if (active) {
    (void)controller_.next_line();
  }
  constexpr int kShortestLine = 40; // words: a controller not set up yet still has lines
  const int words = std::max(timing.words_per_line(), kShortestLine);
  next_line_ = line_start_ + static_cast<std::int64_t>(words) * 2 * clock_ratio();
  ++line_;
}

// ---- ports ----

std::uint8_t Video::read(int port, std::int64_t now) {
  run_to(now);
  run_controller(now);
  switch (port) {
  case kStatusPort: {
    const std::int64_t active = static_cast<std::int64_t>(controller_.timing().active_words) * 2 * clock_ratio();
    int status = controller_.status();
    --line_; // the line now running
    status |= in_sync() ? Controller::kVerticalSync : 0;
    ++line_;
    status |= now - line_start_ >= active ? Controller::kHorizontalBlank : 0;
    return static_cast<std::uint8_t>(status);
  }
  case kCommandPort:
    return controller_.read_data();
  case kCharacterDataPort: {
    const std::uint8_t value = characters_[static_cast<std::size_t>(character_) * kCharacterRows + character_row_];
    character_row_ = static_cast<std::uint8_t>((character_row_ + 1) % kCharacterRows);
    return value;
  }
  default:
    return 0xFF;
  }
}

void Video::write(int port, std::uint8_t value, std::int64_t now) {
  run_to(now);
  run_controller(now);
  switch (port) {
  case kStatusPort:
    controller_.write_parameter(value);
    break;
  case kCommandPort:
    controller_.write_command(value);
    break;
  case kCharacterDataPort:
    if ((registers_[kWidth] & kCharacterAccess) != 0) {
      characters_[static_cast<std::size_t>(character_) * kCharacterRows + character_row_] = value;
    }
    character_row_ = static_cast<std::uint8_t>((character_row_ + 1) % kCharacterRows);
    break;
  case kRegisterPort:
    registers_[(value >> 4) % kRegisters] = value & 0x0F;
    break;
  case kCharacterPort:
    character_ = value;
    character_row_ = 0;
    break;
  default:
    break;
  }
}

// ---- the dots ----

std::uint8_t Video::colour_register(std::size_t index) const { return registers_[index]; }

void Video::draw_line(std::uint8_t* out) {
  const auto& timing = controller_.timing();
  std::fill_n(out, kVisibleDots, colour_register(kBorder));
  if (line_ >= timing.active_lines) {
    return;
  }
  const auto line = controller_.next_line();
  if (!controller_.display_enabled()) {
    return;
  }
  const int dots = (registers_[kWidth] & kFortyColumns) != 0 ? kWideDots : kNarrowDots;
  const int words = std::min(timing.active_words, kVisibleDots / dots);
  const int repeats = controller_.display_zoom() + 1;
  out += (kVisibleDots - words * dots) / 2;
  std::array<std::uint8_t, kWideDots> word{};
  for (int column = 0; column < words; ++column) {
    if (repeats == 1 || column % repeats == 0) {
      const std::uint32_t address = line.address + static_cast<std::uint32_t>(column / repeats);
      switch (registers_[kMode] & kModeBits) {
      case kGraphicsMode:
        draw_graphics(word.data(), address, dots);
        break;
      case kColoursMode:
        draw_colours(word.data(), address, dots);
        break;
      default:
        draw_text(word.data(), address, line.raster, dots);
        break;
      }
    }
    if (repeats == 1) {
      std::copy_n(word.data(), dots, out);
    } else {
      for (int dot = 0; dot < dots; ++dot) {
        out[dot] = word[static_cast<std::size_t>((column % repeats * dots + dot) / repeats)];
      }
    }
    out += dots;
  }
}

// A character's word: its number, and its colours above.
void Video::draw_text(std::uint8_t* out, std::uint32_t address, int raster, int dots) {
  const int word = memory_.gdc_read(address);
  const int attributes = word >> 8;
  int pattern = 0;
  if (raster < kCharacterRows) {
    pattern = characters_[static_cast<std::size_t>(word & 0xFF) * kCharacterRows + static_cast<std::size_t>(raster)];
  }
  // Characters blink at half the cursor's rate, and are on for three quarters of it.
  if ((attributes & kBlink) != 0 && (blink_count_ & 3) == 0) {
    pattern = 0;
  }
  const auto cursor = controller_.cursor();
  const bool on = cursor.displayed && (!cursor.blinks || (blink_count_ & 1) != 0);
  if (on && ((cursor.address ^ address) & 0xFFFF) == 0 && raster >= cursor.top && raster <= cursor.bottom) {
    pattern ^= 0xFF;
  }
  const auto ink = static_cast<std::uint8_t>(attributes & kInk);
  const auto background = static_cast<std::uint8_t>(attributes >> kBackgroundShift);
  const int repeat = dots / 8;
  for (int dot = 0; dot < dots; ++dot) {
    out[dot] = ((pattern >> (dot / repeat)) & 1) != 0 ? ink : background;
  }
}

// Eight dots of four colours: the low byte has the colours' lower bits.
void Video::draw_graphics(std::uint8_t* out, std::uint32_t address, int dots) {
  const int word = memory_.gdc_read(address);
  const int repeat = dots / 8;
  for (int dot = 0; dot < dots; ++dot) {
    const int bit = dot / repeat;
    const int colour = ((word >> bit) & 1) | ((word >> (bit + 8)) & 1) << 1;
    out[dot] = colour_register(kPaper + static_cast<std::size_t>(colour));
  }
}

// Four dots of sixteen colours: each four bits of the word hold one bit of them all.
void Video::draw_colours(std::uint8_t* out, std::uint32_t address, int dots) {
  const int word = memory_.gdc_read(address);
  const int repeat = dots / 4;
  for (int dot = 0; dot < dots; ++dot) {
    const int bit = dot / repeat;
    out[dot] = static_cast<std::uint8_t>(((word >> bit) & 1) | ((word >> (bit + 4)) & 1) << 1 |
                                         ((word >> (bit + 8)) & 1) << 2 | ((word >> (bit + 12)) & 1) << 3);
  }
}

void Video::render() {
  std::ranges::transform(shown_, framebuffer_.begin(), [](std::uint8_t colour) { return kColours[colour & 0x0F]; });
}

emu::VideoView Video::view() const {
  return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("a5105_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_.bytes));
    archive.sync_array("characters", std::span(characters_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("character", character_);
    archive.sync("character_row", character_row_);
    archive.sync("synced", synced_);
    archive.sync("controller_clock", controller_clock_);
    archive.sync("left_over", left_over_);
    archive.sync("line_start", line_start_);
    archive.sync("next_line", next_line_);
    archive.sync("line", line_);
    archive.sync("blink_fields", blink_fields_);
    archive.sync("blink_count", blink_count_);
    archive.sync_array("drawn", std::span(drawn_));
    archive.sync_vector("shown", shown_);
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::a5105
