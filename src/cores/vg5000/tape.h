// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::vg5000 {

// Whether an image starts with the VG-5000's .k7 signature (the D3 bytes of its first head block).
[[nodiscard]] bool is_k7(std::span<const std::uint8_t> data);
// Reads a .k7 cassette image as blocks of the tape deck's pulses: MAME's vg5k_cas.cpp waveform (44.1 kHz
// samples, 5 samples for a short half-cycle and 10 for a long one, each byte ending with the four-short and
// one-long end-of-byte cycle) turned into 3.5 MHz T-states. One block per head or data block.
[[nodiscard]] std::vector<devices::TapeBlock> read_k7(std::span<const std::uint8_t> image, const std::string& name);
// The VG-5000's tape formats: .k7, else the shared readers (WAV, CSW, TZX...).
[[nodiscard]] std::vector<devices::TapeBlock> read_vg5000_tape(std::span<const std::uint8_t> image,
                                                             const std::string& name);

} // namespace vitrine::cores::vg5000
