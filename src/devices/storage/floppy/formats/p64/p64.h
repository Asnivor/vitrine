// SPDX-License-Identifier: Zlib AND GPL-3.0-or-later
// Copyright (c) 2011-2012, Benjamin Rosseaux
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE @ 24875d3bab
//               src/lib/p64/p64.c and p64.h (the P64 reference implementation by Benjamin 'BeRo' Rosseaux),
// zlib licence (licenses/p64-zlib.txt). Altered: rewritten in C++ for Vitrine, as described in README.md.

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// P64 ("P64-1541"): a 1541 disk as flux, each half-track a ring of pulses (flux reversals) placed in 16 MHz ticks
// on a revolution of 3,200,000 (300 rpm), each with a strength (0xFFFFFFFF a sure pulse). The format of VICE's P64
// reference implementation: a header (signature, version 0, flags: bit 0 write protected, bit 1 two sides; the
// chunks' size and CRC-32), then chunks "HTP" + half-track (2-85, bit 7 the second side) holding the track's pulses
// range coded, and "DONE".
struct P64Pulse {
  std::uint32_t position = 0;  // 16 MHz ticks from the index, below P64Image::kRotation
  std::uint32_t strength = 0;
};

struct P64Image {
  static constexpr std::uint32_t kRotation = 3'200'000;
  static constexpr int kFirstHalfTrack = 2;  // track 1
  static constexpr int kLastHalfTrack = 85;  // track 42.5
  bool write_protected = false;
  int sides = 1;
  // [side][half-track]: each ring's pulses in order of position
  std::array<std::array<std::vector<P64Pulse>, kLastHalfTrack + 1>, 2> tracks;

  // A pulse at `position` (taken modulo a revolution), in order; one already there takes the new strength.
  void add_pulse(int side, int half_track, std::uint32_t position, std::uint32_t strength);
};

[[nodiscard]] bool is_p64(std::span<const std::uint8_t> data);
// The pulses. Throws GcrFormatError if the image is not a P64 or a chunk is damaged (a bad CRC).
[[nodiscard]] P64Image parse_p64(std::span<const std::uint8_t> data);
// The image as a P64 file, every half-track of each side written (an empty one with no pulses).
[[nodiscard]] std::vector<std::uint8_t> write_p64(const P64Image& image);

// The tracks as the 1541's read electronics turn the pulses into bits (the reference's
// P64PulseStreamConvertToGCRWithLogic): a 16 MHz counter loaded with the track's speed zone at each pulse, a bit
// every four of its rounds, a 1 where a pulse came. Each whole track takes its standard zone. A half-track with no
// pulses is left empty.
[[nodiscard]] GcrDisk load_p64(std::span<const std::uint8_t> data);
// The tracks as pulses (P64PulseStreamConvertFromGCR): a pulse in the middle of each 1 bit's cell, the track's bits
// spread evenly over the revolution.
[[nodiscard]] std::vector<std::uint8_t> to_p64(const GcrDisk& disk);

} // namespace vitrine::devices
