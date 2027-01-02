// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/n64/backup.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::n64 {

enum class Region { Pal, Ntsc, Mpal };

// The socket sees big-endian bytes whatever the copier's byte order. The PIF
// gets the seed from the CIC on the board, independently of the ROM header.
class Cartridge {
public:
  bool load(std::span<const std::uint8_t> image);
  std::span<const std::uint8_t> bytes() const { return rom_; }
  Region region() const { return region_; }
  Backup backup() const { return backup_; }
  int cic() const { return cic_; }
  std::uint8_t seed() const;
  std::uint64_t checksum() const { return checksum_; }
  static void challenge(std::span<std::uint8_t, 15> packet, bool cic_6105);

private:
  std::vector<std::uint8_t> rom_;
  Region region_ = Region::Ntsc;
  Backup backup_ = Backup::None;
  int cic_ = 6102;
  std::uint64_t checksum_ = 0;
  void identify(bool pal);
};

} // namespace vitrine::cores::n64
