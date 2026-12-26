// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Gigatron TTL microcomputer. See gigatron.cpp and docs/gigatron.md.
const emu::CoreFactory& gigatron_factory();

} // namespace vitrine::cores
