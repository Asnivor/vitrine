// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Angelo Salese, Carl
// Derived from: MAME @ db241df3f0 src/mame/nec/pc9821.cpp (the PEGC's registers and what each access does)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::pc98 {

// The PC-9821's 256-colour graphics: 512 KB with a byte to a dot. A program reaches it as it is, through two windows of
// 32 KB or all at once above 15 MB; or as eight planes, sixteen dots at a time, with a shifter and raster operations.
class Pegc {
public:
  static constexpr std::uint32_t kBytes = 0x80000;
  static constexpr std::uint32_t kWindowBytes = 0x8000; // at A8000 and at B0000
  static constexpr std::uint32_t kRegisterBytes = 0x200;

  void reset();

  // What takes the graphics memory's place at A8000 in 256-colour mode, by the offset from there.
  [[nodiscard]] std::uint8_t read8(std::uint32_t offset);
  [[nodiscard]] std::uint16_t read16(std::uint32_t offset);
  void write8(std::uint32_t offset, std::uint8_t value);
  void write16(std::uint32_t offset, std::uint16_t value);
  // Where that is in the memory, or null when the planes are between.
  [[nodiscard]] std::uint8_t* window(std::uint32_t offset);

  // The registers at E0000. Whether what is behind some address has changed.
  [[nodiscard]] std::uint8_t read_register(std::uint32_t offset) const;
  bool write_register(std::uint32_t offset, std::uint8_t value);

  [[nodiscard]] bool linear() const { return (registers_[kLinear] & 1) != 0; }
  [[nodiscard]] std::uint8_t* data() { return memory_.data(); }
  [[nodiscard]] const std::uint8_t* data() const { return memory_.data(); }
  [[nodiscard]] std::vector<std::uint8_t>& memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  // Register offsets from E0100.
  static constexpr std::size_t kPlanes = 0x00;
  static constexpr std::size_t kLinear = 0x02;
  static constexpr std::size_t kPlanesKept = 0x04;
  static constexpr std::size_t kOperation = 0x08;
  static constexpr std::size_t kDotsWritten = 0x0C;
  static constexpr std::size_t kLength = 0x10;
  static constexpr std::size_t kSourceShift = 0x12;
  static constexpr std::size_t kTargetShift = 0x13;
  static constexpr std::size_t kColour1 = 0x14;
  static constexpr std::size_t kColour2 = 0x18;
  static constexpr std::size_t kPattern = 0x20;
  static constexpr std::size_t kPatternEnd = 0xA0;

  static constexpr int kWordDots = 16;

  [[nodiscard]] bool planes() const { return (registers_[kPlanes] & 1) != 0; }
  [[nodiscard]] int operation() const { return registers_[kOperation] | registers_[kOperation + 1] << 8; }
  [[nodiscard]] std::uint16_t read_planes(std::uint32_t offset);
  // `lanes`: which of the word's bytes are written.
  void write_planes(std::uint32_t offset, std::uint16_t value, std::uint16_t lanes);
  void start_transfer();
  void push(std::uint8_t dot);
  [[nodiscard]] std::uint8_t combine(std::uint8_t source, std::uint32_t at) const;
  // Bit `plane` of the pattern's 32 dots, by the byte.
  [[nodiscard]] std::uint8_t read_pattern(std::size_t offset) const;
  void write_pattern(std::size_t offset, std::uint8_t value);

  std::vector<std::uint8_t> memory_ = std::vector<std::uint8_t>(kBytes);
  std::array<std::uint8_t, 2> banks_{};
  std::array<std::uint8_t, 0x20> registers_{};
  std::array<std::uint8_t, 32> pattern_{};
  std::uint32_t pattern_mask_ = 31; // a pattern is sixteen dots long, or 32 when its upper half is written

  // The transfer: dots left of its line, the source's waiting to be written, and whether each side has yet to begin.
  int remaining_ = 0;
  std::array<std::uint8_t, 64> waiting_{};
  int waiting_dots_ = 0;
  bool first_read_ = true;
  bool first_write_ = true;
  bool held_ = false; // the last word read can be written again
};

} // namespace vitrine::cores::pc98
