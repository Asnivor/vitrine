// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The disks of Commodore's 8050 (D80: 77 tracks) and 8250 (D82: the same again on the second side, as tracks 78 to
// 154), sector by sector, as the bits their drives read. A track is one of GcrDisk's places here, not two.
inline constexpr int kD80Tracks = 77;

[[nodiscard]] int d80_sectors(int track); // 29, 27, 25 or 23 of them, from track 1

[[nodiscard]] bool is_d80(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_d82(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_d80(std::span<const std::uint8_t> data); // either
// Back to sectors, a D82 if it has two sides; one that can't be read is zeros.
[[nodiscard]] std::vector<std::uint8_t> to_d80(const GcrDisk& disk);

} // namespace vitrine::devices
