// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::media {

// A sound that is kept as samples, of one channel (several are mixed).
struct Sample {
  std::string name; // "WAV sound"
  std::vector<std::int16_t> samples;
  int rate = 0;
  [[nodiscard]] double seconds() const { return static_cast<double>(samples.size()) / rate; }
};
// WAV (PCM), the Amiga's 8SVX, Sun's AU and Creative's VOC; nothing for anything else.
[[nodiscard]] std::optional<Sample> read_sample(std::span<const std::uint8_t> file);
// As a WAV file.
[[nodiscard]] std::vector<std::uint8_t> wav_file(std::span<const std::int16_t> samples, int rate);

} // namespace vitrine::media
