// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// A synthetic, deterministic machine used to build and test the host before any real core exists,
// and kept permanently as the host's regression fixture (plan §6). It exercises every contract
// point: video with non-square pixels, exact-rate audio with an optional click train for A/V-sync
// checks, lag frames, buttons and an axis, memory domains, registers, a media slot, a large RAM
// option to stress rewind, and a deliberately non-deterministic mode to prove the checker works.
[[nodiscard]] const emu::CoreFactory& testcore_factory();

} // namespace vitrine::cores
