// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, David Viens (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/arcadia/arcadia_v.cpp, arcadia_a.cpp (the registers, the objects' places,
// the noise) Modifications: Copyright (C) 2026 Vitrine contributors: see s2637.h.

#include "devices/video/s2637/s2637.h"

#include "devices/video/s2637/font.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The memory, whose second half is at 200h.
constexpr std::size_t kPlaces = 0xF0; // down and across for each object
constexpr std::size_t kTop = 0xFC;
constexpr std::size_t kPitch = 0xFD;
constexpr std::size_t kVolume = 0xFE;
constexpr std::size_t kFetches = 0xFF;
constexpr std::size_t kSecondHalf = 0x100;

// The chip's own, from 180h.
constexpr std::size_t kShapes = 0x40;  // bytes of them, from 180h
constexpr std::size_t kColours = 0x78; // four, for writing only
constexpr std::size_t kCharacterHits = 0x7C;
constexpr std::size_t kObjectHits = 0x7D;
constexpr std::size_t kPots = 0x7E;

constexpr std::uint8_t kBeforeRows = 0x0F; // fetches_ that aren't a row's
constexpr std::uint8_t kAfterRows = 0x0D;

constexpr unsigned kObjectBits = 0x0F;
constexpr std::uint8_t kCharacterBit = 0x10;
constexpr unsigned kColour = 7;
constexpr std::uint8_t kBlocks = 0xC0; // in a row's first column: blocks from here
constexpr std::uint8_t kLetters = 0x40;
constexpr std::uint16_t kNoiseStart = 0x0F0;

// The blocks: a character of three by two, each square a bit.
constexpr unsigned block_row(unsigned character, int row) {
  const unsigned bits = row < 4 ? character : character >> 3;
  return ((bits & 1) != 0 ? 0x03u : 0u) | ((bits & 2) != 0 ? 0x1Cu : 0u) | ((bits & 4) != 0 ? 0xE0u : 0u);
}

} // namespace

void S2637::reset() {
  ram_.fill(0);
  registers_.fill(0);
  registers_[kCharacterHits] = registers_[kObjectHits] = 0xFF;
  shown_.fill(0);
  places_.fill(0);
  row_.fill(0);
  layers_.fill(0);
  colours_.fill(0);
  picture_.fill(kColour);
  converted_.fill(0xFF);
  line_ = height_ - 1;
  dot_ = kLineClocks - 1;
  top_ = 1;
  sound_count_ = 0;
  noise_ = kNoiseStart;
  fetches_ = kAfterRows;
  shift_ = 0;
  board_ = holding_ = inverted_ = tone_ = crackle_ = sounding_ = false;
}

std::uint8_t S2637::peek(std::uint16_t address) const {
  const std::size_t low = address & 0xFFu;
  if ((address & 0x100) == 0) {
    const bool second = (address & 0x200) != 0;
    return !second && low == kFetches ? static_cast<std::uint8_t>(0xF0 | fetches_)
                                      : ram_[second ? kSecondHalf + low : low];
  }
  if (selects(address)) {
    return 0xFF;
  }
  const std::size_t index = low - 0x80;
  if (index >= kPots) {
    return vertical_reset() ? converted_[index - kPots] : std::uint8_t{0xFF};
  }
  return index < kShapes || index >= kCharacterHits ? registers_[index] : std::uint8_t{0xFF};
}

std::uint8_t S2637::read(std::uint16_t address) {
  const std::uint8_t value = peek(address);
  if ((address & 0x180) == 0x180) {
    if (const std::size_t index = address & 0x7Fu; index == kCharacterHits || index == kObjectHits) {
      registers_[index] = 0xFF; // which clears it
    }
  }
  return value;
}

void S2637::write(std::uint16_t address, std::uint8_t value) {
  if ((address & 0x100) == 0) {
    ram_[((address & 0x200) != 0 ? kSecondHalf : 0u) + (address & 0xFFu)] = value;
  } else if (!selects(address)) {
    if (const std::size_t index = address & 0x7Fu; index < kShapes || (index >= kColours && index < kCharacterHits)) {
      registers_[index] = value;
    }
  }
}

bool S2637::tick() {
  if (line_ < height_ && dot_ < kWidth) {
    draw_dot(static_cast<std::size_t>(dot_));
  }
  if (++dot_ < kLineClocks) {
    return false;
  }
  dot_ = 0;
  line_ = line_ + 1 == lines_ ? 0 : line_ + 1;
  clock_sound();
  begin_line();
  return true;
}

void S2637::begin_line() {
  holding_ = false;
  if (line_ >= height_) {
    if (line_ == height_) {
      fetches_ = kAfterRows;
      converted_ = pots_[(shown_[1] & 0x40) != 0 ? 1 : 0];
    }
    return;
  }
  if (line_ == 0) {
    begin_picture();
  }
  const int since = line_ - top_;
  const int all = fetches_ == kAfterRows ? 0 : rows() * row_height();
  if (since < -1 || since >= all) {
    // Above and below the rows the colours are the program's at once
    std::copy_n(registers_.begin() + kColours, shown_.size(), shown_.begin());
  }
  layers_.fill(0);
  colours_.fill(shown_[1] & kColour);
  if (since >= 0 && since < all) {
    put_characters(since);
  } else if (since >= all) {
    fetches_ = kAfterRows;
  }
  put_objects();
  // A row's characters are fetched in the line before it, once that has its own
  if (const int next = since + 1; next >= 0 && next < all && next % row_height() == 0) {
    fetch_row(next / row_height());
  }
}

// The first fetch, for what the whole picture keeps.
void S2637::begin_picture() {
  registers_[kCharacterHits] = registers_[kObjectHits] = 0xFF;
  std::copy_n(ram_.begin() + kPlaces, places_.size(), places_.begin());
  std::copy_n(registers_.begin() + kColours, shown_.size(), shown_.begin());
  top_ = std::max(1, 0xFF - int{ram_[kTop]});
  fetches_ = kBeforeRows;
  holding_ = true;
}

void S2637::fetch_row(int row) {
  const bool second = row >= kRowsOfAField;
  const int within = row % kRowsOfAField;
  const std::size_t from = (second ? kSecondHalf : 0) + static_cast<std::size_t>(within) * kColumns;
  std::copy_n(ram_.begin() + static_cast<std::ptrdiff_t>(from), kColumns, row_.begin());
  shift_ = static_cast<std::uint8_t>(ram_[kVolume] >> 5);
  board_ = (ram_[kPitch] & 0x80) != 0;
  fetches_ = static_cast<std::uint8_t>(within);
  holding_ = true;
}

void S2637::put_characters(int line) {
  const int dot_row = (line % row_height()) * 8 / row_height();
  bool blocks = (shown_[0] & 0x80) != 0;
  if (row_[0] == kBlocks) {
    blocks = true;
  } else if (row_[0] == kLetters) {
    blocks = false;
  }
  for (std::size_t column = 0; column < kColumns; ++column) {
    const unsigned value = row_[column];
    const unsigned character = value & 0x3F;
    unsigned bits = 0;
    if (blocks) {
      bits = block_row(character, dot_row);
    } else if (character < s2637::kFixedCharacters) {
      bits = s2637::kFont[character][static_cast<std::size_t>(dot_row)];
    } else {
      bits = registers_[(character - s2637::kFixedCharacters) * 8 + static_cast<std::size_t>(dot_row)];
    }
    unsigned colour = 0;
    unsigned ground = 0;
    if (board_) {
      colour = ((value & 0x40) != 0 ? shown_[1] : shown_[0]) >> 3;
      ground = (value & 0x80) != 0 ? shown_[1] : shown_[0];
    } else {
      colour = ((value >> 5) & 6u) | ((shown_[1] >> 3) & 1u);
      ground = shown_[1];
    }
    for (std::size_t dot = 0; dot < 8; ++dot) {
      const std::size_t x = static_cast<std::size_t>(kLeft) + shift_ + column * 8 + dot;
      const bool lit = ((bits << dot) & 0x80) != 0;
      layers_[x] = lit ? kCharacterBit : std::uint8_t{0};
      colours_[x] = static_cast<std::uint8_t>((lit ? colour : ground) & kColour);
    }
  }
}

void S2637::put_objects() {
  constexpr int kUnderTheFirstCharacter = 43; // the place across that is the characters' first dot
  constexpr std::array<std::uint8_t, kObjects> kShort = {0x80, 0x40, 0x80, 0x40};
  for (std::size_t index = 0; index < kObjects; ++index) {
    const int repeats = (shown_[index < 2 ? 3 : 2] & kShort[index]) != 0 ? 1 : 2;
    const int row = line_ - (0x100 - int{places_[2 * index]});
    if (row < 0 || row >= 8 * repeats) {
      continue;
    }
    const unsigned bits = registers_[index * 8 + static_cast<std::size_t>(row / repeats)];
    const int left = int{places_[2 * index + 1]} - kUnderTheFirstCharacter + kLeft;
    for (int dot = 0; dot < 8; ++dot) {
      if (const int x = left + dot; ((bits << dot) & 0x80) != 0 && x >= 0 && x < kWidth) {
        layers_[static_cast<std::size_t>(x)] |= static_cast<std::uint8_t>(1u << index);
      }
    }
  }
}

void S2637::draw_dot(std::size_t dot) {
  const unsigned layers = layers_[dot];
  const unsigned objects = layers & kObjectBits;
  unsigned colour = colours_[dot];
  if (objects != 0) {
    // Those that overlap let through only the light that all of them have
    const std::array<unsigned, kObjects> colours = {unsigned{shown_[3]} >> 3, shown_[3], unsigned{shown_[2]} >> 3,
                                                    shown_[2]};
    colour = 0;
    for (std::size_t index = 0; index < kObjects; ++index) {
      colour |= ((objects >> index) & 1) != 0 ? colours[index] : 0u;
    }
    if ((layers & kCharacterBit) != 0) {
      registers_[kCharacterHits] &= static_cast<std::uint8_t>(~objects);
    }
    if ((objects & (objects - 1)) != 0) {
      constexpr std::array<std::uint8_t, 6> kPairs = {0b0011, 0b0101, 0b1001, 0b0110, 0b1010, 0b1100};
      for (std::size_t pair = 0; pair < kPairs.size(); ++pair) {
        if ((objects & kPairs[pair]) == kPairs[pair]) {
          registers_[kObjectHits] &= static_cast<std::uint8_t>(~(1u << pair));
        }
      }
    }
  }
  colour ^= inverted_ ? kColour : 0u;
  picture_[static_cast<std::size_t>(line_) * kWidth + dot] = static_cast<std::uint8_t>(colour & kColour);
}

// Half a wave has as many lines as the register says and one more, and a new value waits for the next half. The noise
// is a shift register of nine bits that goes on at the same pace.
void S2637::clock_sound() {
  if (sound_count_ > 0) {
    --sound_count_;
    return;
  }
  const int pitch = ram_[kPitch] & 0x7F;
  sound_count_ = pitch;
  sounding_ = pitch != 0;
  if (!sounding_) {
    noise_ = kNoiseStart;
    return;
  }
  tone_ = !tone_;
  crackle_ = (noise_ & 1) != 0;
  const unsigned in = (noise_ ^ (noise_ >> 4)) & 1u;
  noise_ = static_cast<std::uint16_t>((noise_ >> 1) | (in << 8));
}

int S2637::level() const {
  const unsigned volume = ram_[kVolume];
  const bool tone = (volume & 0x08) != 0;
  const bool noise = (volume & 0x10) != 0;
  const bool high = (tone || noise) && (!tone || tone_) && (!noise || crackle_);
  return sounding_ && high ? static_cast<int>(volume & 7) : 0;
}

void S2637::sync_state(emu::StateArchive& archive, std::string_view name) {
  archive.section(name, 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync_array("places", std::span(places_));
    archive.sync_array("row", std::span(row_));
    archive.sync_array("layers", std::span(layers_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("picture", std::span(picture_));
    archive.sync_array("pots0", std::span(pots_[0]));
    archive.sync_array("pots1", std::span(pots_[1]));
    archive.sync_array("converted", std::span(converted_));
    archive.sync("line", line_);
    archive.sync("dot", dot_);
    archive.sync("top", top_);
    archive.sync("sound_count", sound_count_);
    archive.sync("noise", noise_);
    archive.sync("fetches", fetches_);
    archive.sync("shift", shift_);
    archive.sync("board", board_);
    archive.sync("holding", holding_);
    archive.sync("inverted", inverted_);
    archive.sync("tone", tone_);
    archive.sync("crackle", crackle_);
    archive.sync("sounding", sounding_);
  });
  if (archive.is_reading()) {
    line_ = std::clamp<std::int32_t>(line_, 0, lines_ - 1);
    dot_ = std::clamp<std::int32_t>(dot_, 0, kLineClocks - 1);
    shift_ &= 7;
  }
}

} // namespace vitrine::devices
