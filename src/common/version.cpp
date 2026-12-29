// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/version.h"

#include "common/full_version.h" // written at each build: cmake/VitrineBuildVersion.cmake

namespace vitrine::version {

// The only place that knows it, so that a new commit compiles one small file.
const char* full() { return VITRINE_FULL_VERSION; }

} // namespace vitrine::version
