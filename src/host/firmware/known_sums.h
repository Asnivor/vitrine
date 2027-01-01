// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/checksums.h"

#include <string_view>

namespace vitrine::host {

// The other checksums of a firmware file that a core knows by its SHA-1, which lists of ROMs may name it by; those that
// aren't known are empty, as nobody here has had the file. They are for people to search with: only the SHA-1 decides.
[[nodiscard]] Checksums known_sums(std::string_view sha1);

} // namespace vitrine::host
