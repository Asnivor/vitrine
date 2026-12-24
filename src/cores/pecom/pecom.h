// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Ei Niš's Pecom 32 and 64 of Yugoslavia, with a CDP1802 and RCA's video system. See pecom.cpp and docs/pecom.md.
const emu::CoreFactory& pecom_factory();

} // namespace vitrine::cores
