// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/volume/edit_source.h"
#include "media/volume/source.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::media {

// The formats that record a disk track by track and whose sectors can still be written where they are: D88, DMK, JV3,
// the Oric's MFM_DISK, ImageDisk and FDI.
[[nodiscard]] bool can_patch_recorded(std::string_view format);

// Puts the sectors of `disk` that changed into `image`, with their checksums, and leaves everything else of the
// recording as it was. Throws std::runtime_error if one of them is missing from the image, or damaged in it.
void patch_recorded(std::vector<std::uint8_t>& image, std::string_view format, const EditSource& disk,
                    const FluxLayout& layout);

} // namespace vitrine::media
