// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Philips P2000C, a portable CP/M computer of 1983 with a terminal of its own inside. docs/p2000c.md.
[[nodiscard]] const emu::CoreFactory& p2000c_factory();

} // namespace vitrine::cores
