// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Atari 8-bit computers: the 400/800, the XL range and the XE range (see docs/atari800.md).
[[nodiscard]] const emu::CoreFactory& atari800_factory();

} // namespace vitrine::cores
