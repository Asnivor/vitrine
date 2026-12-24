// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <memory>
#include <vector>

namespace vitrine::cores::trs80 {

// Lobo Systems' MAX-80 of 1982, which the "trs80" core offers as a model. It shares the TRS-80's keyboard matrix and its
// LDOS, but none of its circuits, so it is a machine of its own.
[[nodiscard]] std::unique_ptr<emu::Core> make_max80(const emu::CoreCreateParams& params);

// Its 77 keys, in their places.
[[nodiscard]] std::vector<MatrixRow> max80_keyboard_rows();

} // namespace vitrine::cores::trs80
