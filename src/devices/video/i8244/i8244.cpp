// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/video/i8244.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors. Written anew: spans of dots, and objects that go on until the
// chip has seen their end.

#include "devices/video/i8244/i8244.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kBlankLine = 242;
constexpr int kBlankDot = 366;
constexpr int kStatusDot = 225; // where the horizontal status goes up

// The control register's bits.
constexpr int kStrobe = 1;
constexpr int kSoundInterrupt = 2;
constexpr int kGrid = 3;
constexpr int kExternalInterrupt = 4;
constexpr int kObjects = 5;
constexpr int kGridDots = 6;
constexpr int kWideBars = 7;

// The status register's.
constexpr std::uint8_t kSoundEvent = 0x04;
constexpr std::uint8_t kBlankEvent = 0x08;
constexpr std::uint8_t kExternalEvent = 0x40;
constexpr std::uint8_t kOverlapEvent = 0x80;

// The collision register's: the sprites have the low four bits, and in the map a bit eight higher if they are doubled.
constexpr std::uint8_t kVerticalBar = 0x10;
constexpr std::uint8_t kHorizontalBar = 0x20;
constexpr std::uint8_t kExternal = 0x40;
constexpr std::uint8_t kCharacter = 0x80;

constexpr std::uint8_t kBright = 8;
constexpr std::uint8_t kNobody = 0xFF;

constexpr std::array<std::uint8_t, 512> kShapes = {
#include "devices/video/i8244/i8244_characters.inl"
};

// The groups' coordinates and the registers from A0h are there more than once.
constexpr std::uint8_t real_address(std::uint8_t address) {
  if ((address & 0xC2) == 0x40) {
    return static_cast<std::uint8_t>(address & ~0x0C);
  }
  if ((address & 0xE0) == 0xA0) {
    return static_cast<std::uint8_t>(address & ~0x10);
  }
  return address;
}

// Registers that nothing is behind.
constexpr bool missing(std::uint8_t address) {
  return (address < 0x10 && (address & 3) == 3) || address == 0xA6 || (address >= 0xAB && address < 0xC0) ||
         (address >= 0xC0 && (address & 0x0F) >= (address >= 0xE0 ? 10 : 9)) || address >= 0xF0;
}

// The first register of a character: Y, X, the shape's address and the colour.
constexpr std::size_t single_at(std::size_t single) { return 0x10 + 4 * single; }
constexpr std::size_t group_at(std::size_t group) { return 0x40 + 0x10 * group; }

} // namespace

I8244::I8244(Kind kind)
    : timing_(kind == Kind::Pal ? Timing{456, 313, 312, 454, 414} : Timing{455, 263, 0, 453, 413}), kind_(kind) {
  reset();
}

void I8244::reset() {
  registers_.fill(0);
  dot_ = 0;
  line_ = 0;
  character_on_.fill(false);
  sprite_on_.fill(false);
  sprite_line_.fill(0);
  events_ = 0;
  collisions_ = 0;
  held_x_ = 0;
  held_y_ = 0;
  interrupt_ = false;
  sound_prescaler_ = 0;
  sound_shifts_ = 0;
  sound_due_ = false;
  sound_written_ = false;
  sound_high_ = false;
  begin_line();
}

// ---- time ----

I8244::Span I8244::run(int dots) {
  const Span span{line_, dot_, std::min(dot_ + dots, timing_.dots)};
  if (line_ < kHeight && span.from < kWidth) {
    draw(span.from, std::min(span.to, kWidth));
  }
  if (line_ == kBlankLine && span.from < kBlankDot - 1 && span.to >= kBlankDot - 1) {
    begin_blank();
  }
  if (span.from < kBlankDot && span.to >= kBlankDot) {
    clock_sound();
  }
  dot_ = span.to;
  if (dot_ == timing_.dots) {
    end_line();
    dot_ = 0;
    line_ = line_ + 1 == timing_.lines ? 0 : line_ + 1;
    begin_line();
  }
  return span;
}

void I8244::begin_blank() {
  events_ |= kBlankEvent;
  interrupt_ = true;
  character_on_.fill(false);
  sprite_on_.fill(false);
}

void I8244::begin_line() {
  objects_.fill(0);
  character_.fill(kNobody);
  if (!control(kObjects) || line_ >= kBlankLine) {
    return;
  }
  constexpr int kFirstOnNtsc = 14;
  const auto begins = [&](std::size_t at) {
    return registers_[at] == line_ && (kind_ == Kind::Pal || line_ >= kFirstOnNtsc);
  };
  for (std::size_t single = 0; single < kSingles; ++single) {
    character_on_[single] = character_on_[single] || begins(single_at(single));
  }
  for (std::size_t group = 0; group < kGroups; ++group) {
    character_on_[kSingles + group] = character_on_[kSingles + group] || begins(group_at(group));
  }
  for (std::size_t sprite = 0; sprite < kSprites; ++sprite) {
    if (registers_[4 * sprite] == line_) {
      sprite_on_[sprite] = true;
      sprite_line_[sprite] = 0;
    }
  }
}

// A character is over before a row whose address ends in 7, the empty one; a group goes by its last. While the display
// is off the end isn't seen, and the rows go on into the next shape.
void I8244::end_line() {
  const bool sees = control(kObjects);
  if ((line_ & 1) != 0 && sees) {
    for (std::size_t character = 0; character < kCharacters; ++character) {
      const std::size_t at =
          character < kSingles ? single_at(character) : group_at(character - kSingles) + 0x0C; // its last character
      if (((registers_[at + 2] + line_ / 2 + 1) & 7) == 7) {
        character_on_[character] = false;
      }
    }
  }
  for (std::size_t sprite = 0; sprite < kSprites; ++sprite) {
    constexpr std::uint8_t kDouble = 4;
    const int lines = kSpriteRows * ((registers_[4 * sprite + 2] & kDouble) != 0 ? 4 : 2);
    if (sprite_on_[sprite] && ++sprite_line_[sprite] >= lines) {
      sprite_line_[sprite] = 0;
      sprite_on_[sprite] = !sees;
    }
  }
}

bool I8244::vertical_blank() const {
  const int end = timing_.vertical_blank_end;
  if (line_ == kBlankLine) {
    return dot_ >= kBlankDot - 1;
  }
  return line_ == end ? dot_ <= kBlankDot - 1 : line_ > kBlankLine && (end == 0 || line_ < end);
}

bool I8244::horizontal_blank() const { return dot_ >= kBlankDot && dot_ < timing_.horizontal_blank_end; }

// The line counter goes on at the burst gate, and is cleared before the first line's blanking.
int I8244::beam_y() const {
  constexpr int kMost = 263;
  const int line = line_ == 0 && dot_ < kBlankDot ? timing_.lines : line_;
  return std::min(line + (dot_ >= timing_.burst_gate ? 1 : 0), kMost);
}

// ---- the registers ----

std::uint8_t I8244::status() const {
  const bool horizontal = dot_ >= kStatusDot && dot_ < timing_.burst_gate && beam_y() <= kBlankLine;
  return static_cast<std::uint8_t>(events_ | (registers_[kControl] & 1 << kStrobe) | (horizontal ? 1 : 0));
}

std::uint8_t I8244::peek(std::uint8_t address) const {
  address = real_address(address);
  switch (address) {
  case kStatus:
    return status();
  case kCollision:
    return collisions_;
  case kBeamY:
    return control(kStrobe) ? static_cast<std::uint8_t>(beam_y() & 0xFF) : held_y_;
  case kBeamX:
    return control(kStrobe) ? static_cast<std::uint8_t>(beam_x()) : held_x_;
  default:
    break;
  }
  constexpr std::uint8_t kSpritesEnd = 0x10;
  const bool write_only =
      (address < kSpritesEnd && (address & 3) == 2) || address == kColour || (address >= kShift && address < kSound);
  const bool taken = (address < 0x80 && control(kObjects)) || (address >= kHorizontalBars && control(kGrid));
  return write_only || taken || missing(address) ? std::uint8_t{0} : registers_[address];
}

std::uint8_t I8244::read(std::uint8_t address) {
  const std::uint8_t value = peek(address);
  address = real_address(address);
  if (address == kStatus) {
    events_ = 0;
    interrupt_ = false;
  } else if (address == kCollision) {
    collisions_ = 0;
  }
  return value;
}

void I8244::write(std::uint8_t address, std::uint8_t value) {
  address = real_address(address);
  if ((address < 0x80 && control(kObjects)) || (address >= kHorizontalBars && control(kGrid)) || missing(address) ||
      address == kStatus || address == kBeamY || address == kBeamX) {
    return;
  }
  if (address < 0x80 && (address & 3) == 3) {
    value &= 0x0F;
  } else if (address >= 0x10 && address < 0x80 && (address & 3) == 0) {
    value &= 0xFE;
  } else if (address >= kHorizontalBars + 0x10 && address < kVerticalBars) {
    value &= 0x01;
  } else if (address == kSound) {
    value &= 0xBF;
  } else if (address == kControl && control(kStrobe) && (value & 1 << kStrobe) == 0) {
    held_x_ = static_cast<std::uint8_t>(beam_x());
    held_y_ = static_cast<std::uint8_t>(beam_y() & 0xFF);
  } else if (address >= kShift && address < kSound) {
    sound_written_ = true;
  }
  registers_[address] = value;
}

// ---- the picture ----

void I8244::draw(int from, int to) {
  const std::uint8_t colour = registers_[kColour];
  const auto ground = static_cast<std::uint8_t>((colour >> 5 & 1) | (colour >> 3 & 2) | (colour >> 1 & 4));
  std::fill(row_.begin() + from, row_.begin() + to, ground);
  if (control(kGrid)) {
    draw_grid(from, to);
  }
  if (control(kObjects) && line_ <= kBlankLine) {
    draw_characters(from, to);
    for (std::size_t sprite = kSprites; sprite-- > 0;) {
      if (sprite_on_[sprite]) {
        draw_sprite(sprite, from, to);
      }
    }
  }
  if (registers_[kCollision] != 0) {
    find_neighbours(from, to);
  }
}

// Nine bars across in nine rows, and ten down in eight. Where a row and a column meet is a dot of its own.
void I8244::draw_grid(int from, int to) {
  constexpr int kTop = 24;
  constexpr int kLeft = 26;
  constexpr int kPitchX = 32;
  constexpr int kPitchY = 24;
  constexpr int kThick = 3;
  constexpr int kDot = 4;
  constexpr int kColumns = 9;
  constexpr int kRows = 8;
  const int row = (line_ - kTop) / kPitchY;
  if (line_ < kTop || row > kRows) {
    return;
  }
  if ((line_ - kTop) % kPitchY < kThick) {
    for (int column = 0; column < kColumns; ++column) {
      const std::size_t at = kHorizontalBars + static_cast<std::size_t>(column);
      if (((registers_[at + 0x10] << 8 | registers_[at]) >> row & 1) != 0) {
        draw_grid_part(kLeft + column * kPitchX, kPitchX + kDot, kHorizontalBar, from, to);
      }
    }
    for (int column = 0; column <= kColumns && control(kGridDots); ++column) {
      draw_grid_part(kLeft + column * kPitchX, kDot, kHorizontalBar, from, to);
    }
  }
  for (int column = 0; column <= kColumns && row < kRows; ++column) {
    if ((registers_[kVerticalBars + static_cast<std::size_t>(column)] >> row & 1) != 0) {
      draw_grid_part(kLeft + column * kPitchX, control(kWideBars) ? kPitchX : kDot, kVerticalBar, from, to);
    }
  }
}

void I8244::draw_grid_part(int x, int width, std::uint8_t kind, int from, int to) {
  const std::uint8_t colour = registers_[kColour];
  const auto grid = static_cast<std::uint8_t>((colour >> 2 & 1) | (colour & 2) | (colour << 2 & 4) | (colour >> 3 & 8));
  const int end = std::min(x + width, to);
  for (int dot = std::max(x, from); dot < end; ++dot) {
    row_[static_cast<std::size_t>(dot)] = grid;
    objects_[static_cast<std::size_t>(dot)] |= kind;
  }
}

void I8244::draw_characters(int from, int to) {
  constexpr int kGroupPitch = 32;
  for (std::size_t group = kGroups; group-- > 0;) {
    if (!character_on_[kSingles + group]) {
      continue;
    }
    const std::size_t first = group_at(group);
    for (std::size_t part = 0; part < 4; ++part) {
      const int x = (registers_[first + 1] + 5) * 2 + static_cast<int>(part) * kGroupPitch;
      draw_character(first + 4 * part, static_cast<int>(first + 4 * part), x, from, to);
    }
  }
  for (std::size_t single = kSingles; single-- > 0;) {
    if (character_on_[single]) {
      const std::size_t at = single_at(single);
      draw_character(at, static_cast<int>(at), (registers_[at + 1] + 5) * 2, from, to);
    }
  }
}

void I8244::draw_character(std::size_t at, int order, int x, int from, int to) {
  constexpr int kWide = 16;
  if (x >= to || x + kWide <= from) {
    return;
  }
  const std::uint8_t attributes = registers_[at + 3];
  const auto address =
      static_cast<std::size_t>(((attributes & 1) << 8) + registers_[at + 2] + line_ / 2) % kShapes.size();
  const std::uint8_t shape = kShapes[address];
  const auto colour = static_cast<std::uint8_t>(kBright | (attributes >> 1 & 7));
  for (int dot = std::max(x, from); dot < std::min(x + kWide, to); ++dot) {
    const auto place = static_cast<std::size_t>(dot);
    // Two characters at one place upset the chip. That it says so is all there is of it here.
    if (order < character_[place] && character_[place] != kNobody) {
      events_ |= kOverlapEvent;
      if ((objects_[place] & kCharacter) != 0) {
        continue;
      }
    } else {
      character_[place] = static_cast<std::uint8_t>(order);
    }
    if ((shape >> (7 - (dot - x) / 2) & 1) == 0) {
      continue;
    }
    if ((registers_[kCollision] & objects_[place]) != 0) {
      collisions_ |= kCharacter;
    }
    if ((registers_[kCollision] & kCharacter) != 0) {
      collisions_ |= static_cast<std::uint8_t>(objects_[place] & 0xFF);
    }
    objects_[place] |= kCharacter;
    row_[place] = colour;
  }
}

void I8244::draw_sprite(std::size_t sprite, int from, int to) {
  const std::uint8_t attributes = registers_[4 * sprite + 2];
  const bool twice = (attributes & 4) != 0;
  const int size = twice ? 4 : 2;
  const int row = sprite_line_[sprite] / size;
  if (row >= kSpriteRows) {
    return;
  }
  const std::uint8_t shape = registers_[0x80 + kSpriteRows * sprite + static_cast<std::size_t>(row)];
  // Half a dot to the right: always, in the even rows, or in the odd ones
  const int shift = (attributes & 3) == 1   ? 1
                    : (attributes & 3) == 2 ? (~row & 1)
                    : (attributes & 3) == 3 ? (row & 1)
                                            : 0;
  const int x = (registers_[4 * sprite + 1] + 5) * 2 + shift * size / 2;
  const auto colour = static_cast<std::uint8_t>(kBright | (attributes >> 3 & 7));
  const auto mask = static_cast<std::uint8_t>(1u << sprite);
  const auto marks = static_cast<std::uint16_t>(twice ? mask << 8 | mask : mask);
  for (int dot = std::max(x, from); dot < std::min(x + 8 * size, to); ++dot) {
    if ((shape >> ((dot - x) / size) & 1) == 0) {
      continue;
    }
    const auto place = static_cast<std::size_t>(dot);
    if ((registers_[kCollision] & objects_[place]) != 0) {
      collisions_ |= mask;
    }
    if ((registers_[kCollision] & mask) != 0) {
      collisions_ |= static_cast<std::uint8_t>(objects_[place] & 0xFF);
    }
    objects_[place] |= marks;
    row_[place] = colour;
  }
}

// Two things side by side count as well, if the right one is a character, or a small sprite beside the grid.
void I8244::find_neighbours(int from, int to) {
  constexpr std::uint8_t kSpritesAndGrid = 0x3F;
  constexpr std::uint8_t kBars = kVerticalBar | kHorizontalBar;
  const std::uint8_t wanted = registers_[kCollision];
  for (int dot = std::max(from, 1); dot < to; ++dot) {
    const std::uint16_t left = objects_[static_cast<std::size_t>(dot - 1)];
    const std::uint16_t here = objects_[static_cast<std::size_t>(dot)];
    if ((here & kCharacter) != 0) {
      collisions_ |= (wanted & left & kSpritesAndGrid) != 0 ? kCharacter : std::uint8_t{0};
      collisions_ |= static_cast<std::uint8_t>((wanted & kCharacter) != 0 ? left & kSpritesAndGrid : 0);
    }
    const auto small = static_cast<std::uint8_t>(here & 0x0F & ~(here >> 8));
    collisions_ |= (wanted & left & kBars) != 0 ? small : std::uint8_t{0};
    collisions_ |= static_cast<std::uint8_t>((wanted & small) != 0 ? left & kBars : 0);
  }
}

void I8244::external_object(int x) {
  const auto here = static_cast<std::uint8_t>(objects_[static_cast<std::size_t>(x)] & 0xFF);
  if (here != 0) {
    if (control(kExternalInterrupt)) {
      interrupt_ = true;
      events_ |= kExternalEvent;
    }
    if ((here & registers_[kCollision]) != 0) {
      collisions_ |= kExternal;
    }
  }
  if ((registers_[kCollision] & kExternal) != 0) {
    collisions_ |= here;
  }
}

// ---- the sound ----

// A ring of 24 bits, a step each 16 lines or each 4. The last bit is what is heard. For noise the bit that comes round
// is mixed with another, and goes into the middle too. A write to the ring holds it for a line.
void I8244::clock_sound() {
  constexpr std::uint8_t kFast = 0x20;
  constexpr std::uint8_t kNoise = 0x10;
  constexpr std::uint8_t kSteps = 24;
  ++sound_prescaler_;
  const int mask = (registers_[kSound] & kFast) != 0 ? 3 : 15;
  if ((sound_prescaler_ & mask) == 0) {
    sound_due_ = true;
  }
  if (sound_written_) {
    sound_written_ = false;
    sound_shifts_ = 0;
    return;
  }
  if (!sound_due_) {
    return;
  }
  sound_due_ = false;
  std::uint32_t ring = static_cast<std::uint32_t>(registers_[kShift]) << 16 |
                       static_cast<std::uint32_t>(registers_[kShift + 1]) << 8 | registers_[kShift + 2];
  sound_high_ = (ring & 1) != 0;
  std::uint32_t back = ring & 1;
  ring >>= 1;
  if ((registers_[kSound] & kNoise) != 0) {
    back ^= ring >> 4 & 1;
    ring = (ring & ~0x8000u) | back << 15;
  }
  ring |= back << 23;
  registers_[kShift] = static_cast<std::uint8_t>(ring >> 16 & 0xFF);
  registers_[kShift + 1] = static_cast<std::uint8_t>(ring >> 8 & 0xFF);
  registers_[kShift + 2] = static_cast<std::uint8_t>(ring & 0xFF);
  if (++sound_shifts_ == kSteps) {
    sound_shifts_ = 0;
    if (control(kSoundInterrupt)) {
      events_ |= kSoundEvent;
      interrupt_ = true;
    }
  }
}

void I8244::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("dot", dot_);
    archive.sync("line", line_);
    archive.sync_array("character_on", std::span(character_on_));
    archive.sync_array("sprite_on", std::span(sprite_on_));
    archive.sync_array("sprite_line", std::span(sprite_line_));
    archive.sync_array("row", std::span(row_));
    archive.sync_array("objects", std::span(objects_));
    archive.sync_array("character", std::span(character_));
    archive.sync("events", events_);
    archive.sync("collisions", collisions_);
    archive.sync("held_x", held_x_);
    archive.sync("held_y", held_y_);
    archive.sync("interrupt", interrupt_);
    archive.sync("sound_prescaler", sound_prescaler_);
    archive.sync("sound_shifts", sound_shifts_);
    archive.sync("sound_due", sound_due_);
    archive.sync("sound_written", sound_written_);
    archive.sync("sound_high", sound_high_);
  });
}

} // namespace vitrine::devices
