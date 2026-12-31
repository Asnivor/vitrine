// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Teledisk (.td0) images. The layout is from Dave Dunfield's notes and Will Kranz's description (as
// SAMdisk's td0.cpp reads them, MIT); the "advanced compression" is Okumura and Yoshizaki's LZHUF
// (1988), written here from the algorithm. Read for the format, not ported.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeader = 12;  // signature, volume, check, version, density, drive, stepping, DOS, sides, CRC

// Teledisk's CRC-16: polynomial &A097, from 0, MSB first.
std::uint16_t td0_crc(std::span<const std::uint8_t> d, std::uint16_t crc = 0) {
  for (const auto b : d) {
    crc = static_cast<std::uint16_t>(crc ^ (b << 8));
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  return crc;
}

// ---- LZHUF: LZSS over a 4096-byte ring (60-byte lookahead), its literals and lengths coded by an
// adaptive Huffman tree, its positions' upper six bits by a fixed code ----

class Lzhuf {
public:
  explicit Lzhuf(std::span<const std::uint8_t> in) : in_(in) {
    for (int i = 0; i < kChars; ++i) {
      freq_[i] = 1;
      son_[i] = i + kT;
      parent_[i + kT] = i;
    }
    for (int i = 0, j = kChars; j <= kRoot; i += 2, ++j) {
      freq_[j] = freq_[i] + freq_[i + 1];
      son_[j] = i;
      parent_[i] = parent_[i + 1] = j;
    }
    freq_[kT] = 0xFFFF;
    parent_[kRoot] = 0;
    ring_.fill(' ');
    // the position code: upper six bits 0-63, coded in 3 to 8 bits (1, 3, 8, 12, 24, 16 codes of each)
    int code = 0, at = 0;
    for (const auto& [length, count] : std::array<std::pair<int, int>, 6>{{{3, 1}, {4, 3}, {5, 8}, {6, 12}, {7, 24}, {8, 16}}}) {
      for (int n = 0; n < count; ++n, ++code) {
        for (int k = 0; k < (1 << (8 - length)); ++k, ++at) {
          d_code_[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(code);
          d_len_[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(length);
        }
      }
    }
  }

  // Everything, until the input runs out (Teledisk stores no length).
  std::vector<std::uint8_t> unpack() {
    std::vector<std::uint8_t> out;
    out.reserve(in_.size() * 3);
    int r = kRing - kLookahead;
    while (pos_ < in_.size()) {
      const int c = decode_char();
      if (c < 256) {
        out.push_back(static_cast<std::uint8_t>(c));
        ring_[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>(c);
        r = (r + 1) & (kRing - 1);
        continue;
      }
      const int from = (r - decode_position() - 1) & (kRing - 1);
      const int length = c - 255 + kThreshold;
      for (int k = 0; k < length; ++k) {
        const auto b = ring_[static_cast<std::size_t>((from + k) & (kRing - 1))];
        out.push_back(b);
        ring_[static_cast<std::size_t>(r)] = b;
        r = (r + 1) & (kRing - 1);
      }
    }
    return out;
  }

private:
  static constexpr int kRing = 4096, kLookahead = 60, kThreshold = 2;
  static constexpr int kChars = 256 - kThreshold + kLookahead;  // literals, then lengths
  static constexpr int kT = kChars * 2 - 1;                     // the tree's nodes
  static constexpr int kRoot = kT - 1;
  static constexpr unsigned kMaxFreq = 0x8000;

  // Bits MSB first, a byte fetched only when the last is used up: the input ends at its last byte.
  int bit() {
    if (bits_ == 0) {
      byte_ = pos_ < in_.size() ? in_[pos_] : 0;
      ++pos_;
      bits_ = 8;
    }
    --bits_;
    return (byte_ >> bits_) & 1;
  }
  int byte() {
    int v = 0;
    for (int i = 0; i < 8; ++i) {
      v = (v << 1) | bit();
    }
    return v;
  }

  int decode_char() {
    int c = son_[kRoot];
    while (c < kT) {
      c = son_[c + bit()];
    }
    c -= kT;
    update(c);
    return c;
  }

  int decode_position() {
    int i = byte();
    const int upper = d_code_[static_cast<std::size_t>(i)] << 6;
    for (int j = d_len_[static_cast<std::size_t>(i)] - 2; j > 0; --j) {
      i = (i << 1) | bit();
    }
    return upper | (i & 0x3F);
  }

  // The tree rebuilt with halved counts, when the root's count reaches the limit.
  void rebuild() {
    int j = 0;
    for (int i = 0; i < kT; ++i) {
      if (son_[i] >= kT) {
        freq_[j] = (freq_[i] + 1) / 2;
        son_[j] = son_[i];
        ++j;
      }
    }
    for (int i = 0, n = kChars; n < kT; i += 2, ++n) {
      const unsigned f = freq_[i] + freq_[i + 1];
      freq_[n] = f;
      int k = n - 1;
      while (f < freq_[k]) {
        --k;
      }
      ++k;
      // (by pointer: k + 1 may be one past the end, with nothing to move)
      std::memmove(freq_.data() + k + 1, freq_.data() + k, static_cast<std::size_t>(n - k) * sizeof(freq_[0]));
      freq_[k] = f;
      std::memmove(son_.data() + k + 1, son_.data() + k, static_cast<std::size_t>(n - k) * sizeof(son_[0]));
      son_[k] = i;
    }
    for (int i = 0; i < kT; ++i) {
      const int k = son_[i];
      parent_[k] = i;
      if (k < kT) {
        parent_[k + 1] = i;
      }
    }
  }

  // Counts one more of symbol c, keeping the tree ordered by count.
  void update(int c) {
    if (freq_[kRoot] == kMaxFreq) {
      rebuild();
    }
    c = parent_[c + kT];
    do {
      const unsigned k = ++freq_[c];
      int l = c + 1;
      if (k > freq_[l]) {
        while (k > freq_[++l]) {
        }
        --l;
        freq_[c] = freq_[l];
        freq_[l] = k;
        const int i = son_[c];
        parent_[i] = l;
        if (i < kT) {
          parent_[i + 1] = l;
        }
        const int j = son_[l];
        son_[l] = i;
        parent_[j] = c;
        if (j < kT) {
          parent_[j + 1] = c;
        }
        son_[c] = j;
        c = l;
      }
      c = parent_[c];
    } while (c != 0);
  }

  std::span<const std::uint8_t> in_;
  std::size_t pos_ = 0;
  int bits_ = 0, byte_ = 0;
  std::array<unsigned, kT + 1> freq_{};
  std::array<int, kT + kChars> parent_{};
  std::array<int, kT> son_{};
  std::array<std::uint8_t, kRing> ring_{};
  std::array<std::uint8_t, 256> d_code_{}, d_len_{};
};

// A sector's data: a length, a method, and the bytes (0 raw, 1 a two-byte pattern repeated, 2 runs
// of literals and repeated fragments).
std::vector<std::uint8_t> unpack_sector(std::span<const std::uint8_t> d, std::size_t& at, std::size_t size) {
  if (at + 3 > d.size()) {
    throw DiskFormatError("a TD0 image ends inside a sector");
  }
  const std::size_t length = d[at] | (d[at + 1] << 8);
  const int method = d[at + 2];
  const std::size_t end = at + 2 + length;
  at += 3;
  if (length == 0 || end > d.size()) {
    throw DiskFormatError("a TD0 sector's data runs past the image");
  }
  std::vector<std::uint8_t> out;
  out.reserve(size);
  const auto need = [&](std::size_t n) {
    if (at + n > end) {
      throw DiskFormatError("a TD0 sector's data is shorter than its blocks say");
    }
  };
  while (at < end) {
    switch (method) {
    case 0:
      need(end - at);
      out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(end));
      at = end;
      break;
    case 1: {
      need(4);
      const int count = d[at] | (d[at + 1] << 8);
      for (int i = 0; i < count; ++i) {
        out.push_back(d[at + 2]);
        out.push_back(d[at + 3]);
      }
      at += 4;
      break;
    }
    case 2: {
      need(2);
      if (d[at] == 0) {  // literal bytes
        const std::size_t n = d[at + 1];
        at += 2;
        need(n);
        out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
      } else {  // a fragment of 2^n bytes, repeated
        const unsigned exponent = d[at];
        if (exponent > 13) { // the largest sector is 8K
          throw DiskFormatError("a TD0 sector unpacks to more than its size");
        }
        const std::size_t n = std::size_t{1} << exponent;
        const int count = d[at + 1];
        at += 2;
        need(n);
        for (int i = 0; i < count; ++i) {
          out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + n));
        }
        at += n;
      }
      break;
    }
    default: throw DiskFormatError("a TD0 sector uses an unknown storage method");
    }
    if (out.size() > size) {
      throw DiskFormatError("a TD0 sector unpacks to more than its size");
    }
  }
  out.resize(size, 0);
  return out;
}

} // namespace

bool is_td0(std::span<const std::uint8_t> d) {
  if (d.size() < kHeader || !((d[0] == 'T' && d[1] == 'D') || (d[0] == 't' && d[1] == 'd'))) {
    return false;
  }
  return td0_crc(d.first(kHeader - 2)) == (d[10] | (d[11] << 8));
}

std::vector<std::uint8_t> without_added_returns(std::span<const std::uint8_t> packed) {
  constexpr std::uint8_t kReturn = 0x0D, kFeed = 0x0A;
  constexpr std::size_t kEnough = 16; // in packed data one feed in 256 follows a return by chance
  std::size_t feeds = 0;
  std::vector<std::uint8_t> before;
  before.reserve(packed.size());
  for (const std::uint8_t byte : packed) {
    if (byte == kFeed) {
      if (before.empty() || before.back() != kReturn) {
        return {packed.begin(), packed.end()};
      }
      ++feeds;
      before.back() = kFeed;
    } else {
      before.push_back(byte);
    }
  }
  return feeds >= kEnough ? before : std::vector<std::uint8_t>(packed.begin(), packed.end());
}

FluxDisk flux_from_td0(std::span<const std::uint8_t> file) {
  if (!is_td0(file)) {
    throw DiskFormatError("not a Teledisk image (or its header is damaged)");
  }
  if (file[2] != 0) {
    throw DiskFormatError("this is a later volume of a multi-volume Teledisk set, which isn't supported");
  }
  // "td": everything after the header is LZHUF-compressed
  std::vector<std::uint8_t> unpacked;
  std::span<const std::uint8_t> d = file.subspan(kHeader);
  if (file[0] == 't') {
    const auto packed = without_added_returns(d);
    unpacked = Lzhuf(packed).unpack();
    d = unpacked;
  }
  std::size_t at = 0;
  if ((file[7] & 0x80) != 0) {  // a comment: CRC, length, date and time, then the text
    if (at + 10 > d.size()) {
      throw DiskFormatError("a TD0 image ends inside its comment");
    }
    at += 10 + (d[at + 2] | (d[at + 3] << 8));
  }
  const bool high_density = (file[5] & 3) == 2;  // 500 kbit/s: an 8-inch disk, or a 1.2M one
  FluxDisk disk;
  for (;;) {
    if (at >= d.size()) {
      throw DiskFormatError("a TD0 image ends without its last track");
    }
    const int sectors = d[at];
    if (sectors == 0xFF) {
      break;
    }
    if (at + 4 > d.size()) {
      throw DiskFormatError("a TD0 image ends inside a track header");
    }
    const int cyl = d[at + 1], head = d[at + 2];
    at += 4;
    const bool fm = ((head | file[5]) & 0x80) != 0; // this track's, or the whole disk's
    std::vector<TrackSector> track;
    for (int i = 0; i < sectors; ++i) {
      if (at + 6 > d.size()) {
        throw DiskFormatError("a TD0 image ends inside a sector header");
      }
      TrackSector sec;
      sec.c = d[at];
      sec.h = d[at + 1];
      sec.r = d[at + 2];
      sec.n = d[at + 3];
      const int flags = d[at + 4];
      at += 6;
      // flags: &02 a data CRC error, &04 deleted data, &10 not allocated (no data kept: DOS filler),
      // &20 no data field, &40 no ID field (the data alone)
      const bool sized = (sec.n & 0xF8) == 0;
      if ((flags & 0x20) != 0 || !sized) {
        sec.no_data = true;
      } else {
        const auto bytes = static_cast<std::size_t>(sec.size_bytes());
        sec.data = (flags & 0x10) != 0 ? std::vector<std::uint8_t>(bytes, 0xE5) : unpack_sector(d, at, bytes);
        sec.deleted = (flags & 0x04) != 0;
        sec.data_crc_error = (flags & 0x02) != 0;
      }
      if ((flags & 0x40) != 0) {
        continue;  // a data field with no ID: nothing a controller could find it by
      }
      track.push_back(std::move(sec));
    }
    disk.set_track(cyl, head & 1, build_fitting_track(track, fm, high_density));
  }
  return disk;
}

} // namespace vitrine::devices
