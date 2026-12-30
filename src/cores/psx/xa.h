// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::psx {

// The drive decodes a sector at a time. The SPU consumes one stereo
// pair per sample clock, even for a mono XA stream.
class Xa {
public:
  using Stereo = std::array<int, 2>;
  void decode(std::span<const std::uint8_t, 2352> sector);
  void reset();
  unsigned available() const { return count_; }
  Stereo sample();
  void sync_state(emu::StateArchive& archive);

private:
  void push(Stereo pair);
  int predict(unsigned side, int residual, unsigned filter);

  std::array<int, 2> last_{}, older_{};
  std::array<std::int16_t, 64> history_{};
  std::array<std::int16_t, 32768> fifo_{};
  unsigned phase_ = 0, cursor_ = 0, head_ = 0, count_ = 0;
};

} // namespace vitrine::cores::psx
