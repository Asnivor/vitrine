// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::altair {

// The Altair 8800 and the IMSAI 8080.
[[nodiscard]] std::unique_ptr<emu::Core> create_s100_machine(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::altair
