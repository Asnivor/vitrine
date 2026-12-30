// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/lib/formats/coco_cas.cpp, coco_cas.h (the CoCo CAS block finder and modulated waveform)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
// C++ tape-block output in Vitrine's tape format, the MC-10/Alice signal as square-wave half-periods and the
// blocks named from their namefile headers.

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mc10 {

// A .c10/.cas/.k7 image as Vitrine tape blocks: the CAS blocks found bit by bit (MAME's get_cas_block), each
// played as MAME's coco_cas does: 128 bytes of &55 leader before a file block (and one second of silence before
// a name block or the first file block), the sync bytes &55 &3C, the block's bytes (type, length, data,
// checksum) at the MC-10's tape tones (a 0 bit one cycle of 1200 Hz, a 1 bit one cycle of 2400 Hz, as the ROM's
// CSAVE writes them), and a trailing &55. Anything after the last valid block is played as raw modulated bytes.
// Throws devices::TapeFormatError on malformed input.
[[nodiscard]] std::vector<devices::TapeBlock> read_mc10_cas(std::span<const std::uint8_t> data);

// Whether the image looks like a CoCo/MC-10 CAS (a leader of &55 then the sync byte &3C near the start).
[[nodiscard]] bool is_mc10_cas(std::span<const std::uint8_t> data);

} // namespace vitrine::cores::mc10
