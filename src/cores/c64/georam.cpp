// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) Marco van den Heuvel and the VICE team
// Derived from: VICE @ 24875d3bab
//               src/c64/cart/georam.c (GPL-2.0-or-later), and src/ram.c's ram_init_with_pattern for the
// power-on pattern
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/c64/georam.h"

namespace vitrine::cores::c64 {

GeoRam::GeoRam(int size_kb) : blocks_(size_kb / 16) {
  ram_.assign(static_cast<std::size_t>(size_kb) << 10, 0);
  power_on();
}

void GeoRam::power_on() {
  // VICE's pattern (its own note: still to be matched to the hardware): 255, inverted every other byte (offset by
  // one), every other 256 bytes inverted again
  for (unsigned i = 0; i < ram_.size(); ++i) {
    const std::uint8_t j = (((i + 1) / 2) & 1) != 0 ? 0xFF : 0x00;
    const std::uint8_t k = ((i / 0x100) & 1) != 0 ? 0xFF : 0x00;
    ram_[i] = static_cast<std::uint8_t>(0xFF ^ j ^ k);
  }
  reset();
}

void GeoRam::reset() { page_ = block_ = 0; }

void GeoRam::write_register(std::uint16_t address, std::uint8_t value) {
  if ((address & 1) != 0) {
    block_ = static_cast<std::uint8_t>(value % blocks_);
  } else {
    page_ = static_cast<std::uint8_t>(value & 63);
  }
}

void GeoRam::sync_state(emu::StateArchive& ar) {
  ar.section("GeoRam", 1, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync("page", page_);
    ar.sync("block", block_);
  });
}

} // namespace vitrine::cores::c64
