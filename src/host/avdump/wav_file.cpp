// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/avdump/wav_file.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::host {

std::filesystem::path numbered_file(const std::filesystem::path& path, int number) {
  if (number == 0) {
    return path;
  }
  auto name = path.stem();
  name += "_" + std::to_string(number);
  name += path.extension();
  return path.parent_path() / name;
}

void WavFile::open(const std::filesystem::path& path, std::uint32_t rate) {
  rate_ = rate;
  data_bytes_ = 0;
  out_.open(path, std::ios::binary | std::ios::trunc);
  if (!out_) {
    throw std::runtime_error("could not create " + path.string());
  }
  write_header(0);
}

void WavFile::write(std::span<const std::int16_t> samples) {
  out_.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size_bytes()));
  data_bytes_ += samples.size_bytes();
}

void WavFile::close() {
  if (!out_.is_open()) {
    return;
  }
  out_.seekp(0);
  write_header(data_bytes_);
  out_.close();
}

void WavFile::put32(std::uint32_t value) {
  put16(static_cast<std::uint16_t>(value));
  put16(static_cast<std::uint16_t>(value >> 16));
}

void WavFile::put16(std::uint16_t value) {
  const char bytes[2] = {static_cast<char>(value), static_cast<char>(value >> 8)};
  out_.write(bytes, 2);
}

void WavFile::write_header(std::uint64_t data_bytes) {
  // Capped at the 4 GB a RIFF file can say it holds.
  const auto data = static_cast<std::uint32_t>(std::min<std::uint64_t>(data_bytes, 0xFFFFFFFFull - 36));
  out_.write("RIFF", 4);
  put32(36 + data);
  out_.write("WAVEfmt ", 8);
  put32(16);
  put16(1); // PCM
  put16(2); // stereo
  put32(rate_);
  put32(rate_ * 4);
  put16(4);
  put16(16);
  out_.write("data", 4);
  put32(data);
}

} // namespace vitrine::host
