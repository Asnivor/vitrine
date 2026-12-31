// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::adam {

// The Adam's .dsk images (MAME src/lib/formats/adam_dsk.cpp): headerless sector images of 160K (40 tracks,
// one side, 8 x 512), 320K (40 tracks, two sides, 8 x 512, side after side), 720K (80 tracks, two sides,
// 9 x 512, 3.5" with its interleave) and 1.44M (80 x 2 x 18 x 512). A file that stops early, or that goes on after the
// disk with one byte repeated, is taken for the smallest of these that holds it. Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_dsk(std::span<const std::uint8_t> data);
// The disk as an Adam .dsk again (one of those four sizes, from its geometry).
[[nodiscard]] std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::adam
