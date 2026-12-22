// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>

namespace vitrine::host {

// "dir/name_3.ext" for "dir/name.ext" (the name itself for 0): the files of a dump that splits.
[[nodiscard]] std::filesystem::path numbered_file(const std::filesystem::path& path, int number);

// A 16-bit stereo PCM WAV file. Its sizes are filled in as it closes.
class WavFile {
public:
  // Throws std::runtime_error if the file can't be made.
  void open(const std::filesystem::path& path, std::uint32_t rate);
  void write(std::span<const std::int16_t> samples);
  void close();
  [[nodiscard]] std::uint64_t data_bytes() const { return data_bytes_; }

private:
  void put32(std::uint32_t value);
  void put16(std::uint16_t value);
  void write_header(std::uint64_t data_bytes);

  std::ofstream out_;
  std::uint32_t rate_ = 0;
  std::uint64_t data_bytes_ = 0;
};

} // namespace vitrine::host
