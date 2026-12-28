// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) Marco van den Heuvel and the VICE team
// Derived from: VICE @ 24875d3bab
//               src/c64/cart/georam.c (GPL-2.0-or-later), and src/ram.c's ram_init_with_pattern for the
// power-on pattern
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::c64 {

// Berkeley Softworks' GeoRAM (and its clones, the NeoRAM and others, from 64K to 4 MB): no DMA, just a 256-byte
// window at $DE00-$DEFF onto its memory. Two write-only registers pick the window: $DFFE the 256-byte page within a
// 16K block (0-63), $DFFF the block (wrapping at the unit's size). They repeat through $DF80-$DFFF; reading them gets
// the open bus.
class GeoRam {
public:
  explicit GeoRam(int size_kb);

  void power_on();
  void reset();

  // The window, `offset` 0-255 within $DE00.
  [[nodiscard]] std::uint8_t read(int offset) const { return ram_[base() + static_cast<unsigned>(offset & 0xFF)]; }
  void write(int offset, std::uint8_t value) { ram_[base() + static_cast<unsigned>(offset & 0xFF)] = value; }
  // A write to $DF80-$DFFF: the page (even addresses) or the block (odd).
  void write_register(std::uint16_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& ar);

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }

private:
  [[nodiscard]] unsigned base() const { return static_cast<unsigned>(block_) * 16384u + page_ * 256u; }

  int blocks_;
  std::vector<std::uint8_t> ram_;
  std::uint8_t page_ = 0, block_ = 0;
};

} // namespace vitrine::cores::c64
