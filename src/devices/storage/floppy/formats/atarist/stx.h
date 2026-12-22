// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {
// Pasti version 3 observations reconstructed as a read-only MFM disc.
FluxDisk load_stx(std::span<const std::uint8_t> data);
} // namespace vitrine::devices
