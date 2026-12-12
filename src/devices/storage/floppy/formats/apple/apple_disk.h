// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::apple_disk {

// One circular stream of flux-transition cells, MSB first in storage.
struct Track {
  std::vector<std::uint8_t> bytes;
  std::uint32_t cells = 0;

  bool bit(std::uint32_t at) const { return (bytes[at / 8] >> (7 - at % 8)) & 1; }
  void set(std::uint32_t at, bool value) {
    const auto mask = static_cast<std::uint8_t>(0x80 >> (at % 8));
    bytes[at / 8] = static_cast<std::uint8_t>((bytes[at / 8] & ~mask) | (value ? mask : 0));
  }
};

class Image {
public:
  static Image load(std::span<const std::uint8_t> data, std::string_view extension);
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> export_image() const;
  [[nodiscard]] const std::string& extension() const { return extension_; }
  [[nodiscard]] std::optional<std::size_t> track_number(unsigned quarter_track) const;
  [[nodiscard]] const Track* track(unsigned quarter_track) const;
  [[nodiscard]] unsigned bit_time() const { return bit_time_; } // 125 ns units
  [[nodiscard]] bool has_recorded_timing() const { return !woz_offsets_.empty(); }
  [[nodiscard]] unsigned cylinders() const { return cylinders_; }
  [[nodiscard]] bool write_protected() const { return protected_; }
  void set_write_protected(bool protect) { protected_ = protect; }
  void write(unsigned quarter_track, std::uint32_t cell, bool value);
  void sync_state(emu::StateArchive& archive);

private:
  std::string extension_;
  std::vector<std::uint8_t> original_;
  std::vector<Track> tracks_;
  std::vector<std::size_t> woz_offsets_;
  std::array<std::uint8_t, 160> map_{};
  std::vector<bool> dirty_;
  unsigned bit_time_ = 32, cylinders_ = 0;
  bool protected_ = false;
};

} // namespace vitrine::devices::apple_disk
