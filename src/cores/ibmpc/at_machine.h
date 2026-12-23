// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::ibmpc {

// The PC AT and its successors, on an 80286, 80386SX, 80386DX or 80486 as the model and its settings say.
[[nodiscard]] std::unique_ptr<emu::Core> make_at_machine(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ibmpc
