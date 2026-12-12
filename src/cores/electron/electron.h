// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Acorn Electron, with its Plus 1 and Plus 3 (docs/electron.md).
[[nodiscard]] const emu::CoreFactory& electron_factory();

} // namespace vitrine::cores
