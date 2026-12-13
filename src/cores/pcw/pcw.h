// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Amstrad PCW (1985-1991): the PCW8256, 8512, 9512, 9256 and 9512+, Amstrad's word processors that run CP/M
// Plus and LocoScript. Not the PcW16, a different machine.
[[nodiscard]] const emu::CoreFactory& pcw_factory();

} // namespace vitrine::cores
