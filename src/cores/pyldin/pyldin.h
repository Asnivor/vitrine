// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Pyldin-601 and 601A. See pyldin.cpp and docs/pyldin.md.
const emu::CoreFactory& pyldin_factory();

} // namespace vitrine::cores
