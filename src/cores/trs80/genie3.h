// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <memory>
#include <vector>

namespace vitrine::cores::trs80 {

// EACA's Genie III of 1982, which the "trs80" core offers as a model. It shares the TRS-80's keyboard addresses and disk
// registers, but its picture, its memory and its ports are its own.
[[nodiscard]] std::unique_ptr<emu::Core> make_genie3(const emu::CoreCreateParams& params);

// The keys of the German machine, in their places.
[[nodiscard]] std::vector<MatrixRow> genie3_keyboard_rows();

} // namespace vitrine::cores::trs80
