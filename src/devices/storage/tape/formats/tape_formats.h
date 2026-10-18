// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

// A tape image that could not be read; the message is for the user.
class TapeFormatError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Each reader turns a whole image into its blocks, timed in 3.5 MHz T-states, and throws
// TapeFormatError on a malformed file.
[[nodiscard]] std::vector<TapeBlock> read_tap(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_tzx(std::span<const std::uint8_t> data);  // also the CPC's .cdt
[[nodiscard]] std::vector<TapeBlock> read_tzx(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_pzx(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_pzx(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_csw(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_csw(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_wav(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_wav(std::span<const std::uint8_t> data);
// UEF, the Acorn machines' tape image (gzipped or not): its chunks as FSK pulses (a 1 is two cycles of
// 2400 Hz, a 0 one of 1200 Hz, at 1200 baud; four times as many at 300), carrier tones and gaps.
[[nodiscard]] bool is_uef(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<TapeBlock> read_uef(std::span<const std::uint8_t> data);

// Identifies the format by content (TZX/CDT, PZX, CSW, WAV, UEF signatures), falling back to .tap,
// which has none.
[[nodiscard]] std::vector<TapeBlock> read_tape(std::span<const std::uint8_t> data);

namespace tape_detail {

// Little-endian reads that throw TapeFormatError rather than run off the end.
std::uint16_t word(std::span<const std::uint8_t> d, std::size_t at);
std::int32_t int32(std::span<const std::uint8_t> d, std::size_t at);
std::uint8_t byte(std::span<const std::uint8_t> d, std::size_t at);
std::string ascii(std::span<const std::uint8_t> d, std::size_t at, std::size_t length);
std::vector<std::uint8_t> bytes(std::span<const std::uint8_t> d, std::size_t at, std::size_t length);

// Milliseconds to 3.5 MHz T-states at the Spectrum's frame rate (69888 x 50 per second).
inline int translate_pause(int ms) { return static_cast<int>(ms * (69888.0 * 50.0 / 1000.0)); }

// The .tap description entries for a standard data block (header/data/other).
void describe_tap_block(TapeBlock& block, std::span<const std::uint8_t> payload);

// Decompresses CSW v2 pulse data (RLE copy or Z-RLE, a zlib stream) into `out`.
void csw_v2_pulses(std::span<const std::uint8_t> src, std::vector<std::uint8_t>& out, int compression, int pulses);

} // namespace tape_detail

} // namespace vitrine::devices
