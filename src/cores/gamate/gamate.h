// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Bit Corporation's Gamate (1990), a cartridge handheld. See gamate.cpp and docs/gamate.md.
const emu::CoreFactory& gamate_factory();

} // namespace vitrine::cores
