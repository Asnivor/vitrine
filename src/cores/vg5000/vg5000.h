// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Philips VG-5000 (and its Radiola and Schneider versions; docs/vg5000.md).
[[nodiscard]] const emu::CoreFactory& vg5000_factory();

} // namespace vitrine::cores
