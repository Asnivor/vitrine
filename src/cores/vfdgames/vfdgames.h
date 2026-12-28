// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tabletop and pocket games with a vacuum fluorescent display on Hitachi's and NEC's four-bit processors.
[[nodiscard]] const emu::CoreFactory& vfdgames_factory();

} // namespace vitrine::cores
