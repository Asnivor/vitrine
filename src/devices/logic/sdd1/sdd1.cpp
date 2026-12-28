// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/sdd1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/logic/sdd1/sdd1.h"

#include "common/mirrored.h"

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kMegabyte = 0x100000;

// How the length of the codes follows what has happened.
struct State {
  std::uint8_t length;
  std::uint8_t after_run;
  std::uint8_t after_miss;
};
constexpr std::array<State, 33> kStates = {
    {{0, 25, 25}, {0, 2, 1},   {0, 3, 1},   {0, 4, 2},   {0, 5, 3},   {1, 6, 4},   {1, 7, 5},
     {1, 8, 6},   {1, 9, 7},   {2, 10, 8},  {2, 11, 9},  {2, 12, 10}, {2, 13, 11}, {3, 14, 12},
     {3, 15, 13}, {3, 16, 14}, {3, 17, 15}, {4, 18, 16}, {4, 19, 17}, {5, 20, 18}, {5, 21, 19},
     {6, 22, 20}, {6, 23, 21}, {7, 24, 22}, {7, 24, 23}, {0, 26, 1},  {1, 27, 2},  {2, 28, 4},
     {3, 29, 8},  {4, 30, 12}, {5, 31, 16}, {6, 32, 18}, {7, 24, 22}}};

} // namespace

void Sdd1::reset() {
  channels_ = {};
  chosen_ = wanted_ = 0;
  blocks_ = {0, 1, 2, 3};
  unpacking_ = false;
  begin(0);
}

// ---- the registers ----

void Sdd1::watch_dma(unsigned number, std::uint8_t value) {
  Channel& channel = channels_[number >> 4 & 7];
  const unsigned part = number & 15;
  if (part >= 2 && part <= 4) {
    const unsigned shift = (part - 2) * 8;
    channel.address = (channel.address & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift;
  } else if (part == 5) {
    channel.size = static_cast<std::uint16_t>((channel.size & 0xFF00) | value);
  } else if (part == 6) {
    channel.size = static_cast<std::uint16_t>((channel.size & 0x00FF) | value << 8);
  }
}

std::uint8_t Sdd1::read_register(unsigned number) const {
  switch (number & 15) {
  case 0:
    return chosen_;
  case 1:
    return wanted_;
  case 4:
  case 5:
  case 6:
  case 7:
    return blocks_[number & 3];
  default:
    return rom_at(0x4800 | (number & 15));
  }
}

void Sdd1::write_register(unsigned number, std::uint8_t value) {
  constexpr std::uint8_t kBlockBits = 0x8F;
  switch (number & 15) {
  case 0:
    chosen_ = value;
    break;
  case 1:
    wanted_ = value;
    break;
  case 4:
  case 5:
  case 6:
  case 7:
    blocks_[number & 3] = value & kBlockBits;
    break;
  default:
    break;
  }
}

// ---- the ROM ----

std::uint8_t Sdd1::rom_at(std::uint32_t place) const {
  return rom_.empty() ? std::uint8_t{0} : rom_[mirrored(place, rom_.size())];
}
std::uint8_t Sdd1::read_block(std::uint32_t address) const {
  return rom_at((blocks_[address / kMegabyte & 3] & 15U) * kMegabyte + address % kMegabyte);
}

std::uint8_t Sdd1::peek(std::uint32_t address) const {
  constexpr std::uint32_t kUpper = 0x400000;
  constexpr std::uint32_t kFast = 0x800000;
  constexpr std::uint32_t kSecond = 0x200000;
  if ((address & kUpper) != 0) {
    return read_block(address);
  }
  // The banks from 20h and from A0h can show the same as those before.
  if ((blocks_[(address & kFast) != 0 ? 3 : 1] & 0x80) != 0) {
    address &= ~kSecond;
  }
  return rom_at((address & 0x3F0000) >> 1 | (address & 0x7FFF));
}

std::uint8_t Sdd1::read(std::uint32_t address) {
  constexpr std::uint32_t kUpper = 0x400000;
  const unsigned on = chosen_ & wanted_;
  if ((address & kUpper) == 0 || on == 0) {
    return peek(address);
  }
  for (std::size_t number = 0; number < channels_.size(); ++number) {
    Channel& channel = channels_[number];
    if ((on >> number & 1) == 0 || channel.address != address) { // the address stands still in such a transfer
      continue;
    }
    if (!unpacking_) {
      begin(address);
      unpacking_ = true;
    }
    const std::uint8_t value = unpack();
    if (--channel.size == 0) {
      unpacking_ = false;
      wanted_ = static_cast<std::uint8_t>(wanted_ & ~(1U << number));
    }
    return value;
  }
  return peek(address);
}

// ---- unpacking ----

void Sdd1::begin(std::uint32_t address) {
  constexpr std::array<std::uint8_t, 4> kFirstPlanes = {1, 7, 3, 0};
  const std::uint8_t head = read_block(address);
  at_ = address;
  bit_at_ = 4;
  runs_ = {};
  guesses_ = {};
  planes_ = head >> 6;
  contexts_ = head >> 4 & 3;
  plane_ = kFirstPlanes[planes_];
  count_ = 0;
  before_.fill(0);
  second_due_ = false;
  second_ = 0;
}

// The next code: one bit off for a whole run, or one on and `length` more.
std::uint8_t Sdd1::code_word(unsigned length) {
  unsigned word = static_cast<unsigned>(read_block(at_)) << bit_at_ & 0xFF;
  ++bit_at_;
  if ((word & 0x80) != 0) {
    word |= static_cast<unsigned>(read_block(at_ + 1)) >> (9 - bit_at_);
    bit_at_ = static_cast<std::uint8_t>(bit_at_ + length);
  }
  if ((bit_at_ & 8) != 0) {
    ++at_;
    bit_at_ &= 7;
  }
  return static_cast<std::uint8_t>(word);
}

void Sdd1::next_run(unsigned length) {
  Run& run = runs_[length];
  const unsigned word = code_word(length);
  if ((word & 0x80) == 0) {
    run.left = static_cast<std::uint8_t>(1U << length);
    return;
  }
  // The bits behind the first, turned round and inverted, are how many come before the miss.
  run.miss = true;
  unsigned left = 0;
  for (unsigned bit = 0; bit < length; ++bit) {
    left |= (~word >> (6 - bit) & 1U) << bit;
  }
  run.left = static_cast<std::uint8_t>(left);
}

unsigned Sdd1::guessed_bit(unsigned context) {
  Guess& guess = guesses_[context];
  const State& state = kStates[guess.state];
  Run& run = runs_[state.length];
  if (run.over()) {
    next_run(state.length);
  }
  const unsigned guessed = guess.bit;
  const bool miss = run.left == 0;
  if (miss) {
    run.miss = false;
  } else {
    --run.left;
  }
  if (run.over()) {
    if (miss && guess.state < 2) {
      guess.bit ^= 1;
    }
    guess.state = miss ? state.after_miss : state.after_run;
  }
  return miss ? guessed ^ 1U : guessed;
}

unsigned Sdd1::next_bit() {
  constexpr std::array<unsigned, 4> kAbove = {0x1C0, 0x180, 0x0C0, 0x180}; // the dots of the row before
  constexpr std::array<unsigned, 4> kBeside = {1, 1, 1, 3};
  const bool character = (count_ & 0x7F) == 0; // sixteen rows of eight dots in two planes
  switch (planes_) {
  case 0:
    plane_ ^= 1;
    break;
  case 1:
    plane_ ^= 1;
    if (character) {
      plane_ = (plane_ + 2) & 7;
    }
    break;
  case 2:
    plane_ ^= 1;
    if (character) {
      plane_ ^= 2;
    }
    break;
  default:
    plane_ = count_ & 7;
    break;
  }
  std::uint16_t& before = before_[plane_];
  const unsigned bit =
      guessed_bit((plane_ & 1U) << 4 | (before & kAbove[contexts_]) >> 5 | (before & kBeside[contexts_]));
  before = static_cast<std::uint16_t>(before << 1 | bit);
  ++count_;
  return bit;
}

std::uint8_t Sdd1::unpack() {
  unsigned first = 0;
  if (planes_ == 3) { // a byte for each dot
    for (unsigned bit = 0; bit < 8; ++bit) {
      first |= next_bit() << bit;
    }
    return static_cast<std::uint8_t>(first);
  }
  if (second_due_) {
    second_due_ = false;
    return second_;
  }
  unsigned second = 0;
  for (int dot = 0; dot < 8; ++dot) {
    first = first << 1 | next_bit();
    second = second << 1 | next_bit();
  }
  second_ = static_cast<std::uint8_t>(second);
  second_due_ = true;
  return static_cast<std::uint8_t>(first);
}

void Sdd1::sync_state(emu::StateArchive& archive) {
  archive.section("sdd1", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync("address", channel.address);
      archive.sync("size", channel.size);
    }
    archive.sync("chosen", chosen_);
    archive.sync("wanted", wanted_);
    archive.sync_array("blocks", std::span(blocks_));
    archive.sync("unpacking", unpacking_);
    archive.sync("at", at_);
    archive.sync("bit_at", bit_at_);
    for (Run& run : runs_) {
      archive.sync("left", run.left);
      archive.sync("miss", run.miss);
    }
    for (Guess& guess : guesses_) {
      archive.sync("state", guess.state);
      archive.sync("bit", guess.bit);
      guess.state = guess.state < kStates.size() ? guess.state : std::uint8_t{0};
      guess.bit &= 1;
    }
    archive.sync("planes", planes_);
    archive.sync("contexts", contexts_);
    archive.sync("plane", plane_);
    archive.sync("count", count_);
    archive.sync_array("before", std::span(before_));
    archive.sync("second_due", second_due_);
    archive.sync("second", second_);
    bit_at_ &= 7;
    planes_ &= 3;
    contexts_ &= 3;
    plane_ &= 7;
  });
}

} // namespace vitrine::devices
