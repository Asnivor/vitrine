// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Amstrad's PcW16, the word processor of 1995 with a desktop and a mouse (pcw16).
[[nodiscard]] const emu::CoreFactory& pcw16_factory();

} // namespace vitrine::cores
