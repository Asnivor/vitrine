// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Acorn Atom: 2K, 5K or 12K, with or without the floating-point ROM, and the disk pack (docs/atom.md).
[[nodiscard]] const emu::CoreFactory& atom_factory();

} // namespace vitrine::cores
