// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// PlayStation COP2, from psx-spx Geometry Transformation Engine. Each command
// produces its register results together and returns the number of CPU clocks
// until another COP2 access may observe them. The R3000 handles that interlock.
class PsxGte {
public:
  void sync_state(emu::StateArchive& archive);
  std::uint32_t read(unsigned index) const;
  void write(unsigned index, std::uint32_t value);
  unsigned command(std::uint32_t opcode);

private:
  enum Register : unsigned {
    kRgb = 6, kOtz, kIr0, kIr1, kSxy0 = 12, kSxyp = 15, kSz0, kRgb0 = 20,
    kMac0 = 24, kMac1, kIrgb = 28, kOrgb, kLzcs, kLzcr,
    kRotation, kTranslation = 37, kLight = 40, kBackground = 45, kColour = 48,
    kFar = 53, kOfx = 56, kOfy, kHeight, kDqa, kDqb, kZsf3, kZsf4, kFlag
  };
  enum Operation : unsigned {
    kRtps = 1, kNclip = 6, kOp = 12, kDpcs = 16, kIntpl, kMvmva, kNcds, kCdp, kNcdt = 22,
    kNccs = 27, kCc, kNcs = 30, kNct = 32, kSqr = 40, kDcpl, kDpct, kAvsz3 = 45, kAvsz4,
    kRtpt = 48, kGpf = 61, kGpl, kNcct
  };

  using Vector = std::array<std::int32_t, 3>;
  std::int32_t number(unsigned index) const;
  std::int32_t half(unsigned base, unsigned element) const;
  Vector vector(unsigned selector) const;
  void summarise();
  std::int32_t limit(std::int64_t value, int low, int high, unsigned bit);
  std::int64_t accumulate(unsigned lane, std::int64_t value);
  void scalar(std::int64_t value);
  void result(unsigned lane, std::int64_t value, bool depth = false);
  std::int64_t transform(unsigned matrix, unsigned source, unsigned translation, bool project = false);
  std::int64_t quotient();
  void project(unsigned vertex, bool last);
  void push_colour();
  void colour(unsigned op, unsigned vertex);

  std::array<std::uint32_t, 64> regs_{};
  unsigned shift_ = 0;
  int minimum_ = 0;
};

} // namespace vitrine::devices
