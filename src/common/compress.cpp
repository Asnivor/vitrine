// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"

#include <miniz.h>

namespace vitrine {

namespace {

// A miniz heap buffer as a vector (and freed).
std::vector<std::uint8_t> take(void* p, std::size_t size) {
  const auto* b = static_cast<const std::uint8_t*>(p);
  std::vector<std::uint8_t> out(b, b + size);
  mz_free(p);
  return out;
}

// Where a gzip member's deflate stream starts, or 0 if its header isn't whole.
std::size_t gzip_body(std::span<const std::uint8_t> d) {
  if (!is_gzip(d)) {
    return 0;
  }
  // the member header (RFC 1952): 10 bytes, then the optional extra field, name, comment and header CRC
  const std::uint8_t flags = d[3];
  std::size_t at = 10;
  if ((flags & 0x04) != 0) {
    if (at + 2 > d.size()) {
      return 0;
    }
    at += 2 + static_cast<std::size_t>(d[at] | (d[at + 1] << 8));
  }
  for (const std::uint8_t field : {std::uint8_t{0x08}, std::uint8_t{0x10}}) {  // name, comment: NUL-ended
    if ((flags & field) != 0) {
      while (at < d.size() && d[at] != 0) {
        ++at;
      }
      ++at;
    }
  }
  if ((flags & 0x02) != 0) {
    at += 2;
  }
  return at < d.size() ? at : 0;
}

} // namespace

bool is_gzip(std::span<const std::uint8_t> d) { return d.size() > 18 && d[0] == 0x1F && d[1] == 0x8B && d[2] == 8; }

std::optional<std::vector<std::uint8_t>> gunzip(std::span<const std::uint8_t> d) {
  const std::size_t at = gzip_body(d);
  if (at == 0) {
    return std::nullopt;
  }
  std::size_t size = 0;
  void* p = tinfl_decompress_mem_to_heap(d.data() + at, d.size() - at, &size, 0);  // raw deflate
  if (p == nullptr) {
    return std::nullopt;
  }
  return take(p, size);
}

std::optional<std::vector<std::uint8_t>> gunzip_start(std::span<const std::uint8_t> d, std::size_t size) {
  const std::size_t at = gzip_body(d);
  if (at == 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> out(size);
  mz_stream stream{};
  stream.next_in = d.data() + at;
  stream.avail_in = static_cast<unsigned int>(d.size() - at);
  stream.next_out = out.data();
  stream.avail_out = static_cast<unsigned int>(out.size());
  if (mz_inflateInit2(&stream, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) { // raw deflate
    return std::nullopt;
  }
  const int result = mz_inflate(&stream, MZ_SYNC_FLUSH);
  const std::size_t written = out.size() - stream.avail_out;
  mz_inflateEnd(&stream);
  if (result != MZ_OK && result != MZ_STREAM_END && result != MZ_BUF_ERROR) {
    return std::nullopt;
  }
  out.resize(written);
  return out;
}

std::optional<std::vector<std::uint8_t>> zlib_inflate(std::span<const std::uint8_t> d) {
  std::size_t size = 0;
  void* p = tinfl_decompress_mem_to_heap(d.data(), d.size(), &size, TINFL_FLAG_PARSE_ZLIB_HEADER);
  if (p == nullptr) {
    return std::nullopt;
  }
  return take(p, size);
}

std::optional<std::size_t> zlib_inflate_into(std::span<const std::uint8_t> d, std::span<std::uint8_t> out) {
  const auto written = tinfl_decompress_mem_to_mem(out.data(), out.size(), d.data(), d.size(), TINFL_FLAG_PARSE_ZLIB_HEADER);
  if (written == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) {
    return std::nullopt;
  }
  return written;
}

std::optional<std::vector<std::uint8_t>> zlib_deflate(std::span<const std::uint8_t> d) {
  mz_ulong size = mz_compressBound(static_cast<mz_ulong>(d.size()));
  std::vector<std::uint8_t> out(size);
  if (mz_compress2(out.data(), &size, d.data(), static_cast<mz_ulong>(d.size()), MZ_BEST_COMPRESSION) != MZ_OK) {
    return std::nullopt;
  }
  out.resize(size);
  return out;
}

std::optional<std::vector<std::uint8_t>> gzip(std::span<const std::uint8_t> d) {
  // a zlib stream's raw deflate, between gzip's header and its trailer (CRC-32, size)
  const auto z = zlib_deflate(d);
  if (!z || z->size() < 6) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> out = {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 2, 0xFF};
  out.insert(out.end(), z->begin() + 2, z->end() - 4);
  const auto crc = static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, d.data(), d.size()));
  const auto n = static_cast<std::uint32_t>(d.size());
  for (const auto v : {crc, n}) {
    for (int i = 0; i < 4; ++i) {
      out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
  }
  return out;
}

} // namespace vitrine
