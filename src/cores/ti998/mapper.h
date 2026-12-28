// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/998board.cpp (the mapper: its entries, its files and its flags)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::ti998 {

// TI's "Amigo": sixteen entries, one for each 4K of the processor's addresses. An entry is a 24-bit address, to which
// the place within the 4K is added, and three bits that forbid writing, executing and reading. The entries go to and
// from a file in the static RAM, of which there are eight, all sixteen at once.
class Mapper {
public:
  static constexpr int kFileBytes = 64;
  static constexpr int kLoadCycles = kFileBytes; // the processor is held for a cycle a byte

  void power_on() { *this = {}; }

  [[nodiscard]] std::uint32_t physical(std::uint16_t address) const {
    return (entries_[address >> kPageBits] + (address & kOffset)) & kPhysical;
  }
  // Whether an entry allows the access. If not, the flag for it is set, which asks for an interrupt until it is read.
  bool allows(std::uint16_t address, bool writing) {
    const auto forbidden = static_cast<std::uint8_t>(entries_[address >> kPageBits] >> kFlagShift);
    const std::uint8_t kind = writing ? kNoWrite : kNoRead;
    violations_ |= forbidden & kind;
    return (forbidden & kind) == 0;
  }
  [[nodiscard]] bool interrupt() const { return violations_ != 0; }
  std::uint8_t read_status() {
    const std::uint8_t status = violations_;
    violations_ = 0;
    return status;
  }

  // The control register: a file's number, and whether to load it or to store the entries into it. False for a value
  // that means nothing.
  bool command(std::uint8_t value, std::span<std::uint8_t> sram) {
    constexpr std::uint8_t kUnused = 0xF0;
    constexpr std::uint8_t kLoad = 1;
    if ((value & kUnused) != 0) {
      return false;
    }
    std::size_t at = static_cast<std::size_t>(value >> 1) * kFileBytes;
    for (std::uint32_t& entry : entries_) {
      for (int shift = kFlagShift; shift >= 0; shift -= 8) {
        if ((value & kLoad) != 0) {
          entry = (entry & ~(0xFFU << shift)) | static_cast<std::uint32_t>(sram[at]) << shift;
        } else {
          sram[at] = static_cast<std::uint8_t>(entry >> shift & 0xFF);
        }
        ++at;
      }
    }
    return true;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mapper", 1, [&] {
      archive.sync_array("entries", std::span(entries_));
      archive.sync("violations", violations_);
    });
  }

private:
  static constexpr int kPageBits = 12;
  static constexpr std::uint32_t kOffset = 0xFFF;
  static constexpr std::uint32_t kPhysical = 0xFFFFFF;
  static constexpr int kFlagShift = 24;
  static constexpr std::uint8_t kNoWrite = 0x80;
  static constexpr std::uint8_t kNoRead = 0x20;

  std::array<std::uint32_t, 16> entries_{};
  std::uint8_t violations_ = 0;
};

} // namespace vitrine::cores::ti998
