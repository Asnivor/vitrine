// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Wren Executive, a portable of 1984 with CP/M Plus. docs/wren.md.
[[nodiscard]] const emu::CoreFactory& wren_factory();

} // namespace vitrine::cores
