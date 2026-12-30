// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Interton's VC 4000 and the consoles that are the same inside: see vc4000.cpp.
[[nodiscard]] const emu::CoreFactory& vc4000_factory();

} // namespace vitrine::cores
