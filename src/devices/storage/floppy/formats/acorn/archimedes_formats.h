// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

// Headerless ADFS D/E and F images, JASPP sector dumps and APD raw tracks.
FluxDisk load_archimedes_disc(std::span<const std::uint8_t> data);

// A headerless image, by its length: a double density one (800 KB) or a high density one (1600 KB), with or without the
// blank end of the disc, or neither.
enum class AdfKind { None, Double, High };
AdfKind adf_kind(std::span<const std::uint8_t> data);
std::vector<std::uint8_t> write_archimedes_adf(const FluxDisk& disk, bool high_density);

} // namespace vitrine::devices
