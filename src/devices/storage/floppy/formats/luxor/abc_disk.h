// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/luxor/abc_dos.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The Luxor ABC machines' disks as sector images, which have no header:
//   81,920 bytes     40 tracks, one side, 16 sectors of 128 bytes, single density (ABC 830)
//   163,840 bytes    40 tracks, one side, 16 sectors of 256 bytes (ABC 830)
//   655,360 bytes    80 tracks, two sides, 16 sectors of 256 bytes (ABC 832 and 834)
//   1,025,024 bytes  77 tracks, two sides, 26 sectors of 256 bytes, 8-inch (ABC 838)
// A two-sided image usually holds all of side 0, then all of side 1; in some the sides' tracks take turns. An ABC 830
// image may have its sectors as DOS counts them (usually a .dsk). The files on the disk tell (abc_sector_order).
[[nodiscard]] bool is_abc_disk_size(std::size_t bytes);

// A sector image, Teledisk, ImageDisk or any format load_disk_image knows. Throws DiskFormatError.
[[nodiscard]] FluxDisk load_abc_disk(std::span<const std::uint8_t> data);

// A disk the machine wrote to, back as a sector image in the order it had: a .dsk if `name` says so, else an .img. A
// disk that a sector image can't hold comes back as an Extended DSK (checked_disk).
[[nodiscard]] std::optional<WrittenDisk> write_abc_disk(const FluxDisk& disk, std::string_view name,
                                                        AbcSectorOrder order);

} // namespace vitrine::devices
