// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// The undocumented commands: Mednafen, beetle-psx-libretro @ 942961947767fb672464ee785516cb47fbfe1af5
// mednafen/psx/gte.c
#include "devices/cpu/psx_gte/psx_gte.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace vitrine::devices {
namespace {

// Generate the 257 reciprocal seeds at compile time. Rounding the normalised
// denominator can reach the final entry (psx-spx GTE Division Inaccuracy).
constexpr auto kSeeds = [] {
  std::array<int, 257> seeds{};
  for (int i = 0; i <= 256; ++i) {
    seeds[static_cast<unsigned>(i)] = std::max(0x101, (0x40000 / (256 + i) + 1) / 2);
  }
  return seeds;
}();

} // namespace

std::int32_t PsxGte::number(unsigned index) const {
  return static_cast<std::int32_t>(regs_[index]);
}

std::int32_t PsxGte::half(unsigned base, unsigned element) const {
  return static_cast<std::int16_t>(regs_[base + element / 2] >> (16 * (element & 1)));
}

PsxGte::Vector PsxGte::vector(unsigned selector) const {
  if (selector == 3) {
    return {number(kIr1), number(kIr1 + 1), number(kIr1 + 2)};
  }
  const unsigned base = selector * 2;
  return {half(base, 0), half(base, 1), half(base, 2)};
}

std::uint32_t PsxGte::read(unsigned index) const {
  if (index == kSxyp) {
    return regs_[kSxy0 + 2];
  }
  if (index == kIrgb || index == kOrgb) {
    std::uint32_t packed = 0;
    for (unsigned i = 0; i < 3; ++i) {
      const auto channel = std::clamp(number(kIr1 + i) >> 7, 0, 31);
      packed |= static_cast<std::uint32_t>(channel) << (5 * i);
    }
    return packed;
  }
  return regs_[index];
}

void PsxGte::summarise() {
  // IR3, RGB and IR0 saturation are excluded from the summary bit.
  regs_[kFlag] &= 0x7ffff000;
  if ((regs_[kFlag] & 0x7f87e000) != 0) {
    regs_[kFlag] |= 0x80000000;
  }
}

void PsxGte::write(unsigned index, std::uint32_t value) {
  switch (index) {
  case 1: // VZ0..2
  case 3:
  case 5:
  case kIr0:
  case kIr1:
  case kIr1 + 1:
  case kIr1 + 2:
  case kRotation + 4:
  case kLight + 4:
  case kColour + 4:
  case kHeight: // H reads as signed through MFC2 but the divider uses all 16 bits unsigned.
  case kDqa:
  case kZsf3:
  case kZsf4:
    regs_[index] = static_cast<std::uint32_t>(static_cast<std::int16_t>(value));
    break;
  case kOtz:
  case kSz0:
  case kSz0 + 1:
  case kSz0 + 2:
  case kSz0 + 3:
    regs_[index] = value & 0xffff;
    break;
  case kSxyp:
    regs_[kSxy0] = regs_[kSxy0 + 1];
    regs_[kSxy0 + 1] = regs_[kSxy0 + 2];
    regs_[kSxy0 + 2] = value;
    break;
  case kIrgb:
    for (unsigned i = 0; i < 3; ++i) {
      regs_[kIr1 + i] = ((value >> (5 * i)) & 31) << 7;
    }
    break;
  case kLzcs:
    regs_[index] = value;
    regs_[kLzcr] = static_cast<unsigned>(std::countl_zero((value >> 31) != 0 ? ~value : value));
    break;
  case kLzcr:
  case kOrgb:
    break;
  case kFlag:
    regs_[index] = value;
    summarise();
    break;
  default:
    regs_[index] = value;
    break;
  }
}

std::int32_t PsxGte::limit(std::int64_t value, int low, int high, unsigned bit) {
  if (value < low || value > high) {
    regs_[kFlag] |= 1u << bit;
    return value < low ? low : high;
  }
  return static_cast<std::int32_t>(value);
}

std::int64_t PsxGte::accumulate(unsigned lane, std::int64_t value) {
  constexpr std::int64_t kSign = 1ll << 43;
  if (value >= kSign) {
    regs_[kFlag] |= 1u << (30 - lane);
  } else if (value < -kSign) {
    regs_[kFlag] |= 1u << (27 - lane);
  }
  // Sign extend the 44-bit partial sum before the next column is added.
  return ((value + kSign) & (2 * kSign - 1)) - kSign;
}

void PsxGte::scalar(std::int64_t value) {
  if (value > std::numeric_limits<std::int32_t>::max()) {
    regs_[kFlag] |= 1u << 16;
  } else if (value < std::numeric_limits<std::int32_t>::min()) {
    regs_[kFlag] |= 1u << 15;
  }
  regs_[kMac0] = static_cast<std::uint32_t>(value);
}

void PsxGte::result(unsigned lane, std::int64_t value, bool depth) {
  regs_[kMac1 + lane] = static_cast<std::uint32_t>(accumulate(lane, value) >> shift_);
  const auto mac = number(kMac1 + lane);
  if (depth) {
    // RTPS tests Z at fixed 12-bit precision for FLAG.22, even with SF clear.
    limit(value >> 12, -32768, 32767, 22);
    regs_[kIr1 + lane] = static_cast<std::uint32_t>(std::clamp(mac, minimum_, 32767));
  } else {
    regs_[kIr1 + lane] = static_cast<std::uint32_t>(limit(mac, minimum_, 32767, 24 - lane));
  }
}

std::int64_t PsxGte::transform(unsigned matrix, unsigned source, unsigned translation, bool project) {
  const auto input = vector(source);
  const int red = static_cast<int>(regs_[kRgb] & 255) * 16;
  const Vector special{-red, red, number(kIr0)};
  std::int64_t sum = 0;
  for (unsigned row = 0; row < 3; ++row) {
    sum = translation == 3 ? 0 : number(kTranslation + translation * 8 + row) * 4096ll;
    for (unsigned column = 0; column < 3; ++column) {
      int coefficient = half(kRotation + matrix * 8, row * 3 + column);
      if (matrix == 3) {
        // Undocumented matrix selection, psx-spx MVMVA.
        coefficient = row == 0 ? special[column] : half(kRotation, row * 2);
      }
      sum = accumulate(row, sum + coefficient * input[column]);
      if (translation == 2 && column == 0) {
        // Far colour selection discards the first partial product after testing its flags.
        limit(static_cast<std::int32_t>(sum >> shift_), -32768, 32767, 24 - row);
        sum = 0;
      }
    }
    result(row, sum, project && row == 2);
  }
  return sum;
}

std::int64_t PsxGte::quotient() {
  const unsigned height = regs_[kHeight] & 0xffff;
  const unsigned depth = regs_[kSz0 + 3];
  if (height >= depth * 2) {
    regs_[kFlag] |= 1u << 17;
    return 0x1ffff;
  }
  const int normalise = std::countl_zero(depth) - 16;
  const auto divisor = depth << normalise;
  const std::int64_t seed = kSeeds[(divisor - 0x7fc0) >> 7];
  const auto correction = (0x2000080 - divisor * seed) >> 8;
  const auto reciprocal = (128 + correction * seed) >> 8;
  // A rounded result of 20000h saturates without raising divide overflow.
  return std::min<std::int64_t>(0x1ffff, (((height << normalise) * reciprocal) + 32768) >> 16);
}

void PsxGte::project(unsigned vertex, bool last) {
  const auto depth = transform(0, vertex, 0, true) >> 12;
  for (unsigned i = 0; i < 3; ++i) {
    regs_[kSz0 + i] = regs_[kSz0 + i + 1];
  }
  regs_[kSz0 + 3] = static_cast<unsigned>(limit(depth, 0, 65535, 18));
  const auto scale = quotient();
  std::uint32_t screen = 0;
  for (unsigned axis = 0; axis < 2; ++axis) {
    const auto position = number(kOfx + axis) + number(kIr1 + axis) * scale;
    scalar(position);
    const auto coordinate = limit(position >> 16, -1024, 1023, 14 - axis);
    screen |= static_cast<std::uint32_t>(static_cast<std::uint16_t>(coordinate)) << (axis * 16);
  }
  write(kSxyp, screen);
  if (last) {
    const auto cue = number(kDqb) + number(kDqa) * scale;
    scalar(cue);
    regs_[kIr0] = static_cast<unsigned>(limit(cue >> 12, 0, 4096, 12));
  }
}

void PsxGte::push_colour() {
  auto colour = regs_[kRgb] & 0xff000000;
  for (unsigned i = 0; i < 3; ++i) {
    const auto channel = limit(number(kMac1 + i) >> 4, 0, 255, 21 - i);
    colour |= static_cast<unsigned>(channel) << (8 * i);
  }
  regs_[kRgb0] = regs_[kRgb0 + 1];
  regs_[kRgb0 + 1] = regs_[kRgb0 + 2];
  regs_[kRgb0 + 2] = colour;
}

void PsxGte::colour(unsigned op, unsigned vertex) {
  const bool normal = op == kNcs || op == kNct || op == kNccs || op == kNcct || op == kNcds || op == kNcdt;
  if (normal) {
    transform(1, vertex, 3); // Light matrix times surface normal.
  }
  if (normal || op == kCc || op == kCdp) {
    transform(2, 3, 1); // Colour matrix times light intensity plus background.
  }
  if (op == kNcs || op == kNct) {
    push_colour();
    return;
  }
  const auto rgb = regs_[op == kDpct ? kRgb0 : kRgb];
  for (unsigned i = 0; i < 3; ++i) {
    const std::int64_t channel = (rgb >> (8 * i)) & 255;
    const auto intensity = number(kIr1 + i);
    std::int64_t base = channel * intensity * 16;
    if (op == kDpcs || op == kDpct) {
      base = channel * 65536;
    } else if (op == kIntpl) {
      base = intensity * 4096ll;
    }
    if (op != kNccs && op != kNcct && op != kCc) {
      // The difference stage always allows negative values regardless of LM.
      const auto difference = accumulate(i, number(kFar + i) * 4096ll - base);
      const auto delta = limit(static_cast<std::int32_t>(difference >> shift_), -32768, 32767, 24 - i);
      base += delta * number(kIr0);
    }
    result(i, base);
  }
  push_colour();
}

unsigned PsxGte::command(std::uint32_t opcode) {
  unsigned op = opcode & 63;
  // Two that Sony didn't document do the same as others. The rest only clear the flags.
  if (op == 0) {
    op = kRtps;
  } else if (op == 0x1A) {
    op = kDcpl;
  }
  regs_[kFlag] = 0;
  shift_ = (opcode & 0x80000) != 0 ? 12 : 0; // SF
  minimum_ = (opcode & 0x400) != 0 ? 0 : -32768; // LM
  unsigned clocks = 1;
  switch (op) {
  case kRtpt:
    project(0, false);
    project(1, false);
    project(2, true);
    clocks = 23;
    break;
  case kRtps:
    project(0, true);
    clocks = 15;
    break;
  case kNclip: {
    std::int64_t area = 0;
    for (unsigned i = 0; i < 3; ++i) {
      const auto dy = half(kSxy0 + (i + 1) % 3, 1) - half(kSxy0 + (i + 2) % 3, 1);
      area += static_cast<std::int64_t>(half(kSxy0 + i, 0)) * dy;
    }
    scalar(area);
    clocks = 8;
    break;
  }
  case kAvsz3:
  case kAvsz4: {
    std::int64_t sum = op == kAvsz4 ? number(kSz0) : 0;
    sum += number(kSz0 + 1) + number(kSz0 + 2) + number(kSz0 + 3);
    const auto scaled = sum * number(op == kAvsz4 ? kZsf4 : kZsf3);
    scalar(scaled);
    regs_[kOtz] = static_cast<unsigned>(limit(scaled >> 12, 0, 65535, 18));
    clocks = op == kAvsz4 ? 6 : 5;
    break;
  }
  case kMvmva:
    transform((opcode >> 17) & 3, (opcode >> 15) & 3, (opcode >> 13) & 3);
    clocks = 8;
    break;
  case kOp: {
    const auto input = vector(3);
    for (unsigned i = 0; i < 3; ++i) {
      const auto j = (i + 1) % 3;
      const auto k = (i + 2) % 3;
      result(i, half(kRotation, j * 4) * input[k] - half(kRotation, k * 4) * input[j]);
    }
    clocks = 6;
    break;
  }
  case kSqr:
  case kGpf:
  case kGpl:
    for (unsigned i = 0; i < 3; ++i) {
      const auto input = number(kIr1 + i);
      const std::int64_t base = op == kGpl ? number(kMac1 + i) * (1ll << shift_) : 0;
      result(i, base + input * (op == kSqr ? input : number(kIr0)));
    }
    if (op != kSqr) {
      push_colour();
    }
    clocks = 5;
    break;
  case kNct:
  case kNcct:
  case kNcdt:
  case kDpct:
    colour(op, 0);
    colour(op, 1);
    colour(op, 2);
    clocks = op == kNct ? 30 : op == kNcct ? 39 : op == kNcdt ? 44 : 17;
    break;
  case kDpcs:
  case kIntpl:
  case kNcds:
  case kCdp:
  case kNccs:
  case kCc:
  case kNcs:
  case kDcpl:
    colour(op, 0);
    clocks = op == kNcds ? 19 : op == kCdp ? 13 : op == kNccs ? 17 : op == kCc ? 11 : op == kNcs ? 14 : 8;
    break;
  }
  summarise();
  return clocks;
}

void PsxGte::sync_state(emu::StateArchive& archive) {
  archive.section("PsxGte", 1, [&] {
    archive.sync_array("regs", std::span(regs_));
  });
}

} // namespace vitrine::devices
