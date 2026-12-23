// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>

namespace vitrine::frontend {

// The typefaces theme.rcss names, for RmlUi. Throws std::runtime_error if one it can't do without is missing.
void load_ui_fonts(const std::filesystem::path& ui_dir);

} // namespace vitrine::frontend
