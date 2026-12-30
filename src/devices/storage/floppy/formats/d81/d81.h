// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The Commodore 1581's D81 image: 80 tracks of forty 256-byte logical sectors (819,200 bytes; 822,400 with a byte
// of error codes per sector, which are ignored). The disk the drive turns is MFM: each cylinder (track - 1) has two
// sides of ten 512-byte sectors numbered 1-10, each physical sector two logical ones. The ID's side byte is the
// physical head's opposite, and side byte 0 holds the track's logical sectors 0-19, side byte 1 sectors 20-39
// (VICE's layout, drive/iec/fdd.c, which matches real 1581 disks).
[[nodiscard]] bool is_d81(std::span<const std::uint8_t> data);
[[nodiscard]] FluxDisk load_d81(std::span<const std::uint8_t> data);
// The disk's sectors back as a D81 (819,200 bytes), as the drive reads them: a sector it can't read is zeroes.
[[nodiscard]] std::vector<std::uint8_t> to_d81(const FluxDisk& disk);

// What a slot of a drive for such disks takes: a D81, or a flux image of a disk that was in one.
[[nodiscard]] std::vector<std::string> disk_extensions_1581();
// Throws DiskFormatError for anything else.
[[nodiscard]] FluxDisk load_1581_disk(std::span<const std::uint8_t> data, std::string_view name);
// The file that a changed disk is saved as, or nullopt if it can't be.
[[nodiscard]] std::optional<emu::MediaBay::Written> written_1581_disk(const FluxDisk& disk, std::string_view name);

} // namespace vitrine::devices
