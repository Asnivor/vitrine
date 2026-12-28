// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Video Technology's Socrates, a console to learn with. See docs/socrates.md.
[[nodiscard]] const emu::CoreFactory& socrates_factory();

} // namespace vitrine::cores
