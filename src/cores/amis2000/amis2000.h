// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Parker Brothers' Wildfire, on AMI's S2150 (docs/amis2000.md).
[[nodiscard]] const emu::CoreFactory& amis2000_factory();

} // namespace vitrine::cores
