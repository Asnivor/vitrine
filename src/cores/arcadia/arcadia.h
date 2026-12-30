// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Emerson Arcadia 2001 and the consoles that are the same inside: see arcadia.cpp.
[[nodiscard]] const emu::CoreFactory& arcadia_factory();

} // namespace vitrine::cores
