// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::poisk {

// The Poisk's keyboard, in its case, as the ROMs of 1991 know it: eight lines of twelve contacts.
[[nodiscard]] std::vector<MatrixRow> poisk_keys();
// The MS 1502's MS 7007.3: twelve lines of eight.
[[nodiscard]] std::vector<MatrixRow> ms1502_keys();

} // namespace vitrine::cores::poisk
