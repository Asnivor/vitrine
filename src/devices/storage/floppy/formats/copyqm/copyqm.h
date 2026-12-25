// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// CopyQM (.cqm, .cp2, .qm): Sydex's disk duplicator's own files, a header and the sectors of a disk whose tracks are all
// alike, with runs of one byte shortened.
[[nodiscard]] bool is_copyqm(std::span<const std::uint8_t> image);

// Throws DiskFormatError.
[[nodiscard]] FluxDisk flux_from_copyqm(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
