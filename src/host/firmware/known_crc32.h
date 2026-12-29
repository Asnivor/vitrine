// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>
#include <string_view>

namespace vitrine::host {

// The CRC32 of a firmware file that a core knows by its SHA-1, as eight digits, which is what lists of ROMs and zip archives
// name it by; empty if nobody here has had the file. It is for people to search with: only the SHA-1 decides.
[[nodiscard]] std::string known_crc32(std::string_view sha1);

} // namespace vitrine::host
