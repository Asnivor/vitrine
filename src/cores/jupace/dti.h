// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::jupace {

// Simon Owen's Deep Thought disk image (.dti): a byte-level decoding of a 5.25" disk recorded through the
// Deep Thought interface's MC6850 ACIA, not a sector dump. The facts are from deepthought/dti.txt:
//   Header: "H2G2", tracks per side, disk sides, track block size (little-endian 16-bit), then the tracks.
//   Track: flags byte (bit 0: framing/parity error; bit 1: block checksum error), used data length
//   (little-endian 16-bit), the decoded UART bytes, zero-padded to the track block size.
// The track data starts at the FF sync bytes and ends at the first long idle after the block. Tracks are
// stored as cylinder 0 head 0, cylinder 1 head 0, ...: side-major, which this reader keeps.
struct DtiTrack {
  std::uint8_t flags = 0;
  std::vector<std::uint8_t> data;
};

struct DtiImage {
  std::uint8_t tracks_per_side = 40;
  std::uint8_t sides = 1;
  std::uint16_t track_block_size = 2304;
  // side * tracks_per_side + cylinder
  std::vector<DtiTrack> tracks;

  [[nodiscard]] const DtiTrack* find(int cylinder, int side) const;
  [[nodiscard]] DtiTrack* find(int cylinder, int side);
};

// Whether the image starts with the format's H2G2 signature.
[[nodiscard]] bool is_dti(std::span<const std::uint8_t> data);

// Decodes a .dti. Both layouts found in the wild (the track block size including the three-byte track header,
// and the header followed by a track block size of data) are accepted, chosen by the file's size. Throws
// std::runtime_error with a message for the user.
[[nodiscard]] DtiImage read_dti(std::span<const std::uint8_t> data);

// Writes a .dti with each track block the declared track block size including its three-byte header.
[[nodiscard]] std::vector<std::uint8_t> write_dti(const DtiImage& image);

// An empty disk: every track absent, the header as given.
[[nodiscard]] DtiImage blank_dti(std::uint8_t tracks_per_side = 40, std::uint8_t sides = 1,
                                 std::uint16_t track_block_size = 2304);

// One file in the Deep Thought DOS catalogue (the 511 bytes the DOS keeps on tracks 0 and 1).
struct DtiFile {
  std::string name;
  std::uint16_t length = 0;
  std::uint16_t address = 0;  // 0: a dictionary file
  int number = 0;             // 1-based file number
};

struct DtiCatalogue {
  int tracks = 0;  // the DOS's track count (tracks 0 and 1 hold the catalogue)
  int block_length = 0;
  std::vector<DtiFile> files;
  std::vector<std::uint8_t> track_files;  // the file number of each track from 2 up (0: free)
  std::int64_t free_bytes = 0;
};

// The data bytes of a track's block: after the FF sync bytes and the 2A header.
[[nodiscard]] std::span<const std::uint8_t> dti_block_data(const DtiTrack& track);

// Reads the catalogue from track 0 (or track 1, the DOS's second copy). nullopt when the disk is not
// formatted by the DOS.
[[nodiscard]] std::optional<DtiCatalogue> dti_catalogue(const DtiImage& image);

} // namespace vitrine::cores::jupace
