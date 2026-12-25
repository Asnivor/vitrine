// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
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

// What the machine's File Control System wrote on the disk: tracks 1 to 40 with ten sectors of 128 bytes each, read out
// of the serial signal as the ROM does.
inline constexpr std::size_t kFcsSectorBytes = 128;
inline constexpr std::size_t kFcsSectorsPerTrack = 10;
inline constexpr std::size_t kFcsBlocks = (kCcvfTracks - 1) * kFcsSectorsPerTrack;
struct FcsSectors {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kFcsBlocks * kFcsSectorBytes);
  std::vector<bool> good = std::vector<bool>(kFcsBlocks); // found, with its check right
};
[[nodiscard]] FcsSectors read_fcs_sectors(const CcvfDisk& disk);

struct FcsFile {
  std::string name; // "MENU.BAS;1"
  std::size_t first_block = 0;
  std::size_t blocks = 0;
  std::size_t bytes = 0; // the last block may not be full
  std::uint16_t load_address = 0;
};
struct FcsDirectory {
  std::string volume;
  std::vector<FcsFile> files;
};
// Nothing if the first block isn't a directory's.
[[nodiscard]] std::optional<FcsDirectory> read_fcs_directory(const FcsSectors& sectors);

} // namespace vitrine::devices
