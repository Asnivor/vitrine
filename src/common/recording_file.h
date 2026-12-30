// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Recordings of sound that tapes are kept in, beside WAV: AIFF (the Macintosh's) and FLAC.
namespace vitrine {

[[nodiscard]] bool is_packed_recording(std::span<const std::byte> data);

// How long the WAV of it is, header and all, and that WAV, of 16 bits. Both throw std::runtime_error.
[[nodiscard]] std::uint64_t recording_wav_size(std::span<const std::byte> data);
[[nodiscard]] std::vector<std::byte> recording_to_wav(std::span<const std::byte> data);

} // namespace vitrine
