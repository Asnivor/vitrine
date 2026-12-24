// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::pk8000 {

// The states that an instruction waits for the picture, which has the memory first. They depend on where the
// instruction's code is (`ram`, or the ROM and the slots), and on whether the picture reads in the rhythm of the modes
// with wide borders (`busy`) or in the other's. `states` is what the instruction took without them, which says whether
// a condition was met.
[[nodiscard]] int wait_states(std::uint8_t opcode, int states, bool ram, bool busy);

} // namespace vitrine::cores::pk8000
