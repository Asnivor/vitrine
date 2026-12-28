// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// General Instrument's AY-3-8500 and AY-3-8550 Pong consoles. See pong.cpp and docs/pong.md.
const emu::CoreFactory& pong_factory();

} // namespace vitrine::cores
