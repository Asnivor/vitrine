// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <span>
#include <string>

namespace vitrine {

// Lower-case hex MD5 (RFC 1321) of `data`. Only for looking media up in databases that key them by
// MD5 (ZXDB / ZXInfo, TOSEC); identity within Vitrine is SHA-1. Not for security.
[[nodiscard]] std::string md5_hex(std::span<const std::byte> data);

} // namespace vitrine
