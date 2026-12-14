// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Exidy Sorcerer's Micropolis disks (the 332,640-byte .dsk images that CP/M uses): 77 tracks, one side,
// 16 sectors of 270 bytes. Each 270-byte record is &FF, the track number, the sector number, ten zeroes, the
// 256-byte data field and one checksum byte (the bytes summed with end-around carry, from the track byte).
// The Micropolis controller itself reads and writes the whole 270-byte record; this format keeps the 256-byte
// data fields in ordinary FM sectors so the shared disk analysis and disk panel can read the disk.
[[nodiscard]] bool is_sorcerer_disk(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_sorcerer_disk(std::span<const std::uint8_t> d);
// The disk as a 332,640-byte Sorcerer image again (sector data and checksum rebuilt from the tracks).
[[nodiscard]] std::vector<std::uint8_t> sorcerer_disk_from_flux(const FluxDisk& disk);

// The checksum the Micropolis controller and Sorcerer CP/M use: the 268 bytes after the &FF marker (track,
// sector, ten zeroes, 256 data bytes), added with carry from one byte to the next.
[[nodiscard]] std::uint8_t sorcerer_sector_checksum(std::span<const std::uint8_t> record);
// One 270-byte record from a track and sector number and 256 data bytes.
[[nodiscard]] std::vector<std::uint8_t> sorcerer_sector_record(int track, int sector,
                                                               std::span<const std::uint8_t> data);

} // namespace vitrine::devices
