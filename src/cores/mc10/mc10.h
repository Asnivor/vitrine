// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Tandy TRS-80 MC-10 and the Matra & Hachette Alice (docs/mc10.md).
[[nodiscard]] const emu::CoreFactory& mc10_factory();

} // namespace vitrine::cores
