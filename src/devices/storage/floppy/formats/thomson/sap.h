// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Alexandre Pukall's SAP, an archive of a Thomson disk: 16 sectors a track, each with a flag, its numbers, its bytes
// disguised with B3h and a checksum of its own.
inline constexpr std::size_t kSapHeader = 66;
inline constexpr std::uint8_t kSapMask = 0xB3;

[[nodiscard]] bool is_sap(std::span<const std::uint8_t> image);
// The checksum, a byte at a time from FFFFh: a sector's four bytes of numbers, then its data undisguised.
[[nodiscard]] std::uint16_t sap_checksum(std::uint16_t crc, std::uint8_t byte);

// Its sectors as a plain image, side after side.
struct SapSectors {
  std::vector<std::uint8_t> bytes;
  std::vector<std::size_t> bad; // the places in `bytes` of the sectors whose checksum is wrong
  std::size_t sector_size = 256;
};
[[nodiscard]] SapSectors read_sap(std::span<const std::uint8_t> image); // throws std::runtime_error if it is cut short

} // namespace vitrine::devices
