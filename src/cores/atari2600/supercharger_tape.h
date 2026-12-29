// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atari2600 {

// A load of the Supercharger as its images have it: 6K of data, room for the Supercharger's own program, and a page
// with the load's header (at 2000h), the places of its pages (2010h) and their checksums (2040h).
inline constexpr std::size_t kSuperchargerLoad = 8448;

// The loads on a recording of a Supercharger tape, one after another as an image has them, each once. Only those that
// came through whole count. A bit is a cycle of the sound, a longer one for a 1; the lengths are found from the
// recording, which may be upside down as well. Throws std::runtime_error where there is no load.
[[nodiscard]] std::vector<std::uint8_t> read_supercharger_tape(std::vector<std::uint8_t> recording);

// Whether a file is a recording at all, by how it begins: WAV or FLAC.
[[nodiscard]] bool is_recording(std::span<const std::uint8_t> file);

} // namespace vitrine::cores::atari2600
