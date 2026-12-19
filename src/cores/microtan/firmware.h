// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <span>
#include <vector>

namespace vitrine::cores::microtan {

// The firmware the core declares. The known dumps are the local files under
// tests/data/local/firmware/microtan (MAME's mt65, micron, spinveti and tanbus_tanex sets).
[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_requirements();

} // namespace vitrine::cores::microtan
