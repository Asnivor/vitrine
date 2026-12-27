// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Alec Bourque's ATmega644 console. The game in flash supplies its own kernel.
const emu::CoreFactory& uzebox_factory();

} // namespace vitrine::cores
