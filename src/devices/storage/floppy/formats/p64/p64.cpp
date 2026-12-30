// SPDX-License-Identifier: Zlib AND GPL-3.0-or-later
// Copyright (c) 2011-2012, Benjamin Rosseaux
// Copyright (C) 2026 Vitrine contributors
// Derived from: VICE @ 24875d3bab
//               src/lib/p64/p64.c (the P64 reference implementation by Benjamin 'BeRo' Rosseaux), zlib licence
// (licenses/p64-zlib.txt):
//
//   This software is provided 'as-is', without any express or implied warranty. In no event will the authors be
//   held liable for any damages arising from the use of this software. Permission is granted to anyone to use this
//   software for any purpose, including commercial applications, and to alter it and redistribute it freely,
//   subject to the following restrictions:
//   1. The origin of this software must not be misrepresented; you must not claim that you wrote the original
//      software. If you use this software in a product, an acknowledgment in the product documentation would be
//      appreciated but is not required.
//   2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the
//      original software.
//   3. This notice may not be removed or altered from any source distribution.
//
// Altered: rewritten in C++ for Vitrine (the range coder, the pulse streams' coding, the image's chunks and the
// conversions to and from GCR bits kept as the reference has them; its linked lists of pulses are sorted vectors).

#include "devices/storage/floppy/formats/p64/p64.h"

#include <algorithm>
#include <cstring>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kSure = 0xFFFFFFFFu;

std::uint32_t crc32(std::span<const std::uint8_t> data) {
  static constexpr std::uint32_t kTable[16] = {
      0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu, 0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
      0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu, 0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu};
  if (data.empty()) {
    return 0;
  }
  std::uint32_t v = 0xFFFFFFFFu;
  for (const auto b : data) {
    v ^= b;
    v = kTable[v & 0xF] ^ (v >> 4);
    v = kTable[v & 0xF] ^ (v >> 4);
  }
  return v ^ 0xFFFFFFFFu;
}

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) | (static_cast<std::uint32_t>(d[at + 1]) << 8) |
         (static_cast<std::uint32_t>(d[at + 2]) << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
  }
}

// The reference's binary range coder: 12-bit probabilities, adapting by a sixteenth.
class RangeCoder {
public:
  explicit RangeCoder(std::span<const std::uint8_t> in) : in_(in) {
    for (int i = 0; i < 4; ++i) {
      code_ = (code_ << 8) | next();
    }
  }
  explicit RangeCoder(std::vector<std::uint8_t>* out) : out_(out) {}

  std::uint32_t decode(std::uint32_t& p) {
    const std::uint32_t mid = low_ + ((high_ - low_) >> 12) * p;
    std::uint32_t bit;
    if (code_ <= mid) {
      p += (0xFFFu - p) >> 4;
      high_ = mid;
      bit = 1;
    } else {
      p -= p >> 4;
      low_ = mid + 1;
      bit = 0;
    }
    while (((low_ ^ high_) & 0xFF000000u) == 0) {
      low_ <<= 8;
      high_ = (high_ << 8) | 0xFF;
      code_ = (code_ << 8) | next();
    }
    return bit;
  }
  std::uint32_t encode(std::uint32_t& p, std::uint32_t bit) {
    const std::uint32_t mid = low_ + ((high_ - low_) >> 12) * p;
    if (bit != 0) {
      p += (0xFFFu - p) >> 4;
      high_ = mid;
    } else {
      p -= p >> 4;
      low_ = mid + 1;
    }
    while (((low_ ^ high_) & 0xFF000000u) == 0) {
      out_->push_back(static_cast<std::uint8_t>(high_ >> 24));
      low_ <<= 8;
      high_ = (high_ << 8) | 0xFF;
    }
    return bit;
  }
  void flush() {
    for (int i = 0; i < 4; ++i) {
      out_->push_back(static_cast<std::uint8_t>(high_ >> 24));
      high_ <<= 8;
    }
  }

private:
  std::uint8_t next() { return pos_ < in_.size() ? in_[pos_++] : 0; }
  std::span<const std::uint8_t> in_;
  std::size_t pos_ = 0;
  std::vector<std::uint8_t>* out_ = nullptr;
  std::uint32_t code_ = 0, low_ = 0, high_ = 0xFFFFFFFFu;
};

// The pulse streams' models: four bytes of position delta, four of strength delta (each byte's model keyed by the
// last byte in its place and the bits so far), and a flag each for "a new delta follows".
class Models {
public:
  static constexpr int kPosition = 0, kStrength = 4, kPositionFlag = 8, kStrengthFlag = 9;
  Models() : p_(8 * 65536 + 2 * 4, 2048) {}
  std::uint32_t read_bit(RangeCoder& rc, int m) { return state_[m] = rc.decode(p_[offset(m) + state_[m]]); }
  void write_bit(RangeCoder& rc, int m, std::uint32_t bit) { state_[m] = rc.encode(p_[offset(m) + state_[m]], bit); }
  std::uint32_t read_dword(RangeCoder& rc, int m) {
    std::uint32_t result = 0;
    for (int b = 0; b < 4; ++b) {
      std::uint32_t ctx = 1;
      for (int bit = 7; bit >= 0; --bit) {
        ctx = (ctx << 1) | rc.decode(p_[offset(m + b) + (((state_[m + b] << 8) | ctx) & 0xFFFF)]);
      }
      state_[m + b] = ctx & 0xFF;
      result |= (ctx & 0xFF) << (8 * b);
    }
    return result;
  }
  void write_dword(RangeCoder& rc, int m, std::uint32_t value) {
    for (int b = 0; b < 4; ++b) {
      const std::uint32_t byte = (value >> (8 * b)) & 0xFF;
      std::uint32_t ctx = 1;
      for (int bit = 7; bit >= 0; --bit) {
        ctx = (ctx << 1) | rc.encode(p_[offset(m + b) + (((state_[m + b] << 8) | ctx) & 0xFFFF)], (byte >> bit) & 1);
      }
      state_[m + b] = byte;
    }
  }

private:
  static std::size_t offset(int m) { return m < 8 ? static_cast<std::size_t>(m) * 65536 : 8 * 65536 + (m - 8) * 4; }
  std::vector<std::uint32_t> p_;
  std::uint32_t state_[10] = {};
};

// A track's chunk: the pulse count, the coded size, then the range-coded pulses.
bool read_stream(P64Image& image, int side, int half_track, std::span<const std::uint8_t> chunk) {
  if (chunk.size() < 8) {
    return false;
  }
  const std::uint32_t count = le32(chunk, 0);
  const std::uint32_t size = le32(chunk, 4);
  if (size == 0) {
    return count == 0;
  }
  if (chunk.size() - 8 < size || count > P64Image::kRotation) { // no more pulses than places for them
    return false;
  }
  RangeCoder rc(chunk.subspan(8, size));
  Models models;
  std::uint32_t n = 0, position = 0, delta = 0, strength = 0;
  while (n < count) {
    if (models.read_bit(rc, Models::kPositionFlag) != 0) {
      delta = models.read_dword(rc, Models::kPosition);
      if (delta == 0) {
        break;
      }
    }
    position += delta;
    if (models.read_bit(rc, Models::kStrengthFlag) != 0) {
      strength += models.read_dword(rc, Models::kStrength);
    }
    image.add_pulse(side, half_track, position, strength);
    ++n;
  }
  return n == count;
}

std::vector<std::uint8_t> write_stream(const std::vector<P64Pulse>& pulses) {
  std::vector<std::uint8_t> coded;
  RangeCoder rc(&coded);
  Models models;
  std::uint32_t last_position = 0, previous_delta = 0, last_strength = 0;
  for (const auto& p : pulses) {
    const std::uint32_t delta = p.position - last_position;
    if (previous_delta != delta) {
      previous_delta = delta;
      models.write_bit(rc, Models::kPositionFlag, 1);
      models.write_dword(rc, Models::kPosition, delta);
    } else {
      models.write_bit(rc, Models::kPositionFlag, 0);
    }
    last_position = p.position;
    if (last_strength != p.strength) {
      models.write_bit(rc, Models::kStrengthFlag, 1);
      models.write_dword(rc, Models::kStrength, p.strength - last_strength);
    } else {
      models.write_bit(rc, Models::kStrengthFlag, 0);
    }
    last_strength = p.strength;
  }
  models.write_bit(rc, Models::kPositionFlag, 1);
  models.write_dword(rc, Models::kPosition, 0);
  rc.flush();
  std::vector<std::uint8_t> out;
  put32(out, static_cast<std::uint32_t>(pulses.size()));
  put32(out, static_cast<std::uint32_t>(coded.size()));
  out.insert(out.end(), coded.begin(), coded.end());
  return out;
}

constexpr std::uint32_t kMaxTrackBits = 65536;  // (the reference reads at most NUM_MAX_MEM_BYTES_TRACK bits)

// P64PulseStreamConvertToGCRWithLogic: the sure pulses through the 1541's read logic.
GcrDisk::Track to_bits(const std::vector<P64Pulse>& pulses, std::uint32_t zone) {
  GcrDisk::Track t;
  t.zone = static_cast<std::uint8_t>(zone);
  if (pulses.empty()) {
    return t;
  }
  std::vector<std::uint8_t> bytes(kMaxTrackBits / 8, 0);
  std::uint32_t last_position = 0, flip_flop = 0, last_flip_flop = 0, clock = zone, counter = 0, n = 0;
  for (const auto& p : pulses) {
    if (n >= kMaxTrackBits) {
      break;
    }
    if (p.strength < 0x80000000u) {
      continue;
    }
    const std::uint32_t delta = p.position - last_position;
    last_position = p.position;
    std::uint32_t delay = 0;
    flip_flop ^= 1;
    do {
      if (delay == 40 && last_flip_flop != flip_flop) {
        last_flip_flop = flip_flop;
        clock = zone;
        counter = 0;
      }
      if (clock == 16) {
        clock = zone;
        counter = (counter + 1) & 0xF;
        if ((counter & 3) == 2 && n < kMaxTrackBits) {
          bytes[n >> 3] |= static_cast<std::uint8_t>((((counter + 0x1C) >> 4) & 1) << (~n & 7));
          ++n;
        }
      }
      ++clock;
    } while (++delay < delta);
  }
  bytes.resize((n + 7) / 8);
  t.bits = std::move(bytes);
  t.bit_count = n;
  return t;
}

// P64PulseStreamConvertFromGCR
std::vector<P64Pulse> to_pulses(const GcrDisk::Track& t) {
  std::vector<P64Pulse> pulses;
  const std::uint32_t len = t.bit_count;
  if (len == 0) {
    return pulses;
  }
  const std::uint32_t inc_hi = P64Image::kRotation / len, inc_lo = P64Image::kRotation % len;
  std::uint32_t hi = (P64Image::kRotation >> 1) / len, lo = (P64Image::kRotation >> 1) % len;
  for (std::uint32_t i = 0; i < len; ++i) {
    if (t.bit(i)) {
      pulses.push_back({hi % P64Image::kRotation, kSure});
    }
    hi += inc_hi;
    lo += inc_lo;
    while (lo >= len) {
      lo -= len;
      ++hi;
    }
  }
  std::sort(pulses.begin(), pulses.end(), [](const P64Pulse& a, const P64Pulse& b) { return a.position < b.position; });
  return pulses;
}

} // namespace

void P64Image::add_pulse(int side, int half_track, std::uint32_t position, std::uint32_t strength) {
  position %= kRotation;
  auto& v = tracks[static_cast<std::size_t>(side)][static_cast<std::size_t>(half_track)];
  if (v.empty() || v.back().position < position) {
    v.push_back({position, strength});
    return;
  }
  const auto it = std::lower_bound(v.begin(), v.end(), position,
                                   [](const P64Pulse& p, std::uint32_t pos) { return p.position < pos; });
  if (it != v.end() && it->position == position) {
    it->strength = strength;
  } else {
    v.insert(it, {position, strength});
  }
}

bool is_p64(std::span<const std::uint8_t> data) {
  return data.size() >= 24 && std::memcmp(data.data(), "P64-1541", 8) == 0;
}

P64Image parse_p64(std::span<const std::uint8_t> data) {
  if (!is_p64(data)) {
    throw GcrFormatError("not a P64 image (no \"P64-1541\" signature)");
  }
  if (le32(data, 8) != 0) {
    throw GcrFormatError("a P64 image of a version other than 0");
  }
  P64Image image;
  const std::uint32_t flags = le32(data, 12);
  image.write_protected = (flags & 1) != 0;
  image.sides = (flags & 2) != 0 ? 2 : 1;
  const std::uint32_t size = le32(data, 16);
  if (data.size() - 24 < size) {
    throw GcrFormatError("the P64 image is cut short");
  }
  const auto chunks = data.subspan(24, size);
  if (crc32(chunks) != le32(data, 20)) {
    throw GcrFormatError("the P64 image's checksum is wrong");
  }
  std::size_t at = 0;
  while (at < chunks.size()) {
    if (chunks.size() - at < 12) {
      throw GcrFormatError("the P64 image ends inside a chunk's header");
    }
    const auto sig = chunks.subspan(at, 4);
    const std::uint32_t chunk_size = le32(chunks, at + 4);
    const std::uint32_t checksum = le32(chunks, at + 8);
    at += 12;
    if (chunk_size == 0) {
      if (checksum != 0) {
        throw GcrFormatError("a P64 chunk's checksum is wrong");
      }
      continue;
    }
    if (chunks.size() - at < chunk_size) {
      throw GcrFormatError("the P64 image ends inside a chunk");
    }
    const auto chunk = chunks.subspan(at, chunk_size);
    at += chunk_size;
    if (crc32(chunk) != checksum) {
      throw GcrFormatError("a P64 chunk's checksum is wrong");
    }
    const int half_track = sig[3] & 127;
    if (sig[0] == 'H' && sig[1] == 'T' && sig[2] == 'P' && half_track >= P64Image::kFirstHalfTrack &&
        half_track <= P64Image::kLastHalfTrack) {
      if (!read_stream(image, (sig[3] & 128) != 0 ? 1 : 0, half_track, chunk)) {
        throw GcrFormatError("a P64 track's pulses are damaged");
      }
    }
  }
  return image;
}

std::vector<std::uint8_t> write_p64(const P64Image& image) {
  std::vector<std::uint8_t> chunks;
  const auto chunk = [&](const char sig[4], std::uint8_t last, std::span<const std::uint8_t> body) {
    chunks.insert(chunks.end(), sig, sig + 3);
    chunks.push_back(last);
    put32(chunks, static_cast<std::uint32_t>(body.size()));
    put32(chunks, crc32(body));
    chunks.insert(chunks.end(), body.begin(), body.end());
  };
  for (int side = 0; side < image.sides; ++side) {
    for (int ht = P64Image::kFirstHalfTrack; ht <= P64Image::kLastHalfTrack; ++ht) {
      const auto body = write_stream(image.tracks[static_cast<std::size_t>(side)][static_cast<std::size_t>(ht)]);
      chunk("HTP", static_cast<std::uint8_t>(ht + 128 * side), body);
    }
  }
  chunk("DONE", 'E', {});
  std::vector<std::uint8_t> out = {'P', '6', '4', '-', '1', '5', '4', '1'};
  put32(out, 0);
  put32(out, (image.write_protected ? 1u : 0u) | (image.sides == 2 ? 2u : 0u));
  put32(out, static_cast<std::uint32_t>(chunks.size()));
  put32(out, crc32(chunks));
  out.insert(out.end(), chunks.begin(), chunks.end());
  return out;
}

GcrDisk load_p64(std::span<const std::uint8_t> data) {
  const auto image = parse_p64(data);
  GcrDisk disk;
  disk.write_protected = image.write_protected;
  disk.double_sided = image.sides == 2;
  for (int side = 0; side < image.sides; ++side) {
    auto& tracks = side == 0 ? disk.tracks : disk.second_side;
    for (int ht = P64Image::kFirstHalfTrack; ht <= P64Image::kLastHalfTrack; ++ht) {
      // (VICE's speed map: the whole track's zone, track 1-17 zone 3 and so on)
      const auto zone = static_cast<std::uint32_t>(gcr_zone(ht / 2));
      tracks[static_cast<std::size_t>(ht - P64Image::kFirstHalfTrack)] =
          to_bits(image.tracks[static_cast<std::size_t>(side)][static_cast<std::size_t>(ht)], zone);
    }
  }
  disk.pristine = std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.tracks);
  if (disk.double_sided) {
    disk.pristine_second_side =
        std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.second_side);
  }
  return disk;
}

std::vector<std::uint8_t> to_p64(const GcrDisk& disk) {
  P64Image image;
  image.write_protected = disk.write_protected;
  image.sides = disk.double_sided ? 2 : 1;
  for (int side = 0; side < image.sides; ++side) {
    const auto& tracks = side == 0 ? disk.tracks : disk.second_side;
    for (int i = 0; i < GcrDisk::kHalfTracks; ++i) {
      image.tracks[static_cast<std::size_t>(side)][static_cast<std::size_t>(i + P64Image::kFirstHalfTrack)] =
          to_pulses(tracks[static_cast<std::size_t>(i)]);
    }
  }
  return write_p64(image);
}

} // namespace vitrine::devices
