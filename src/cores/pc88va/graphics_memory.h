// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc88va.cpp and pc88va_v.cpp (the graphics memory and its raster operations)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pc88va {

// The 256 KB of graphics memory, as the processor sees it through the window at A0000. Port 152's GMSP bit says which
// of two ways that is: four planes of 64 KB written at once, or one plane of dots that lie side by side. Either can
// combine what is written with a pattern and with what is there. The registers are ports 510 to 5A3.
class GraphicsMemory {
public:
  static constexpr std::uint32_t kBytes = 0x40000;

  void reset();

  void select_single_plane(bool on) { single_ = on; }
  std::uint8_t read(std::uint32_t offset);
  void write(std::uint32_t offset, std::uint8_t value);

  [[nodiscard]] std::uint8_t read_port(int port) const;
  void write_port(int port, std::uint8_t value);
  // The single plane's pattern and operation can be given for even and odd bytes at once.
  void write_port_word(int port, std::uint16_t value);

  // The memory itself, for the display and the graphics processor.
  [[nodiscard]] std::span<std::uint8_t> bytes() { return bytes_; }
  [[nodiscard]] std::span<const std::uint8_t> bytes() const { return bytes_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPlanes = 4;

  // What a write does (WSS).
  enum class WriteMode : std::uint8_t { Operation, Pattern, Plain, None };

  std::uint8_t read_planes(std::uint32_t offset);
  void write_planes(std::uint32_t offset, std::uint8_t value);
  void write_single(std::uint32_t offset, std::uint8_t value);

  std::vector<std::uint8_t> bytes_ = std::vector<std::uint8_t>(kBytes);
  bool single_ = false;

  // The four planes'.
  bool together_ = false;            // AACC: all four at one address
  int half_ = 0;                     // GMAP: which 32 KB of each
  std::uint8_t read_masked_ = 0;     // XRPM: a plane's bit set takes it out of reads
  std::uint8_t write_masked_ = 0;    // XWPM
  std::uint8_t mode_ = 0;            // port 518
  std::array<std::uint8_t, kPlanes> compared_{};
  std::array<std::array<std::uint8_t, 2>, kPlanes> patterns_{};
  std::uint8_t pattern_read_ = 0;    // PRRP: which of its two patterns a plane uses
  std::uint8_t pattern_written_ = 0; // PRWP: and which it renews
  std::array<std::uint8_t, kPlanes> operations_{};

  // The single plane's, for even and odd bytes of each half.
  std::uint8_t single_mode_ = 0;
  std::array<std::uint8_t, 4> single_patterns_{};
  std::array<std::uint8_t, 4> single_operations_{};
};

} // namespace vitrine::cores::pc88va
