// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Sinclair ZX Spectrum (16K, 48K, 128K, +2, +2A, +3) and the Pentagon 128, ported from
// ZXHawk (BizHawk). Control names, SyncSettings meanings and machine behaviour follow ZXHawk.
[[nodiscard]] const emu::CoreFactory& zxspectrum_factory();

} // namespace vitrine::cores
