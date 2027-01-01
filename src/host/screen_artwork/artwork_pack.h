// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/screen_artwork/artwork_files.h"

#include <cstddef>
#include <filesystem>
#include <span>

namespace vitrine::host {

// Copies what was found for a core's games into `folder`, each file once and under MAME's name. Of a zip archive only
// the layout and the pictures that are shown go in: most of MAME's files are photographs of the case. A file that is
// there already and newer is left alone. Returns how many games have theirs. Throws std::runtime_error for a file that
// can't be read or written.
std::size_t pack_artwork(const ArtworkFiles& files, std::span<const emu::ArtworkItem> games,
                         const std::filesystem::path& folder);

} // namespace vitrine::host
