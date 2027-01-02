// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/nes/controllers.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::nes {

// What a game wants plugged in, by the first eight bytes of its program's SHA-1; nothing if it isn't in the list.
[[nodiscard]] std::optional<Plugged> wanted_controllers(std::uint64_t program);

} // namespace vitrine::cores::nes
