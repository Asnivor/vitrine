// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Ampro's Little Board, a CP/M computer on a board the size of a disk drive, with a terminal (ampro).
[[nodiscard]] const emu::CoreFactory& ampro_factory();

} // namespace vitrine::cores
