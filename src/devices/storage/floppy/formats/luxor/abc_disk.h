// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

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
// A two-sided image holds all of side 0, then all of side 1. An ABC 830 image may be in the order DOS numbers its
// sectors rather than the disk's own (usually a .dsk): the directory's first byte, &03, is then at &810.
[[nodiscard]] bool is_abc_disk_size(std::size_t bytes);
[[nodiscard]] bool is_interleaved_abc_disk(std::span<const std::uint8_t> data);

// A sector image, Teledisk, ImageDisk or any format load_disk_image knows. Throws DiskFormatError.
[[nodiscard]] FluxDisk load_abc_disk(std::span<const std::uint8_t> data);

// A disk the machine wrote to, back as a sector image: `name`'s extension with `original_interleaved`'s order for a
// .dsk or .img, else an .img. A disk that a sector image can't hold comes back as an Extended DSK (checked_disk).
[[nodiscard]] std::optional<WrittenDisk> write_abc_disk(const FluxDisk& disk, std::string_view name, bool interleaved);

} // namespace vitrine::devices
