// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// WavPack (.wv): a losslessly compressed recording, as TOSEC keeps some tapes (the Oric's). Decoded with libwavpack
// (BSD-3-Clause) into an ordinary 16-bit PCM WAV, which the WAV reader then turns into a tape's pulses.
[[nodiscard]] bool is_wavpack(std::span<const std::uint8_t> data);
// Throws TapeFormatError if it can't be decoded.
[[nodiscard]] std::vector<std::uint8_t> wavpack_to_wav(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
