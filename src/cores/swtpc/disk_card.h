// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:68bit
// Derived from: MAME @ db241df3f0 src/devices/bus/ss50/dc5.cpp (the drive register), commit
// 5f4e3730d9dc978730a53e6369312b931c250390. Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C)
// 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::swtpc {

// The disk card, a DC-3 or, with double density, a DC-4: a WD179x, a register that chooses the drive and the side, and
// two drives of 5.25 inches.
class DiskCard {
public:
  DiskCard(std::int64_t clock_hz, bool dc4 = false);

  [[nodiscard]] FluxStation& station() { return disks_; }

  void reset(std::int64_t now);
  // The register: bits 0 and 1 the drive, 6 the side; on the DC-4, 7 turns all drives off. Read, it has the
  // controller's two lines.
  void select(std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t lines(std::int64_t now);
  // The controller's four registers.
  [[nodiscard]] std::uint8_t read(int address, std::int64_t now);
  void write(int address, std::uint8_t value, std::int64_t now);

  void sync_register(emu::StateArchive& archive) {
    archive.sync("drive_register", drive_register_);
    if (dc4_) {
      archive.sync("double_density", double_density_);
    }
  }

private:
  FluxStation disks_;
  const bool dc4_;
  bool double_density_ = false; // the DC-4's, by the last command that read or wrote
  std::uint8_t drive_register_ = 0;
};

} // namespace vitrine::cores::swtpc
