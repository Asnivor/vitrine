// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/spc7110/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/logic/spc7110/spc7110.h"

#include "common/mirrored.h"

#include <algorithm>

namespace vitrine::devices {

// ---- the unpacker ----

namespace {

constexpr unsigned kWhole = 0x100;
constexpr unsigned kHalf = 0x55;

// How likely the less likely bit is, and the state after the more likely one and after the other.
struct State {
  std::uint8_t chance;
  std::array<std::uint8_t, 2> next;
};
constexpr std::array<State, 53> kStates = {
    {{0x5A, {1, 1}},   {0x25, {2, 6}},   {0x11, {3, 8}},   {0x08, {4, 10}},  {0x03, {5, 12}},  {0x01, {5, 15}},
     {0x5A, {7, 7}},   {0x3F, {8, 19}},  {0x2C, {9, 21}},  {0x20, {10, 22}}, {0x17, {11, 23}}, {0x11, {12, 25}},
     {0x0C, {13, 26}}, {0x09, {14, 28}}, {0x07, {15, 29}}, {0x05, {16, 31}}, {0x04, {17, 32}}, {0x03, {18, 34}},
     {0x02, {5, 35}},  {0x5A, {20, 20}}, {0x48, {21, 39}}, {0x3A, {22, 40}}, {0x2E, {23, 42}}, {0x26, {24, 44}},
     {0x1F, {25, 45}}, {0x19, {26, 46}}, {0x15, {27, 25}}, {0x11, {28, 26}}, {0x0E, {29, 26}}, {0x0B, {30, 27}},
     {0x09, {31, 28}}, {0x08, {32, 29}}, {0x07, {33, 30}}, {0x05, {34, 31}}, {0x04, {35, 33}}, {0x04, {36, 33}},
     {0x03, {37, 34}}, {0x02, {38, 35}}, {0x02, {5, 36}},  {0x58, {40, 39}}, {0x4D, {41, 47}}, {0x43, {42, 48}},
     {0x3B, {43, 49}}, {0x34, {44, 50}}, {0x2E, {45, 51}}, {0x29, {46, 44}}, {0x25, {24, 45}}, {0x56, {48, 47}},
     {0x4F, {49, 47}}, {0x47, {50, 48}}, {0x41, {51, 49}}, {0x3C, {52, 50}}, {0x37, {43, 51}}}};

// A colour comes to the front of a list of sixteen.
std::uint64_t to_front(std::uint64_t list, unsigned color) {
  constexpr unsigned kBits = 4;
  std::uint64_t behind = ~std::uint64_t{15};
  for (unsigned at = 0; at < 64; at += kBits, behind <<= kBits) {
    if ((list >> at & 15) == color) {
      return (list & behind) | (list << kBits & ~behind) | color;
    }
  }
  return list;
}

} // namespace

void Spc7110Unpacker::begin(unsigned mode, std::uint32_t at) {
  contexts_ = {};
  planes_ = static_cast<std::uint8_t>(1U << std::min(mode, 2U));
  begun_ = false;
  at_ = at;
  bits_ = 8;
  range_ = kWhole;
  input_ = 0;
  output_ = 0;
  dots_ = 0;
  colors_ = 0xFEDCBA9876543210;
}

// The dots to the left, above, and above to the left say what is likely.
void Spc7110Unpacker::begin_dot() {
  likely_ = colors_;
  alike_ = 0;
  if (planes_ == 1) {
    return;
  }
  const unsigned mask = planes_ == 2 ? 3 : 15;
  const auto left = static_cast<unsigned>(dots_ >> (planes_ == 2 ? 2 : 0)) & mask;
  const auto above = static_cast<unsigned>(dots_ >> (planes_ == 2 ? 14 : 28)) & mask;
  const auto corner = static_cast<unsigned>(dots_ >> (planes_ == 2 ? 16 : 32)) & mask;
  if (left != above || above != corner) {
    alike_ = above == corner ? 1 : left == corner ? 2 : left == above ? 3 : 4;
  }
  colors_ = to_front(colors_, left);
  likely_ = to_front(to_front(to_front(likely_, corner), above), left);
}

unsigned Spc7110Unpacker::find_bit(unsigned dot, unsigned plane) {
  const unsigned bit = 1U << (planes_ > 1 ? plane : dot & 3);
  const unsigned before = (bit - 1) & output_;
  unsigned set = 0;
  if (planes_ == 1) {
    set = dot >= 4 ? 1 : 0;
  } else if (planes_ == 2 || (plane >= 2 && before <= 1)) {
    set = alike_;
  }
  Context& context = contexts_[set][bit + before - 1];
  const State& state = kStates[context.state];
  const unsigned rest = range_ - state.chance;
  const unsigned unlikely = input_ >= rest << 8 ? 1 : 0;
  output_ = static_cast<std::uint8_t>(output_ << 1 | (unlikely ^ context.swapped));
  if (unlikely == 0) {
    range_ = static_cast<std::uint16_t>(rest);
  } else {
    range_ = state.chance;
    input_ = static_cast<std::uint16_t>(input_ - (rest << 8));
  }
  unsigned shifts = 0;
  for (; range_ < kWhole / 2; range_ = static_cast<std::uint16_t>(range_ << 1)) {
    context.state = state.next[unlikely];
    ++shifts;
  }
  if (unlikely != 0 && state.chance > kHalf) {
    context.swapped ^= 1;
  }
  return shifts;
}

void Spc7110Unpacker::end_dot() {
  unsigned index = output_ & ((1U << planes_) - 1);
  if (planes_ == 1) {
    index ^= static_cast<unsigned>(dots_ >> 15) & 1;
  }
  dots_ = dots_ << planes_ | (likely_ >> (4 * index) & 15);
}

std::uint32_t Spc7110Unpacker::row() const {
  std::uint32_t row = 0;
  for (unsigned dot = 0; dot < 8; ++dot) {
    for (unsigned plane = 0; plane < planes_; ++plane) {
      row |= static_cast<std::uint32_t>(dots_ >> (dot * planes_ + plane) & 1) << ((planes_ - 1 - plane) * 8 + dot);
    }
  }
  return row;
}

void Spc7110Unpacker::sync_state(emu::StateArchive& archive) {
  for (auto& set : contexts_) {
    for (Context& context : set) {
      archive.sync("state", context.state);
      archive.sync("swapped", context.swapped);
      context.state = context.state < kStates.size() ? context.state : std::uint8_t{0};
      context.swapped &= 1;
    }
  }
  archive.sync("planes", planes_);
  archive.sync("begun", begun_);
  archive.sync("at", at_);
  archive.sync("bits", bits_);
  archive.sync("range", range_);
  archive.sync("input", input_);
  archive.sync("output", output_);
  archive.sync("dots", dots_);
  archive.sync("colors", colors_);
  planes_ = planes_ == 1 || planes_ == 2 ? planes_ : std::uint8_t{4};
  range_ = std::max<std::uint16_t>(range_, kWhole / 2);
}

// ---- the chip ----

void Spc7110::reset() {
  numbers_.fill(0);
  numbers_[0x32] = 1;
  numbers_[0x33] = 2;
  unpacking_left_ = product_left_ = quotient_left_ = 0;
  mode_ = 0;
  from_ = 0;
  unpacker_.begin(0, 0);
  character_.fill(0);
  offset_ = 0;
}

void Spc7110::run(int clocks) {
  const auto pass = [clocks](int& left) {
    const bool was = left > 0;
    left = std::max(left - clocks, 0);
    return was && left == 0;
  };
  if (pass(unpacking_left_)) {
    begin_unpacking();
  }
  if (pass(product_left_)) {
    multiply();
  }
  if (pass(quotient_left_)) {
    divide();
  }
}

void Spc7110::put(unsigned number, unsigned bytes, std::uint32_t value) {
  for (; bytes != 0; --bytes, value >>= 8) {
    numbers_[number++] = static_cast<std::uint8_t>(value);
  }
}

// ---- the memories ----

std::uint8_t Spc7110::read_data(std::uint32_t address) const {
  constexpr std::uint32_t kMegabyte = 0x100000;
  constexpr std::uint32_t kUpper = 0x400000;
  const unsigned size = numbers_[0x34] & 3;
  if (data_.empty() || (size != 3 && (address & kUpper) != 0)) {
    return 0;
  }
  return data_[mirrored(address & ((kMegabyte << size) - 1), data_.size())];
}

std::uint8_t Spc7110::read_rom(std::uint32_t address) const {
  constexpr std::uint32_t kMegabyte = 0x100000;
  const std::uint32_t block = address / kMegabyte & 3;
  const std::uint32_t place = address % kMegabyte;
  if (!program_.empty() && (block == 0 || (block == 1 && (numbers_[0x34] & 4) != 0))) {
    return program_[mirrored(block * kMegabyte + place, program_.size())];
  }
  return read_data((numbers_[0x30 + block] & 7U) * kMegabyte + place);
}

std::uint8_t Spc7110::read_ram(std::uint32_t place) const {
  return (numbers_[0x30] & 0x80) == 0 || ram_.empty() ? std::uint8_t{0} : ram_[mirrored(place, ram_.size())];
}
void Spc7110::write_ram(std::uint32_t place, std::uint8_t value) {
  if ((numbers_[0x30] & 0x80) != 0 && !ram_.empty()) {
    ram_[mirrored(place, ram_.size())] = value;
  }
}

// ---- the registers ----

std::uint8_t Spc7110::read_register(unsigned number) {
  number &= 0x3F;
  switch (number) {
  case 0x00:
    put(0x09, 2, word(0x09) - 1);
    return read_unpacked();
  case 0x08:
    return 0;
  case 0x10: {
    const std::uint8_t value = numbers_[0x10];
    step_port();
    return value;
  }
  case 0x1A:
    adjust_port(3);
    return 0;
  default:
    return numbers_[number];
  }
}

void Spc7110::write_register(unsigned number, std::uint8_t value) {
  constexpr int kUnpackingTime = 21;
  constexpr int kProductTime = 31;
  constexpr int kQuotientTime = 41;
  number &= 0x3F;
  switch (number) {
  case 0x00:
  case 0x08:
  case 0x0C: // whether characters are ready
  case 0x0D:
  case 0x0E:
  case 0x0F:
  case 0x10:
  case 0x19:
  case 0x1A:
  case 0x1B:
  case 0x1C:
  case 0x1D:
  case 0x1E:
  case 0x1F:
  case 0x28: // results
  case 0x29:
  case 0x2A:
  case 0x2B:
  case 0x2C:
  case 0x2D:
  case 0x2F: // whether it calculates
    return;
  case 0x0B:
    value &= 0x03;
    break;
  case 0x18:
    value &= 0x7F;
    break;
  case 0x2E:
    value &= 0x01;
    break;
  case 0x30:
    value &= 0x87;
    break;
  case 0x31:
  case 0x32:
  case 0x33:
  case 0x34:
    value &= 0x07;
    break;
  default:
    if (number > 0x34) {
      return;
    }
    break;
  }
  numbers_[number] = value;
  switch (number) {
  case 0x04:
    find_entry();
    break;
  case 0x06:
    numbers_[0x0C] &= 0x7F;
    unpacking_left_ = kUnpackingTime;
    break;
  case 0x13:
  case 0x18:
    fill_port();
    break;
  case 0x14:
    adjust_port(1);
    break;
  case 0x15:
    if ((numbers_[0x18] & 2) != 0) {
      fill_port();
    }
    adjust_port(2);
    break;
  case 0x25:
    numbers_[0x2F] |= 0x81;
    product_left_ = kProductTime;
    break;
  case 0x27:
    numbers_[0x2F] |= 0x80;
    quotient_left_ = kQuotientTime;
    break;
  default:
    break;
  }
}

// ---- characters ----

// A table in the data says where they are, and how many planes they have.
void Spc7110::find_entry() {
  const std::uint32_t entry = three(0x01) + numbers_[0x04] * 4U;
  mode_ = read_data(entry) & 3;
  from_ = static_cast<std::uint32_t>(read_data(entry + 1)) << 16 |
          static_cast<std::uint32_t>(read_data(entry + 2)) << 8 | read_data(entry + 3);
}

void Spc7110::unpack() {
  unpacker_.next([this](std::uint32_t at) { return read_data(at & 0xFFFFFF); });
}

void Spc7110::begin_unpacking() {
  if (mode_ == 3) {
    return;
  }
  unpacker_.begin(mode_, from_);
  unpack();
  for (unsigned skipped = (numbers_[0x0B] & 2) != 0 ? word(0x05) : 0; skipped != 0; --skipped) {
    unpack();
  }
  numbers_[0x0C] |= 0x80;
  offset_ = 0;
}

std::uint8_t Spc7110::read_unpacked() {
  if ((numbers_[0x0C] & 0x80) == 0) {
    return 0;
  }
  const std::size_t planes = unpacker_.planes();
  if (offset_ == 0) {
    for (std::size_t line = 0; line < 8; ++line) {
      const std::uint32_t row = unpacker_.row();
      if (planes == 1) {
        character_[line] = static_cast<std::uint8_t>(row);
      }
      for (std::size_t plane = 0; planes > 1 && plane < planes; ++plane) {
        character_[plane / 2 * 16 + line * 2 + plane % 2] = static_cast<std::uint8_t>(row >> (plane * 8));
      }
      for (unsigned steps = (numbers_[0x0B] & 1) != 0 ? numbers_[0x07] : 1; steps != 0; --steps) {
        unpack();
      }
    }
  }
  const std::uint8_t value = character_[offset_];
  offset_ = static_cast<std::uint8_t>((offset_ + 1U) & (8 * planes - 1));
  return value;
}

// ---- the data's port ----

std::uint32_t Spc7110::adjustment() const {
  const unsigned value = word(0x14);
  return (numbers_[0x18] & 8) != 0 ? static_cast<std::uint32_t>(static_cast<std::int16_t>(value)) : value;
}

void Spc7110::fill_port() {
  const std::uint32_t adjust = (numbers_[0x18] & 2) != 0 ? adjustment() : 0;
  numbers_[0x10] = read_data((three(0x11) + adjust) & 0xFFFFFF);
}

void Spc7110::step_port() {
  const std::uint8_t how = numbers_[0x18];
  std::uint32_t step = (how & 1) != 0 ? word(0x16) : 1;
  if ((how & 4) != 0) {
    step = static_cast<std::uint32_t>(static_cast<std::int16_t>(step));
  }
  if ((how & 0x10) != 0) {
    put(0x14, 2, adjustment() + step);
  } else {
    put(0x11, 3, three(0x11) + step);
  }
  fill_port();
}

// The adjustment is added to the address at one of three occasions, or at none.
void Spc7110::adjust_port(unsigned when) {
  if (numbers_[0x18] >> 5 == when) {
    put(0x11, 3, three(0x11) + adjustment());
    fill_port();
  }
}

// ---- sums ----

void Spc7110::multiply() {
  const unsigned first = word(0x24);
  const unsigned second = word(0x20);
  const std::uint32_t product =
      (numbers_[0x2E] & 1) != 0
          ? static_cast<std::uint32_t>(static_cast<std::int16_t>(first) * static_cast<std::int16_t>(second))
          : first * second;
  put(0x28, 4, product);
  numbers_[0x2F] &= 0x7F;
}

void Spc7110::divide() {
  std::uint32_t quotient = 0;
  std::uint32_t rest = four(0x20);
  const unsigned divisor = word(0x26);
  if (divisor != 0 && (numbers_[0x2E] & 1) != 0) {
    const std::int64_t dividend = static_cast<std::int32_t>(rest);
    const std::int64_t by = static_cast<std::int16_t>(divisor);
    quotient = static_cast<std::uint32_t>(dividend / by);
    rest = static_cast<std::uint32_t>(dividend % by);
  } else if (divisor != 0) {
    quotient = rest / divisor;
    rest %= divisor;
  }
  put(0x28, 4, quotient);
  put(0x2C, 2, rest);
  numbers_[0x2F] &= 0x7F;
}

void Spc7110::sync_state(emu::StateArchive& archive) {
  archive.section("spc7110", 1, [&] {
    archive.sync_array("numbers", std::span(numbers_));
    archive.sync("unpacking_left", unpacking_left_);
    archive.sync("product_left", product_left_);
    archive.sync("quotient_left", quotient_left_);
    archive.sync("mode", mode_);
    archive.sync("from", from_);
    unpacker_.sync_state(archive);
    archive.sync_array("character", std::span(character_));
    archive.sync("offset", offset_);
    mode_ &= 3;
    offset_ %= character_.size();
  });
}

} // namespace vitrine::devices
