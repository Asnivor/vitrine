// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Comx World Operations' COMX-35 of Hong Kong, with a CDP1802 and RCA's video system. See comx35.cpp and
// docs/comx35.md.
const emu::CoreFactory& comx35_factory();

} // namespace vitrine::cores
