// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores {

// The keys of Epson's PX-8 and PX-4 in their places, with the legends of the American machines: nine lines of eight
// contacts.
[[nodiscard]] std::vector<MatrixRow> epson_keyboard_rows(bool px4);

} // namespace vitrine::cores
