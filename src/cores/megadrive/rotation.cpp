// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/asic.sv, Copyright (c) 2026 krikzz

#include "cores/megadrive/rotation.h"

namespace vitrine::cores::megadrive {
namespace {

enum Register { kSize, kMapBase, kCells, kPicture, kOffset, kWidth, kHeight, kVector };

constexpr std::uint16_t kRepeat = 1;
constexpr std::uint16_t kLargeStamps = 2; // 32 by 32 dots
constexpr std::uint16_t kLargeMap = 4;    // 4096 by 4096
constexpr int kFraction = 11;
constexpr std::uint32_t kPlaceMask = 0xFFFFFF;
constexpr std::uint32_t kDotMask = 0x7FFFF;

} // namespace

std::uint16_t put_dots(std::uint16_t old, std::uint16_t dots, std::uint16_t mask, int priority) {
  if (priority != 0) {
    const std::uint16_t deciding = (priority & 1) != 0 ? old : dots;
    std::uint16_t full = 0;
    for (std::uint16_t nibble = 0xF000; nibble != 0; nibble = static_cast<std::uint16_t>(nibble >> 4)) {
      full = static_cast<std::uint16_t>(full | ((deciding & nibble) != 0 ? nibble : 0));
    }
    mask = static_cast<std::uint16_t>(mask & ((priority & 1) != 0 ? ~full : full));
  }
  return static_cast<std::uint16_t>((old & ~mask) | (dots & mask));
}

void Rotation::reset() {
  registers_ = {};
  vector_ = 0;
  state_ = kIdle;
}

std::uint16_t Rotation::read(int reg) const {
  constexpr std::array<std::uint16_t, 7> kBits = {0x0007, 0xFFE0, 0x001F, 0xFFF8, 0x003F, 0x01FF, 0x00FF};
  if (reg == kVector) {
    return static_cast<std::uint16_t>(vector_ >> 1 & 0xFFFE);
  }
  const auto value =
      static_cast<std::uint16_t>(registers_[static_cast<std::size_t>(reg)] & kBits[static_cast<std::size_t>(reg)]);
  return static_cast<std::uint16_t>(value | (reg == kSize && active() ? 0x8000 : 0));
}

void Rotation::write(int reg, std::uint16_t value) {
  registers_[static_cast<std::size_t>(reg)] = value;
  if (reg == kVector) {
    vector_ = static_cast<std::uint32_t>(value & 0xFFFE) << 1;
    if (!active()) {
      state_ = kLine;
      line_ = 0;
    }
  }
}

int Rotation::half() const {
  switch (state_) {
  case kX:
  case kY:
  case kDeltaX:
  case kDeltaY:
    return static_cast<int>(vector_ & 1);
  case kMap:
    return static_cast<int>(map_address() & 1);
  case kDot: {
    int nibble = 0;
    return static_cast<int>(dot_address(nibble) & 1);
  }
  case kWrite:
    return static_cast<int>(target_ >> 2 & 1);
  default:
    return -1;
  }
}

std::uint32_t Rotation::map_address() const {
  const bool large_stamps = (registers_[kSize] & kLargeStamps) != 0;
  const std::uint32_t shift = large_stamps ? 5 : 4;
  const std::uint32_t side = ((registers_[kSize] & kLargeMap) != 0 ? 12U : 8U) - shift; // of the map, in stamps
  const std::uint32_t mask = (1U << side) - 1;
  const std::uint32_t column = x_ >> (kFraction + shift) & mask;
  const std::uint32_t row = y_ >> (kFraction + shift) & mask;
  const std::uint32_t base = static_cast<std::uint32_t>(registers_[kMapBase]) << 1;
  const std::uint32_t inside = row << side | column;
  return ((base & ~((1U << (2 * side)) - 1)) | inside) % kWords;
}

// The stamp's dot after its turns and its mirroring.
std::uint32_t Rotation::dot_address(int& nibble) const {
  const bool turned = (stamp_ & 0x2000) != 0;
  const bool half_turned = (stamp_ & 0x4000) != 0;
  const bool mirrored = (stamp_ & 0x8000) != 0;
  const std::uint32_t from_x = x_ >> kFraction & 31;
  const std::uint32_t from_y = y_ >> kFraction & 31;
  std::uint32_t x = turned ? from_y : from_x;
  std::uint32_t y = turned ? from_x : from_y;
  if ((half_turned != turned) != (mirrored && !turned)) {
    x = 31 - x;
  }
  if (half_turned != (mirrored && turned)) {
    y = 31 - y;
  }
  nibble = static_cast<int>(3 - (x & 3)) * 4;
  if ((registers_[kSize] & kLargeStamps) != 0) {
    return (static_cast<std::uint32_t>(stamp_ & 0x7FC) << 6 | (x >> 3) << 6 | y << 1 | (x >> 2 & 1)) % kWords;
  }
  return (static_cast<std::uint32_t>(stamp_ & 0x7FF) << 6 | (x >> 3 & 1) << 5 | (y & 15) << 1 | (x >> 2 & 1)) % kWords;
}

int Rotation::dot() const {
  const bool large_map = (registers_[kSize] & kLargeMap) != 0;
  const std::uint32_t outside = (large_map ? 0x1000U : 0x1F00U) << kFraction;
  if ((registers_[kSize] & kRepeat) == 0 && ((x_ | y_) & outside) != 0) {
    return 0;
  }
  if ((stamp_ & ((registers_[kSize] & kLargeStamps) != 0 ? 0x7FC : 0x7FF)) == 0) {
    return 0; // the first stamp is always empty
  }
  int nibble = 0;
  const std::uint16_t word = memory_[dot_address(nibble)];
  return word >> nibble & 15;
}

bool Rotation::step(int priority) {
  const auto next_vector = [this] {
    const std::uint16_t value = memory_[vector_ % kWords];
    vector_ = (vector_ + 1) % kWords;
    return value;
  };
  switch (state_) {
  case kLine:
    target_ = (static_cast<std::uint32_t>(registers_[kPicture] & 0xFFF8) << 3 | (registers_[kOffset] & 0x3FU)) +
              static_cast<std::uint32_t>(line_) * 8;
    target_ &= kDotMask;
    left_ = registers_[kWidth] & 0x1FF;
    made_ = 0;
    state_ = kX;
    break;
  case kX:
    x_ = static_cast<std::uint32_t>(next_vector()) << 8;
    state_ = kY;
    break;
  case kY:
    y_ = static_cast<std::uint32_t>(next_vector()) << 8;
    state_ = kDeltaX;
    break;
  case kDeltaX:
    delta_x_ = next_vector();
    state_ = kDeltaY;
    break;
  case kDeltaY:
    delta_y_ = next_vector();
    state_ = kMap;
    break;
  case kMap:
    stamp_ = memory_[map_address()];
    if ((target_ & 3) == 0) {
      made_ = 0;
    }
    state_ = kDot;
    break;
  case kDot: {
    const std::uint32_t place = target_ & 3;
    const bool last = left_ <= 1;
    if (left_ != 0) {
      const int shift = static_cast<int>(3 - place) * 4;
      made_ = static_cast<std::uint16_t>((made_ & ~(15 << shift)) | dot() << shift);
      --left_;
    }
    const auto extended = [](std::uint16_t delta) {
      return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(delta)));
    };
    x_ = (x_ + extended(delta_x_)) & kPlaceMask;
    y_ = (y_ + extended(delta_y_)) & kPlaceMask;
    target_ = (target_ & ~3U) | ((target_ + 1) & 3);
    state_ = place == 3 || last ? kWrite : kMap;
    break;
  }
  case kWrite: {
    constexpr std::uint16_t kAll = 0xFFFF; // the line's ends are written as empty dots
    std::uint16_t& word = memory_[target_ >> 2];
    word = put_dots(word, made_, kAll, priority);
    const bool end_of_character = (target_ & 4) != 0;
    target_ ^= 4;
    if (end_of_character) {
      target_ = (target_ + (((registers_[kCells] & 0x1FU) + 1) << 6)) & kDotMask;
    }
    if (left_ != 0) {
      state_ = kMap;
      break;
    }
    ++line_;
    const std::uint16_t lines = registers_[kHeight] & 0xFF;
    registers_[kHeight] = static_cast<std::uint16_t>((registers_[kHeight] & 0xFF00) | ((lines - 1) & 0xFF));
    state_ = lines == 1 ? kIdle : kLine;
    break;
  }
  default:
    break;
  }
  return state_ == kIdle;
}

void Rotation::sync_state(emu::StateArchive& archive) {
  archive.section("rotation", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("vector", vector_);
    archive.sync("state", state_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("delta_x", delta_x_);
    archive.sync("delta_y", delta_y_);
    archive.sync("target", target_);
    archive.sync("left", left_);
    archive.sync("line", line_);
    archive.sync("stamp", stamp_);
    archive.sync("made", made_);
  });
}

} // namespace vitrine::cores::megadrive
