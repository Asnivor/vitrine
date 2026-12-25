// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// NedoPC's ZX Evolution with TS-Labs' TS-Configuration.
[[nodiscard]] const emu::CoreFactory& tsconf_factory();

} // namespace vitrine::cores
