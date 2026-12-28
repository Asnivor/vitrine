// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/upd7801/upd7801_disassembler.h"

#include <cstdint>
#include <functional>

namespace vitrine::devices {

// The same for the uPD7810 and its kin.
[[nodiscard]] Upd7801Disassembly disassemble_upd7810(std::uint16_t address,
                                                     const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
