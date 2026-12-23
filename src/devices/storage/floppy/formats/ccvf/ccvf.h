// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The Compucolor II's disks as "Compucolor Virtual Floppy Disk" images (.ccvf): text, in which each of the 41 tracks is
// the level of the serial line at each bit's time, the first in bit 0. The drive has no data separator: a track is one
// turn of a serial signal of 76800 bits a second.
inline constexpr std::size_t kCcvfTracks = 41;
inline constexpr std::size_t kCcvfTrackBytes = 1920;
inline constexpr std::size_t kCcvfTrackBits = kCcvfTrackBytes * 8;

struct CcvfDisk {
  std::string heading; // the lines before the first track: the format's name and the labels
  std::vector<std::uint8_t> levels = std::vector<std::uint8_t>(kCcvfTracks * kCcvfTrackBytes, 0xFF);
};

[[nodiscard]] bool is_ccvf(std::span<const std::uint8_t> image);
// Throws std::runtime_error for an image it can't read.
[[nodiscard]] CcvfDisk read_ccvf(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> write_ccvf(const CcvfDisk& disk);

} // namespace vitrine::devices
