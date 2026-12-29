// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisammu.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::lisa {

// The Lisa's memory management: 128 segments of 128 KB in each of four contexts, and for each a place in memory, a
// length and a kind. Context 0 is the supervisor's. In setup mode, which a reset turns on, the processor sees the boot
// ROM and the segments' own registers instead, and with address line 14 high, context 0's segments.
class Mmu {
public:
  enum class Space : std::uint8_t {
    kFault,    // a bus error
    kRam,
    kIo,
    kSpecial,  // the boot ROM and the registers
  };
  struct Place {
    Space space;
    std::uint32_t address;
  };

  void reset();

  [[nodiscard]] Place translate(std::uint32_t address, bool supervisor, bool write) const;

  void set_setup(bool on) { setup_ = on; }
  // The context that users see, a bit at a time.
  void set_context_bit(int bit, bool on);
  [[nodiscard]] bool setup() const { return setup_; }
  [[nodiscard]] int context() const { return context_; }

  // The registers of the segment that a special address is in, in the context chosen: its origin in pages of 512
  // bytes, or its kind (bits 11 to 8) and limit.
  [[nodiscard]] std::uint16_t read_register(std::uint32_t address) const;
  void write_register(std::uint32_t address, std::uint16_t value, std::uint16_t mask);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kSegments = 128;
  static constexpr std::size_t kContexts = 4;
  static constexpr std::uint16_t kRegisterBits = 0x0fff;  // of the sixteen

  [[nodiscard]] std::size_t slot(std::uint32_t address) const;

  std::array<std::uint16_t, kSegments * kContexts> origins_{};
  std::array<std::uint16_t, kSegments * kContexts> limits_{};
  std::uint8_t context_ = 0;
  bool setup_ = true;
};

} // namespace vitrine::cores::lisa
