// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Netronics ELF II. See elf2.cpp and docs/elf2.md.
const emu::CoreFactory& elf2_factory();

} // namespace vitrine::cores
