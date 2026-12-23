// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The Larken LDOS disk system for the ZX81, as the LDOS ROM at &3800-&3FFF uses it.
//
// The ROM was disassembled, as no schematic is known. It bit-bangs the drive's stepper through port
// &45 (the manual's port 69) and moves whole tracks of 1,984 bytes through the 2K buffer at
// &3000-&37FF, so an image is the 80 logical tracks in order: track n is cylinder n>>1 and side
// n&1 (Settrk at &39BA steps track>>1 and uses bit 0 for side select; Nexttrk at &39AB steps when
// the old track number is odd). Each track is the ROM's 24-byte header plus its 1,960 data bytes
// (Loadbuffer &38D2 reads 0x7C0 bytes at &3040; Savebuffer &3943 writes them).
inline constexpr int kLarkenTracks = 80;
inline constexpr int kLarkenCylinders = kLarkenTracks / 2;
inline constexpr int kLarkenTrackBytes = 1984;
inline constexpr int kLarkenImageBytes = kLarkenTracks * kLarkenTrackBytes;
inline constexpr int kLarkenBufferBytes = 0x800;

bool is_larken_image(std::span<const std::uint8_t> image);
std::vector<std::uint8_t> blank_larken_image();

struct LarkenFile {
  std::string name;
  std::vector<int> tracks; // 1-79, in the order the directory cell lists them
  int blocks = 0;          // the directory's block count: its track-list bytes
  int size = 0;            // the sum of the tracks' header lengths, when their headers are there
};

struct LarkenDirectory {
  std::vector<LarkenFile> files;
  int free_tracks = 0;
};

// The catalogue on track 0: its 80-byte track map and 52 name cells, decoded as LDOS DIRECTORY
// shows them. An image of the wrong size gives an empty directory.
LarkenDirectory read_larken_directory(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
