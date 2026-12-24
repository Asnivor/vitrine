// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::osborne {

// The Osborne Executive, a model of the Osborne core.
[[nodiscard]] std::unique_ptr<emu::Core> make_executive(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::osborne
