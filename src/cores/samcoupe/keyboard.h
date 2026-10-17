// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::sam {

// The SAM Coupé's keyboard as printed (72 keys over the 69 of the matrix: two SHIFTs, two SYMBOLs,
// a second full stop in the cursor block), for the on-screen keyboard: the main block, a gap, and
// the F-keys and cursor keys at the right. Shape "sam".
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::sam
