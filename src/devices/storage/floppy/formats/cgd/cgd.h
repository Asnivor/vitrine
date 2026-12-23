// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// The EACA Colour Genie's `.cgd` disks.
[[nodiscard]] bool is_cgd(std::span<const std::uint8_t> data);
// Throws DiskFormatError.
[[nodiscard]] FluxDisk flux_from_cgd(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
