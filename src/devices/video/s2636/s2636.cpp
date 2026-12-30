// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/s2636.cpp (BSD-3-Clause, Vas Crabb), for the digits' shapes and
// the order of the objects' counters Modifications: written anew: see s2636.h.

#include "devices/video/s2636/s2636.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {

// Of an object's fourteen bytes, after its ten rows.
constexpr std::size_t kAcross = 0x0A;
constexpr std::size_t kCopyAcross = 0x0B;
constexpr std::size_t kDown = 0x0C;
constexpr std::size_t kCopyDown = 0x0D;

constexpr std::size_t kGridRows = 0x80;
constexpr std::size_t kGridWidths = 0xA8;
constexpr std::size_t kSizes = 0xC0;
constexpr std::size_t kColours12 = 0xC1;
constexpr std::size_t kColours34 = 0xC2;
constexpr std::size_t kScoreForm = 0xC3;
constexpr std::size_t kGridColours = 0xC6;
constexpr std::size_t kTone = 0xC7;
constexpr std::size_t kScore = 0xC8;
constexpr std::size_t kHits = 0xCA;       // of objects with the grid, and which objects are complete
constexpr std::size_t kObjectHits = 0xCB; // of objects with each other, and the vertical reset
constexpr std::size_t kPots = 0xCC;
constexpr std::uint8_t kVerticalReset = 0x40;
constexpr std::uint8_t kGridOn = 0x08;

// Where things stand in the picture. An object's coordinates count the dots and lines to leave out, and it comes one
// later than the grid's own count has it.
constexpr int kObjectDelay = 1;
constexpr int kGridLeft = 32;
constexpr int kGridTop = 20;
constexpr int kGridColumns = 16;
constexpr int kGridColumn = 8;
constexpr int kGridBand = 20; // lines: two of a row of dots, eighteen of a row of bars
constexpr int kGridHeight = 200;
constexpr int kDigitsLeft = 60;
constexpr int kDigitPitch = 16;
constexpr int kDigitsApart = 16; // the second pair, when there are two
constexpr int kDigitWidth = 12;
constexpr int kDigitHeight = 20;
constexpr int kDigitsBelow = 180;
constexpr int kSegment = 4;

// The layers of a line.
constexpr unsigned kObjectBits = 0x0F; // the first object has bit 0
constexpr unsigned kGridBit = 0x10;
constexpr unsigned kDigitBit = 0x20;

// Five rows of three squares, the left one in bit 0. From ten up there is nothing.
constexpr std::array<std::array<std::uint8_t, 5>, 10> kFigures = {{{7, 5, 5, 5, 7},
                                                                   {4, 4, 4, 4, 4},
                                                                   {7, 4, 7, 1, 7},
                                                                   {7, 4, 7, 4, 7},
                                                                   {5, 5, 7, 4, 4},
                                                                   {7, 1, 7, 4, 7},
                                                                   {7, 1, 7, 5, 7},
                                                                   {7, 4, 4, 4, 4},
                                                                   {7, 5, 7, 5, 7},
                                                                   {7, 5, 7, 4, 7}}};

// What the program can't reach, as its table has it: between the objects, after the scratch bytes and at the end.
constexpr bool is_there(std::size_t address) {
  return !((address >= 0x2E && address < 0x40) || (address >= 0x6E && address < 0x80) ||
           (address >= 0xAE && address < 0xC0) || address == 0xC4 || address == 0xC5 || address >= 0xCE);
}

// The control registers are there four times over.
constexpr std::size_t decode(std::uint8_t address) { return address >= kSizes ? address & 0xCFu : address; }

} // namespace

void S2636::reset() {
  registers_.fill(0);
  objects_.fill({});
  layers_.fill(0);
  picture_.fill(0);
  line_ = kHeight - 1;
  dot_ = kLineClocks - 1;
  sound_count_ = 0;
  interrupt_ = level_ = sounding_ = false;
}

std::uint8_t S2636::peek(std::uint8_t address) const {
  const std::size_t index = decode(address);
  return is_there(index) ? registers_[index] : std::uint8_t{0xFF};
}

std::uint8_t S2636::read(std::uint8_t address) {
  const std::size_t index = decode(address);
  const std::uint8_t value = peek(address);
  // Reading the status clears it, and reading what is for writing only spoils it
  if (index >= kSizes && index < kPots) {
    registers_[index] = 0;
  }
  return value;
}

void S2636::write(std::uint8_t address, std::uint8_t value) {
  if (const std::size_t index = decode(address); index < kHits && is_there(index)) {
    registers_[index] = value;
  }
}

bool S2636::tick() {
  if (line_ < kHeight && dot_ < kWidth) {
    for (std::size_t index = 0; index < kObjects; ++index) {
      if (objects_[index].left == dot_) {
        put_row(index);
      }
    }
    draw_dot(static_cast<std::size_t>(dot_));
  }
  ++dot_;
  for (std::size_t index = 0; index < kObjects; ++index) {
    if (objects_[index].complete_at == dot_) {
      complete(index);
    }
  }
  if (dot_ < kLineClocks) {
    return false;
  }
  dot_ = 0;
  line_ = line_ + 1 == kLines ? 0 : line_ + 1;
  clock_sound();
  if (line_ == kHeight) {
    begin_vertical_reset();
  } else if (line_ < kHeight) {
    begin_line();
  }
  return true;
}

void S2636::begin_vertical_reset() {
  registers_[kObjectHits] |= kVerticalReset;
  interrupt_ = true;
  std::copy(pots_.begin(), pots_.end(), registers_.begin() + kPots);
}

void S2636::begin_line() {
  if (line_ == 0) {
    registers_[kHits] = registers_[kObjectHits] = 0;
    interrupt_ = false;
    for (std::size_t index = 0; index < kObjects; ++index) {
      objects_[index] = {};
      objects_[index].wait = registers_[base_of(index) + kDown] + kObjectDelay;
    }
  }
  layers_.fill(0);
  put_objects();
  put_grid(line_ - kGridTop);
  put_digits(line_ - kGridTop);
}

void S2636::put_objects() {
  for (std::size_t index = 0; index < kObjects; ++index) {
    Object& object = objects_[index];
    object.left = -1;
    if (!object.showing) {
      if (object.wait > 0) {
        --object.wait;
        continue;
      }
      object.showing = true;
      object.row = object.repeats = 0;
    }
    const std::size_t base = base_of(index);
    const int size = 1 << ((registers_[kSizes] >> (2 * index)) & 3);
    object.left = registers_[base + (object.copy ? kCopyAcross : kAcross)] + kObjectDelay;
    object.shown = object.row;
    if (++object.repeats >= size) {
      object.repeats = 0;
      if (++object.row == kRows) {
        object.complete_at = std::min(object.left + 8 * size, kLineClocks - 1);
        object.wait = (registers_[base + kCopyDown] + 1) & 0xFF; // FF puts them against each other
      }
    }
  }
}

// The beam comes to an object, whose row is only now read.
void S2636::put_row(std::size_t index) {
  const Object& object = objects_[index];
  const int size = 1 << ((registers_[kSizes] >> (2 * index)) & 3);
  const unsigned bits = registers_[base_of(index) + static_cast<std::size_t>(object.shown)];
  for (int x = object.left; x < std::min(object.left + 8 * size, kWidth); ++x) {
    if (((bits << ((x - object.left) / size)) & 0x80) != 0) {
      layers_[static_cast<std::size_t>(x)] |= static_cast<std::uint8_t>(1u << index);
    }
  }
}

void S2636::complete(std::size_t index) {
  Object& object = objects_[index];
  object.complete_at = -1;
  object.showing = false;
  object.copy = true;
  registers_[kHits] |= static_cast<std::uint8_t>(8u >> index);
  interrupt_ = true;
}

void S2636::put_grid(int line) {
  if (line < 0 || line >= kGridHeight || (registers_[kGridColours] & kGridOn) == 0) {
    return;
  }
  constexpr int kDotLines = 2;
  constexpr int kUpperEnd = 11; // of the bars, whose halves can be widened apart
  const int band = line / kGridBand;
  const int within = line % kGridBand;
  const auto row = kGridRows + static_cast<std::size_t>(band * 4 + (within < kDotLines ? 0 : 2));
  const unsigned bits = static_cast<unsigned>(registers_[row] << 8) | registers_[row + 1];
  const unsigned widths = registers_[kGridWidths + static_cast<std::size_t>(band / 2)];
  const int part = (band % 2) * 3 + (within < kDotLines ? 0 : within < kUpperEnd ? 1 : 2);
  constexpr std::array<int, 4> kGroupWidths = {1, 2, 1, 4};
  const int width = ((widths >> part) & 1) != 0 ? kGridColumn : kGroupWidths[widths >> 6];
  for (int column = 0; column < kGridColumns; ++column) {
    if (((bits << column) & 0x8000) != 0) {
      for (int x = 0; x < width; ++x) {
        layers_[static_cast<std::size_t>(kGridLeft + column * kGridColumn + x)] |= kGridBit;
      }
    }
  }
}

void S2636::put_digits(int line) {
  const unsigned form = registers_[kScoreForm];
  line -= (form & 1) != 0 ? kDigitsBelow : 0;
  if (line < 0 || line >= kDigitHeight) {
    return;
  }
  const unsigned score = static_cast<unsigned>(registers_[kScore] << 8) | registers_[kScore + 1];
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    const std::size_t figure = (score >> (12 - 4 * digit)) & 0x0F;
    if (figure >= kFigures.size()) {
      continue;
    }
    const int left =
        kDigitsLeft + static_cast<int>(digit) * kDigitPitch + ((form & 2) == 0 && digit >= 2 ? kDigitsApart : 0);
    const unsigned squares = kFigures[figure][static_cast<std::size_t>(line / kSegment)];
    for (int x = 0; x < kDigitWidth; ++x) {
      if (((squares >> (x / kSegment)) & 1) != 0) {
        layers_[static_cast<std::size_t>(left + x)] |= kDigitBit;
      }
    }
  }
}

void S2636::draw_dot(std::size_t dot) {
  constexpr unsigned kColour = 7;
  const unsigned layers = layers_[dot];
  const unsigned objects = layers & kObjectBits;
  const unsigned grid_colours = registers_[kGridColours];
  if (objects != 0 && (layers & kGridBit) != 0) {
    // the first object has the highest bit
    constexpr std::array<std::uint8_t, 16> kReversed = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    registers_[kHits] |= static_cast<std::uint8_t>(kReversed[objects] << 4);
  }
  if ((objects & (objects - 1)) != 0) {
    constexpr std::array<std::uint8_t, 6> kPairs = {0b0011, 0b0101, 0b1001, 0b0110, 0b1010, 0b1100};
    for (std::size_t pair = 0; pair < kPairs.size(); ++pair) {
      if ((objects & kPairs[pair]) == kPairs[pair]) {
        registers_[kObjectHits] |= static_cast<std::uint8_t>(0x20u >> pair);
      }
    }
  }

  unsigned colour = 0;
  if ((layers & (kObjectBits | kDigitBit)) != 0) {
    // Those that overlap give the sum of their light. Their colours are kept the other way up: 0 is on.
    const std::array<unsigned, kObjects> colours = {unsigned{registers_[kColours12]} >> 3, registers_[kColours12],
                                                    unsigned{registers_[kColours34]} >> 3, registers_[kColours34]};
    for (std::size_t index = 0; index < kObjects; ++index) {
      colour |= ((objects >> index) & 1) != 0 ? ~colours[index] : 0u;
    }
    colour |= (layers & kDigitBit) != 0 ? ~(grid_colours >> 4) : 0u;
  } else {
    // With the grid off the chip lets all three lines go
    colour = (grid_colours & kGridOn) == 0 ? kColour : (layers & kGridBit) != 0 ? grid_colours >> 4 : grid_colours;
    colour ^= plain_ ? kColour : 0u;
  }
  picture_[static_cast<std::size_t>(line_) * kWidth + dot] = static_cast<std::uint8_t>(colour & kColour);
}

// Each half of the wave has the register's value and one more lines, and a new value waits for the next half.
void S2636::clock_sound() {
  if (sound_count_ > 0) {
    --sound_count_;
    return;
  }
  sounding_ = registers_[kTone] != 0;
  level_ = sounding_ && !level_;
  sound_count_ = registers_[kTone];
}

void S2636::sync_state(emu::StateArchive& archive, std::string_view name) {
  archive.section(name, 2, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("layers", std::span(layers_));
    archive.sync_array("picture", std::span(picture_));
    archive.sync_array("pots", std::span(pots_));
    for (std::size_t index = 0; index < kObjects; ++index) {
      const std::string prefix = "object" + std::to_string(index);
      Object& object = objects_[index];
      archive.sync(prefix + "_wait", object.wait);
      archive.sync(prefix + "_row", object.row);
      archive.sync(prefix + "_repeats", object.repeats);
      archive.sync(prefix + "_complete_at", object.complete_at);
      archive.sync(prefix + "_showing", object.showing);
      archive.sync(prefix + "_copy", object.copy);
      if (!archive.is_reading() || archive.section_version() >= 2) {
        archive.sync(prefix + "_left", object.left);
        archive.sync(prefix + "_shown", object.shown);
      }
    }
    archive.sync("line", line_);
    archive.sync("dot", dot_);
    archive.sync("sound_count", sound_count_);
    archive.sync("interrupt", interrupt_);
    archive.sync("level", level_);
    archive.sync("sounding", sounding_);
    archive.sync("plain", plain_);
  });
  if (archive.is_reading()) {
    line_ = std::clamp<std::int32_t>(line_, 0, kLines - 1);
    dot_ = std::clamp<std::int32_t>(dot_, 0, kLineClocks - 1);
    for (Object& object : objects_) {
      object.row = std::clamp<std::int32_t>(object.row, 0, kRows);
      object.shown = std::clamp<std::int32_t>(object.shown, 0, kRows - 1);
    }
  }
}

} // namespace vitrine::devices
