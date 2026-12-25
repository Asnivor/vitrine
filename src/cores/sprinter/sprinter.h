// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Peters Plus Sprinter Sp2000: a Russian Z84C15 computer of 2000 whose logic is loaded at power-on, with a
// Spectrum's hardware among what it can be.
const emu::CoreFactory& sprinter_factory();

} // namespace vitrine::cores
