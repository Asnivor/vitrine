// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>

namespace vitrine {

// The path to open a file or folder by, past Windows' 260-character limit: an absolute path that long gets the
// "\\?\" prefix ("\\?\UNC\" for a share), which Windows' wide file functions take at any length whether or not long
// paths are enabled; a relative path is measured (and given) as the absolute path it resolves to. TOSEC's names
// run past the limit in a folder of their own. Elsewhere, and for shorter paths, the path as it is.
[[nodiscard]] std::filesystem::path long_path(const std::filesystem::path& path);

} // namespace vitrine
