// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::psx {

class Mdec {
public:
  void control(unsigned value);
  void write(unsigned word);
  unsigned read();
  unsigned status() const;
  unsigned destination(unsigned address) const;
  void advance(unsigned clocks);
  void sync_state(emu::StateArchive& archive);

private:
  using Block = std::array<int, 64>;
  unsigned depth() const { return (command_ >> 27) & 3; }
  unsigned words() const;
  void consume(unsigned code);
  void transform();
  void pack();
  void emit(unsigned word);

  std::array<std::uint8_t, 128> quant_{};
  std::array<std::int16_t, 64> scale_{};
  Block coefficients_{}, cr_{}, cb_{};
  std::array<std::uint16_t, 128> input_{};
  std::array<std::uint32_t, 128> output_{};
  unsigned in_ = 0, queued_ = 0, out_ = 0, ready_ = 0;
  unsigned command_ = 0, control_ = 0, remaining_ = 0, written_ = 0;
  unsigned block_ = 4, index_ = 64, factor_ = 0, delay_ = 0;
  unsigned consumed_ = 0;
  unsigned staged_ = 0, visible_ = 4;
  bool prefetched_ = false;
};

} // namespace vitrine::cores::psx
