// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Nascom 1 and Nascom 2 single-board computers.
[[nodiscard]] const emu::CoreFactory& nascom_factory();

} // namespace vitrine::cores
