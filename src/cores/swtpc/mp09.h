// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::swtpc {

// The same cabinet with the MP-09 processor board: a 6809 and SBUG.
std::unique_ptr<emu::Core> create_mp09(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::swtpc
