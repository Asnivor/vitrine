// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Shaeon (Carlos Palmero)
// Derived from: MiSTer EXL100_MiSTer @ eb89b79071 rtl/exl100/tools/hacer_7042.py and docs/EXELTEL.md
//               (the rebuilt TMS7042 internal ROM: the un-swapped TMS7041 plus the Exeltel
//               patches the system ROM expects)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <vector>

namespace vitrine::cores::exl100 {

// Builds the Exeltel's TMS7042 internal ROM (4 KiB) from the I/O CPU ROM image the host
// supplied. No real TMS7042 has ever been dumped: the file MAME calls exeltel_7042.bin is the
// EXL 100's TMS7041 with two address lines crossed, so it is un-swapped here, and the good
// TMS7041 is accepted as is. Either way the same Exeltel patches are then applied in memory.
// Throws std::runtime_error if the dump is not one of those two known images or is not the
// expected TMS7041 code.
[[nodiscard]] std::vector<std::uint8_t> build_tms7042(std::vector<std::uint8_t> dump);

} // namespace vitrine::cores::exl100
