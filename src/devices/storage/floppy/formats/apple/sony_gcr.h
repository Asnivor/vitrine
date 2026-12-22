// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/apple/apple_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices::apple_disk {

// The 3.5" format of the Macintosh and the Apple II's 3.5" drives: 80 cylinders in five speed zones of 12 to 8 sectors
// a side, 512-byte sectors in 6-and-2 code with a 12-byte tag, and 2 us cells throughout.
constexpr unsigned kSonyCylinders = 80;
constexpr unsigned kSonySectorSize = 512;

[[nodiscard]] constexpr unsigned sony_sectors(unsigned cylinder) { return 12 - cylinder / 16; }
// The block number of a side's first sector: a cylinder's sides follow each other.
[[nodiscard]] unsigned sony_first_block(unsigned cylinder, unsigned side, unsigned sides);

// `sectors` is a side's sectors in order.
[[nodiscard]] Track encode_sony_track(std::span<const std::uint8_t> sectors, unsigned cylinder, unsigned side,
                                      unsigned sides);
// False unless every sector of the side was found intact (then `sectors` holds only those that were).
[[nodiscard]] bool decode_sony_track(const Track& track, std::span<std::uint8_t> sectors, unsigned cylinder,
                                     unsigned side);

} // namespace vitrine::devices::apple_disk
