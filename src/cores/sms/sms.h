// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Sega's Mark III and Master System. See docs/sms.md.
[[nodiscard]] const emu::CoreFactory& sms_factory();

} // namespace vitrine::cores
