// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/chd/chd_writer.h"

#include "common/sha1.h"

#include <miniz.h>

#include <algorithm>
#include <format>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kHeaderBytes = 124;
constexpr std::uint32_t kHunkBytes = 4096;
constexpr std::uint32_t kSectorBytes = 512;
constexpr std::uint32_t kZlib = 0x7A6C6962; // "zlib"
constexpr std::uint32_t kGeometry = 0x47444444; // "GDDD"
constexpr std::uint32_t kIsHashed = 0x01000000;
constexpr int kLengthBits = 13; // enough for a hunk's

// How a hunk is kept, in a compressed file's map
constexpr std::uint8_t kByFirstCodec = 0;
constexpr std::uint8_t kAsItIs = 4;

void add(Bytes& to, std::uint64_t value, int bytes) {
  for (int byte = bytes - 1; byte >= 0; --byte) {
    to.push_back(static_cast<std::uint8_t>(value >> (8 * byte)));
  }
}

std::uint16_t crc16(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = 0xFFFF;
  for (const std::uint8_t byte : bytes) {
    crc ^= static_cast<std::uint32_t>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc << 1) ^ ((crc & 0x8000) != 0 ? 0x1021U : 0U);
    }
  }
  return static_cast<std::uint16_t>(crc);
}

class Bits {
public:
  void add(std::uint32_t value, int bits) {
    for (int bit = bits - 1; bit >= 0; --bit) {
      if (used_ == 0) {
        bytes_.push_back(0);
      }
      bytes_.back() |= static_cast<std::uint8_t>((value >> bit & 1) << (7 - used_));
      used_ = (used_ + 1) % 8;
    }
  }
  [[nodiscard]] const Bytes& bytes() const { return bytes_; }

private:
  Bytes bytes_;
  int used_ = 0; // bits of the last byte
};

// Empty if that wouldn't make it shorter.
Bytes deflate(std::span<const std::uint8_t> hunk) {
  Bytes out(hunk.size());
  mz_stream stream{};
  if (mz_deflateInit2(&stream, MZ_DEFAULT_LEVEL, MZ_DEFLATED, -MZ_DEFAULT_WINDOW_BITS, 9, MZ_DEFAULT_STRATEGY) !=
      MZ_OK) {
    throw std::runtime_error("the disk can't be compressed");
  }
  stream.next_in = hunk.data();
  stream.avail_in = static_cast<unsigned>(hunk.size());
  stream.next_out = out.data();
  stream.avail_out = static_cast<unsigned>(out.size());
  const bool whole = mz_deflate(&stream, MZ_FINISH) == MZ_STREAM_END;
  out.resize(whole && stream.total_out < hunk.size() ? stream.total_out : 0);
  mz_deflateEnd(&stream);
  return out;
}

void write(std::ostream& out, std::span<const std::uint8_t> bytes) {
  if (!out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
    throw std::runtime_error("the disk can't be written: is there room for it?");
  }
}

struct Hunk {
  std::uint8_t kept = kByFirstCodec;
  std::uint32_t bytes = 0;
  std::uint16_t crc = 0;
};

// The compressed file's map: a table of codes, which here are the kinds themselves in four bits; each hunk's kind; then
// each one's length and checksum.
Bytes packed_map(std::span<const Hunk> hunks, std::uint64_t first) {
  Bits bits;
  for (int kind = 0; kind < 16; ++kind) {
    bits.add(4, 4);
  }
  Bytes plain;
  std::uint64_t at = first;
  for (const Hunk& hunk : hunks) {
    bits.add(hunk.kept, 4);
    add(plain, hunk.kept, 1);
    add(plain, hunk.bytes, 3);
    add(plain, at, 6);
    add(plain, hunk.crc, 2);
    at += hunk.bytes;
  }
  for (const Hunk& hunk : hunks) {
    if (hunk.kept != kAsItIs) {
      bits.add(hunk.bytes, kLengthBits);
    }
    bits.add(hunk.crc, 16);
  }
  Bytes map;
  add(map, bits.bytes().size(), 4);
  add(map, first, 6);
  add(map, crc16(plain), 2);
  add(map, kLengthBits, 1);
  add(map, 0, 3); // no hunk is another's copy, nor a parent's
  map.insert(map.end(), bits.bytes().begin(), bits.bytes().end());
  return map;
}

} // namespace

std::string chd_geometry(std::uint64_t size) {
  const std::uint64_t sectors = (size + kSectorBytes - 1) / kSectorBytes;
  for (std::uint64_t in_track = 63; in_track >= 8; --in_track) {
    for (std::uint64_t heads = 16; heads >= 1; --heads) {
      if (sectors % (in_track * heads) == 0) {
        return std::format("CYLS:{},HEADS:{},SECS:{},BPS:{}", sectors / (in_track * heads), heads, in_track,
                           kSectorBytes);
      }
    }
  }
  return std::format("CYLS:{},HEADS:16,SECS:63,BPS:{}", (sectors + 16 * 63 - 1) / (16 * 63), kSectorBytes);
}

void write_chd(std::ostream& out, const ChdSource& disk, std::string_view geometry, bool compressed) {
  const std::uint64_t size = (disk.size + kSectorBytes - 1) / kSectorBytes * kSectorBytes;
  const std::uint64_t count = (size + kHunkBytes - 1) / kHunkBytes;
  if (count == 0 || count > 0xFFFFFFFF) {
    throw std::runtime_error("a CHD can't hold a disk of this size");
  }

  // what the disk is
  Bytes about;
  add(about, kGeometry, 4);
  add(about, kIsHashed | (geometry.size() + 1), 4);
  add(about, 0, 8); // nothing more
  about.insert(about.end(), geometry.begin(), geometry.end());
  about.push_back(0);

  // The uncompressed file has room for its map before the disk, at whole hunks; the compressed one has it at the end.
  const std::uint64_t about_at = kHeaderBytes + (compressed ? 0 : count * 4);
  std::uint64_t at = about_at + about.size();
  if (!compressed) {
    at = (at + kHunkBytes - 1) / kHunkBytes * kHunkBytes;
  }
  const std::uint64_t first = at;
  write(out, Bytes(static_cast<std::size_t>(about_at)));
  write(out, about);
  write(out, Bytes(static_cast<std::size_t>(first - about_at - about.size())));

  Sha1 disk_sum;
  std::vector<Hunk> hunks;
  Bytes places; // of the uncompressed hunks, in hunks; 0: it is all zeros and isn't there
  Bytes hunk(kHunkBytes);
  for (std::uint64_t n = 0; n < count; ++n) {
    std::ranges::fill(hunk, std::uint8_t{0});
    const std::uint64_t from = n * kHunkBytes;
    if (from < disk.size) {
      disk.read(from, std::span(hunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(kHunkBytes, disk.size - from))));
    }
    disk_sum.update(std::as_bytes(
        std::span(hunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(kHunkBytes, size - from)))));
    if (compressed) {
      const Bytes packed = deflate(hunk);
      const auto& kept = packed.empty() ? hunk : packed;
      write(out, kept);
      hunks.push_back({packed.empty() ? kAsItIs : kByFirstCodec, static_cast<std::uint32_t>(kept.size()), crc16(hunk)});
      at += kept.size();
    } else if (std::ranges::all_of(hunk, [](std::uint8_t byte) { return byte == 0; })) {
      add(places, 0, 4);
    } else {
      write(out, hunk);
      add(places, at / kHunkBytes, 4);
      at += kHunkBytes;
    }
  }
  if (compressed) {
    write(out, packed_map(hunks, first));
  }

  Bytes header;
  for (const char letter : std::string_view("MComprHD")) {
    header.push_back(static_cast<std::uint8_t>(letter));
  }
  add(header, kHeaderBytes, 4);
  add(header, 5, 4);
  add(header, compressed ? kZlib : 0, 4);
  add(header, 0, 8);
  add(header, 0, 4); // the other codecs
  add(header, size, 8);
  add(header, compressed ? at : kHeaderBytes, 8); // the map
  add(header, about_at, 8);
  add(header, kHunkBytes, 4);
  add(header, kSectorBytes, 4);
  if (compressed) { // the disk's checksum; and that with the one of what it is
    const auto disk_digest = disk_sum.digest();
    Sha1 about_sum;
    about_sum.update(std::as_bytes(std::span(about).subspan(16)));
    const auto about_digest = about_sum.digest();
    Sha1 all;
    all.update(std::as_bytes(std::span(disk_digest)));
    all.update(std::as_bytes(std::span(about).first(4)));
    all.update(std::as_bytes(std::span(about_digest)));
    const auto all_digest = all.digest();
    header.insert(header.end(), disk_digest.begin(), disk_digest.end());
    header.insert(header.end(), all_digest.begin(), all_digest.end());
  }
  header.resize(kHeaderBytes);
  if (!compressed) {
    header.insert(header.end(), places.begin(), places.end());
  }
  out.seekp(0);
  write(out, header);
}

} // namespace vitrine::devices
