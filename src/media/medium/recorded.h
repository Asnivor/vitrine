// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "media/registry/formats.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::media {

// A disk as its image recorded it, track by track, for the formats that do. Each may throw what the format's reader
// does.
[[nodiscard]] devices::FluxDisk recorded_disk(const Format& format, const std::vector<std::uint8_t>& data);
[[nodiscard]] devices::GcrDisk recorded_gcr(const Format& format, const std::vector<std::uint8_t>& data); // Commodore's
// A Commodore disk held as plain cells, as an IPF may have it: nothing if most of its tracks aren't one's.
[[nodiscard]] std::optional<devices::GcrDisk> commodore_from_cells(const devices::FluxDisk& disk);

} // namespace vitrine::media
