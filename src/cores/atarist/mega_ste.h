// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/z8530/z8530.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vitrine::cores::atarist {

// What the Mega STE's board adds to the STE's: a processor clock of 8 or 16 MHz with a 16K cache in front of the
// memory, the System Control Unit that masks the interrupts, and a Z8530 with two more serial ports. Its VME slot is
// empty. From Hatari's m68000.c, scu_vme.c and ioMemTabSTE.c (facts, cited where used) and Atari's Mega STE
// documents.
class MegaSte {
public:
  // The interrupts waiting, bit n for level n.
  static constexpr int kHblank = 1 << 2;
  static constexpr int kVblank = 1 << 4;
  static constexpr int kMfp = 1 << 6;

  explicit MegaSte(int frequency);
  void reset();
  void advance(int cycles);

  // The processor runs at 16 MHz.
  [[nodiscard]] bool fast() const { return (control_ & kFast) != 0; }
  // An access to RAM or ROM: true when the cache answers it, so that it needs no turn on the bus. Any other leaves its
  // word in the cache. Writes always go to the memory as well. Only the times matter here: the cache is emptied
  // whenever anything but the processor writes to the memory, so what it holds is always what the memory holds.
  bool cached(std::uint32_t address, bool write, bool word);
  // Another chip has had the bus: the cache is emptied.
  void flush_cache();

  // The registers: a value (an even byte reads as FF), or nothing where they don't answer. Reaching the interrupt mask
  // makes the blanks that are waiting go away.
  std::optional<std::uint8_t> access(std::uint32_t address, bool write, std::uint8_t value, int& waiting);
  // The level the processor sees, from the interrupts waiting.
  [[nodiscard]] int level(int waiting) const;
  // The Z8530's vector for a level 5 acknowledge, or -1.
  int acknowledge_serial() { return serial_.acknowledge(); }
  [[nodiscard]] bool serial_irq() const { return serial_.irq(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCache = 1;
  static constexpr int kFast = 2;
  static constexpr std::size_t kLines = 8192; // a word each

  devices::Z8530 serial_;
  std::uint64_t now_ = 0;
  std::uint8_t control_ = 0;
  std::array<std::uint8_t, 8> unit_{}; // the System Control Unit's registers
  // Each line's address bits 14-23, over the count of flushes when it was filled: only those of now are valid.
  std::array<std::uint32_t, kLines> lines_{};
  std::uint32_t flushes_ = 1;
};
} // namespace vitrine::cores::atarist
