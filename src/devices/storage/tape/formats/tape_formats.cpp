// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/MediaConverter.cs,
//               Media/Tape/CSW/CswConverter.cs (ProcessCSWV2), Media/Tape/TAP/TapConverter.cs (descriptions)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/tape/formats/tape_formats.h"

#include <miniz.h>

#include <algorithm>
#include <format>

namespace vitrine::devices {

namespace tape_detail {

namespace {

void need(std::span<const std::uint8_t> d, std::size_t at, std::size_t n) {
  if (at > d.size() || n > d.size() - at) {
    throw TapeFormatError("the tape image is truncated or damaged");
  }
}

} // namespace

std::uint8_t byte(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 1);
  return d[at];
}

std::uint16_t word(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 2);
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

std::int32_t int32(std::span<const std::uint8_t> d, std::size_t at) {
  need(d, at, 4);
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(d[at]) | (static_cast<std::uint32_t>(d[at + 1]) << 8) |
                                   (static_cast<std::uint32_t>(d[at + 2]) << 16) |
                                   (static_cast<std::uint32_t>(d[at + 3]) << 24));
}

std::string ascii(std::span<const std::uint8_t> d, std::size_t at, std::size_t length) {
  need(d, at, length);
  return std::string(reinterpret_cast<const char*>(d.data() + at), length);
}

std::vector<std::uint8_t> bytes(std::span<const std::uint8_t> d, std::size_t at, std::size_t length) {
  // As BizHawk's Skip/Take: a block that claims more than the file holds gets what there is.
  if (at >= d.size()) {
    return {};
  }
  length = std::min(length, d.size() - at);
  return {d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + length)};
}

void describe_tap_block(TapeBlock& block, std::span<const std::uint8_t> payload) {
  if (payload.empty()) {
    return;
  }
  const auto size = payload.size();
  if (payload[0] == 0x00 && size == 19) {
    // A ROM header: BizHawk builds a description here and then never stores it, so nor do we.
  } else if (payload[0] == 0xFF) {
    block.add_info(TapeInfo::DataBytes, std::to_string(static_cast<int>(size) - 2) + " Bytes");
  } else {
    block.add_info(TapeInfo::Undefined, std::format("#{:02X} block, {} bytes", payload[0], size));
  }
}

void csw_v2_pulses(std::span<const std::uint8_t> src, std::vector<std::uint8_t>& out, int compression, int pulses) {
  if (compression == 1) {
    const auto n = std::min({static_cast<std::size_t>(std::max(pulses, 0)), src.size(), out.size()});
    std::copy_n(src.begin(), n, out.begin());
  } else if (compression == 2) {
    // Z-RLE: a zlib stream.
    const auto written = tinfl_decompress_mem_to_mem(out.data(), out.size(), src.data(), src.size(),
                                                     TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (written == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) {
      throw TapeFormatError("the CSW data could not be decompressed");
    }
  } else {
    throw TapeFormatError("unknown CSW compression type");
  }
}

} // namespace tape_detail

std::vector<TapeBlock> read_tape(std::span<const std::uint8_t> data) {
  if (is_tzx(data)) {
    return read_tzx(data);
  }
  if (is_pzx(data)) {
    return read_pzx(data);
  }
  if (is_csw(data)) {
    return read_csw(data);
  }
  if (is_wav(data)) {
    return read_wav(data);
  }
  return read_tap(data);
}

} // namespace vitrine::devices
