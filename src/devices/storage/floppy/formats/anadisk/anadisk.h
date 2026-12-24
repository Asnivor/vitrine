// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// The dump that Sydex's AnaDisk makes of a disk (.dmp, .dump): every sector with where it was found and what its own
// ID field says. It has no signature: a file is one if its records follow each other exactly to its end.
[[nodiscard]] bool is_anadisk(std::span<const std::uint8_t> image);

// Throws DiskFormatError for anything else.
[[nodiscard]] FluxDisk flux_from_anadisk(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
