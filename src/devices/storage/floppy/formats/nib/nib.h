// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// NIB: a 1541 disk as a nibbler read it ("MNIB-1541-RAW", the C64 Preservation Project's format). After a
// 256-byte header (the signature, a version byte, then a (half-track, density) pair per track read), each track
// is 8K of raw GCR bytes as the drive's read electronics framed them, starting after a sync. 8K is more than a
// revolution, so the track is the stretch that repeats: its length is found by matching the read against
// itself, a revolution later, around the speed zone's nominal length. A track read with no sync (unformatted) is
// left empty; one read all sync stays a ring of 1 bits. (The headers are tried first: the distance from a sector
// header to the same header a revolution later, which holds where a slipped bit spoils the byte matching.)
//
// NBZ is a NIB compressed with LZ77 (the format of Marcus Geelnard's Basic Compression Library, as nibtools
// writes it).
[[nodiscard]] bool is_nib(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_nbz(std::span<const std::uint8_t> data);
// Either: an NBZ is decompressed first. Throws GcrFormatError if it isn't one.
[[nodiscard]] GcrDisk load_nib(std::span<const std::uint8_t> data);

// The revolution in one track's raw read: its length in bytes (0 if no stretch repeats), found by matching the
// read against itself near `nominal` bytes on, and where it starts (at a sync, if one allows a whole revolution
// after it).
struct NibRevolution {
  std::size_t start = 0;
  std::size_t length = 0;
};
[[nodiscard]] NibRevolution find_revolution(std::span<const std::uint8_t> raw, std::size_t nominal);

// LZ77 as the Basic Compression Library writes it (a marker byte, then literals, or the marker followed by a
// length and an offset as 7-bit groups); a marker followed by 0 is the marker byte itself.
[[nodiscard]] std::vector<std::uint8_t> lz_decompress(std::span<const std::uint8_t> in);

} // namespace vitrine::devices
