// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <optional>
#include <string>

namespace vitrine::host {

// Windows only: the system's Video Compression dialog over `window` (an HWND), starting from the codec setting
// `current` (DumpSettings::avi_codec). The new setting, or nothing if it was cancelled.
[[nodiscard]] std::optional<std::string> choose_avi_codec(void* window, const std::string& current);

} // namespace vitrine::host
