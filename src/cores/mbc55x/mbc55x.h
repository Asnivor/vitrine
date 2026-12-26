// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Sanyo's MBC-550 and MBC-555 (docs/mbc55x.md).
const emu::CoreFactory& mbc55x_factory();

} // namespace vitrine::cores
