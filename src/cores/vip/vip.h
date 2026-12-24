// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The RCA COSMAC VIP. See vip.cpp and docs/vip.md.
const emu::CoreFactory& vip_factory();

} // namespace vitrine::cores
