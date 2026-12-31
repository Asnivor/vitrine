// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// HxC stream files: Pauline's flux dumps, one per track and side ("trackNN.S.hxcstream"). The file
// is a run of chunks: a 12-byte header ("CHKH", the chunk's size, a packet number), blocks, and a
// CRC-32 in the last four bytes. A block opens with its type and payload size:
//   0  metadata text, which may say "sample_rate_hz 50000000" instead of the default 25 MHz;
//   1  an LZ4-packed IO dump of 16-bit words, one per 16 sample ticks, bit 0 the index;
//   2  an LZ4-packed pulse stream, after packed size, unpacked size and pulse count.
// A pulse is a variable-length tick count: 0xxxxxxx is 7 bits (zero skipped), 10xxxxxx adds a byte,
// 110xxxxx two, 1110xxxx three. Revolutions at index pulses are compared as for KryoFlux streams.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {

namespace {

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t o) {
  return static_cast<std::uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16)) | (static_cast<std::uint32_t>(d[o + 3]) << 24);
}

bool is_chunk(std::span<const std::uint8_t> d, std::size_t p) {
  return d[p] == 'C' && d[p + 1] == 'H' && d[p + 2] == 'K' && d[p + 3] == 'H';
}

void decode_pulses(std::span<const std::uint8_t> raw, std::uint32_t count, std::vector<std::int64_t>& into) {
  std::size_t k = 0;
  for (std::uint32_t l = 0; l < count && k < raw.size(); ++l) {
    const int c = raw[k++];
    if ((c & 0x80) == 0) {
      if (c != 0) {
        into.push_back(c);
      }
    } else if ((c & 0xC0) == 0x80) {
      if (k >= raw.size()) {
        break;
      }
      into.push_back(((c & 0x3F) << 8) | raw[k++]);
    } else if ((c & 0xE0) == 0xC0) {
      if (k + 1 >= raw.size()) {
        break;
      }
      into.push_back(((c & 0x1F) << 16) | (raw[k] << 8) | raw[k + 1]);
      k += 2;
    } else if ((c & 0xF0) == 0xE0) {
      if (k + 2 >= raw.size()) {
        break;
      }
      into.push_back((static_cast<std::int64_t>(c & 0x0F) << 24) | (static_cast<std::int64_t>(raw[k]) << 16) |
                     (static_cast<std::int64_t>(raw[k + 1]) << 8) | raw[k + 2]);
      k += 3;
    }
  }
}

} // namespace

// The LZ4 block format: a token (literal length high nibble, match length less 4 low), each nibble of
// 15 extended by bytes summed until one is not 255; the literals; a 16-bit LE back offset and the
// match, copied byte by byte so it may overlap itself. The last sequence has literals only.
std::vector<std::uint8_t> lz4_block_decode(std::span<const std::uint8_t> src, std::size_t output_size) {
  constexpr std::size_t kLongestOutput = 16 * 1024 * 1024;
  if (output_size > kLongestOutput) {
    throw DiskFormatError("an LZ4 block in the flux stream is too large");
  }
  std::vector<std::uint8_t> dst(output_size);
  std::size_t s = 0;
  std::size_t o = 0;
  const auto byte = [&]() -> int {
    if (s >= src.size()) {
      throw DiskFormatError("an LZ4 block in the flux stream is truncated");
    }
    return src[s++];
  };
  while (s < src.size()) {
    const int token = byte();
    std::size_t literals = static_cast<std::size_t>(token >> 4);
    if (literals == 15) {
      int b = 0;
      do {
        b = byte();
        literals += static_cast<std::size_t>(b);
      } while (b == 255 && s < src.size());
    }
    if (o + literals > dst.size() || s + literals > src.size()) {
      throw DiskFormatError("an LZ4 block in the flux stream overruns");
    }
    std::copy_n(src.begin() + static_cast<std::ptrdiff_t>(s), literals, dst.begin() + static_cast<std::ptrdiff_t>(o));
    s += literals;
    o += literals;
    if (s >= src.size()) {
      break;
    }
    const int offset_lo = byte();
    const std::size_t offset = static_cast<std::size_t>(offset_lo | (byte() << 8));
    if (offset == 0 || offset > o) {
      throw DiskFormatError("an LZ4 block in the flux stream has a bad offset");
    }
    std::size_t match = static_cast<std::size_t>(token & 0x0F) + 4;
    if ((token & 0x0F) == 15) {
      int b = 0;
      do {
        b = byte();
        match += static_cast<std::size_t>(b);
      } while (b == 255 && s < src.size());
    }
    if (o + match > dst.size()) {
      throw DiskFormatError("an LZ4 block in the flux stream overruns");
    }
    for (std::size_t i = 0; i < match; ++i, ++o) {
      dst[o] = dst[o - offset];
    }
  }
  return dst;
}

bool is_hxc_stream(std::span<const std::uint8_t> d) { return d.size() >= 16 && is_chunk(d, 0); }

std::shared_ptr<const MfmTrack> decode_hxc_stream_track(std::span<const std::uint8_t> d) {
  std::vector<std::int64_t> pulses;
  std::vector<std::uint16_t> io;
  double tick_ns = 40.0;

  std::size_t pos = 0;
  while (pos + 16 <= d.size() && is_chunk(d, pos)) {
    const std::size_t size = le32(d, pos + 4);
    if (size < 16 || pos + size > d.size()) {
      break;
    }
    const std::size_t end = pos + size - 4;
    std::size_t p = pos + 12;
    while (p + 8 <= end) {
      const auto type = le32(d, p);
      const std::size_t payload = le32(d, p + 4);
      if (type == 0) {
        const auto n = std::min(payload, end - p - 8);
        const std::string_view meta(reinterpret_cast<const char*>(d.data() + p + 8), n);
        if (meta.find("sample_rate_hz 50000000") != std::string_view::npos) {
          tick_ns = 20.0;
        }
      } else if (type == 1 && p + 16 <= end) {
        const std::size_t packed = le32(d, p + 8);
        const std::size_t unpacked = le32(d, p + 12);
        if (p + 16 + packed > d.size()) {
          throw DiskFormatError("the HxC stream is truncated");
        }
        const auto raw = lz4_block_decode(d.subspan(p + 16, packed), unpacked);
        for (std::size_t i = 0; i + 1 < raw.size(); i += 2) {
          io.push_back(static_cast<std::uint16_t>(raw[i] | (raw[i + 1] << 8)));
        }
      } else if (type == 2 && p + 20 <= end) {
        const std::size_t packed = le32(d, p + 8);
        const std::size_t unpacked = le32(d, p + 12);
        const auto count = le32(d, p + 16);
        if (p + 20 + packed > d.size()) {
          throw DiskFormatError("the HxC stream is truncated");
        }
        const auto raw = lz4_block_decode(d.subspan(p + 20, packed), unpacked);
        decode_pulses(raw, count, pulses);
      }
      p += payload + 8;
    }
    pos += size;
  }
  if (pulses.empty()) {
    return nullptr;
  }

  // Index pulses: each rising edge of IO bit 0, at 16 ticks per word, mapped to the pulse it falls in.
  std::vector<int> cuts;
  std::int64_t ticks = 0;
  std::size_t j = 0;
  bool index = false;
  for (std::size_t i = 0; i < io.size(); ++i) {
    const bool now = (io[i] & 1) != 0;
    if (now && !index) {
      while (ticks < static_cast<std::int64_t>(i) * 16 && j < pulses.size()) {
        ticks += pulses[j++];
      }
      cuts.push_back(static_cast<int>(j));
    }
    index = now;
  }

  std::vector<std::int64_t> flux;
  flux.reserve(pulses.size());
  for (const auto t : pulses) {
    flux.push_back(static_cast<std::int64_t>(static_cast<double>(t) * tick_ns));
  }
  return best_revolution(flux, cuts, nominal_cell_time(flux));
}

} // namespace vitrine::devices
