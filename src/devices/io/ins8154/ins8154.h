// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor's INS8154: two ports of eight lines, each an input or an output on its own, that can be
// written and read whole or a line at a time. Written from its data sheet; the strobed modes of port A and the chip's
// 128 bytes of RAM are left out (README.md).
class Ins8154 {
public:
  enum class Port : std::uint8_t { A, B };

  void reset();

  // Seven address lines. `a` and `b` are what is on the inputs.
  [[nodiscard]] std::uint8_t read(std::uint8_t address, std::uint8_t a, std::uint8_t b) const;
  void write(std::uint8_t address, std::uint8_t value);

  // The lines the chip drives, with those that are inputs high.
  [[nodiscard]] std::uint8_t output(Port port) const {
    const Lines& lines = lines_[static_cast<std::size_t>(port)];
    return static_cast<std::uint8_t>(lines.latch | ~lines.direction);
  }

  void sync_state(emu::StateArchive& archive);

private:
  struct Lines {
    std::uint8_t latch = 0;
    std::uint8_t direction = 0; // a one: an output
    [[nodiscard]] std::uint8_t level(std::uint8_t input) const {
      return static_cast<std::uint8_t>((latch & direction) | (input & ~direction));
    }
  };
  std::array<Lines, 2> lines_{};
};

} // namespace vitrine::devices
