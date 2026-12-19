// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Commodore Amiga 500, 500 Plus, 600 and 2000 (OCS and ECS), on vAmiga's emulation (docs/amiga.md).
[[nodiscard]] const emu::CoreFactory& amiga_factory();

} // namespace vitrine::cores
