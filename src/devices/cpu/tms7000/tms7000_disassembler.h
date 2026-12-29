// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Tim Lindner
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms7000/7000dasm.cpp, 7000dasm.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/tms7000/tms7000.h"

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Tms7000Disassembly {
  std::string text;  // "MOV R12,A", "BR >F800", "TRAP 23"
  int length = 1;    // bytes
};

// One instruction at `address`, read through `peek` (no side effects), in MAME's notation. On the
// EXL 100's TMS7020 variant opcode D7 is LVDP rather than SWAP R.
[[nodiscard]] Tms7000Disassembly disassemble_tms7000(std::uint16_t address,
                                                      const std::function<std::uint8_t(std::uint16_t)>& peek,
                                                      Tms7000Variant variant = Tms7000Variant::Tms7000);

} // namespace vitrine::devices
