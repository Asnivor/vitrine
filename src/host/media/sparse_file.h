// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/create/hard_disk.h"

#include <filesystem>

namespace vitrine::host {

// Writes a new file whose empty parts take no room on this computer, where its disk can do that, and reads back what
// was written. Throws std::runtime_error if the file exists or can't be written; no half of one is left behind.
void save_new_image(const std::filesystem::path& path, const media::SparseImage& image);

} // namespace vitrine::host
