// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/{texture.h,perspective.h,tmem_update.comp}
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/combiner.h"

#include <span>

namespace vitrine::devices::n64_rdp {

// S and T have five fractional bits. W is signed 1.15. Approximate
// the reciprocal with the chip's table and linear interpolation.
inline int perspective(int coordinate, int w) {
  if (w <= 0) {
    return 32767;
  }
  constexpr int kReciprocal[] = {
      0x4000, 0x3f04, 0x3e10, 0x3d22, 0x3c3c, 0x3b5d, 0x3a83, 0x39b1,
      0x38e4, 0x381c, 0x375a, 0x369d, 0x35e5, 0x3532, 0x3483, 0x33d9,
      0x3333, 0x3291, 0x31f4, 0x3159, 0x30c3, 0x3030, 0x2fa1, 0x2f15,
      0x2e8c, 0x2e06, 0x2d83, 0x2d03, 0x2c86, 0x2c0b, 0x2b93, 0x2b1e,
      0x2aab, 0x2a3a, 0x29cc, 0x2960, 0x28f6, 0x288e, 0x2828, 0x27c4,
      0x2762, 0x2702, 0x26a4, 0x2648, 0x25ed, 0x2594, 0x253d, 0x24e7,
      0x2492, 0x243f, 0x23ee, 0x239e, 0x234f, 0x2302, 0x22b6, 0x226c,
      0x2222, 0x21da, 0x2193, 0x214d, 0x2108, 0x20c5, 0x2082, 0x2041,
      0x2000};
  const auto shift = 15 - std::bit_width(static_cast<unsigned>(w));
  const int normalized = (w << shift) & 0x3fff;
  const int index = normalized >> 8;
  const int base = kReciprocal[index];
  const int slope = kReciprocal[index + 1] - base;
  const int product = coordinate * (base + ((slope * (normalized & 255)) >> 8));
  const int value = shift == 14 ? product * 2 : product >> (13 - shift);
  return std::clamp(value, -65536, 65535);
}

struct Axis {
  int lo, hi;
  unsigned shift, mask;
  bool mirror, clamp;

  Axis(std::uint64_t descriptor, std::uint64_t bounds, unsigned axis)
      : lo((bounds >> (44 - axis * 12)) & 4095), hi((bounds >> (12 - axis * 12)) & 4095),
        shift((descriptor >> (axis * 10)) & 15), mask((descriptor >> (axis * 10 + 4)) & 15),
        mirror(((descriptor >> (axis * 10 + 8)) & 1) != 0),
        clamp(!mask || ((descriptor >> (axis * 10 + 9)) & 1) != 0) {}

  int shifted(int value) const {
    value = std::clamp(value, -32768, 32767);
    return shift < 11 ? value >> shift : static_cast<std::int16_t>(value << (16 - shift));
  }

  int local(int value) const {
    value = shifted(value);
    if (clamp && (value >> 3) >= hi) {
      return (((hi >> 2) - (lo >> 2)) & 1023) * 32;
    }
    value -= lo * 8;
    return clamp ? std::max(0, value) : value;
  }

  unsigned wrap(int value) const {
    if (mask) {
      const int size = 1 << mask;
      if (mirror && (value & size)) {
        value = ~value;
      }
      value &= size - 1;
    }
    return static_cast<unsigned>(value);
  }
};

// A negative gradient uses one's complement. In particular a step of
// -32 is still magnification, while +32 starts the first mip interval.
inline int texture_step(int delta) { return delta < 0 ? ~delta : delta; }

struct Lod {
  unsigned first = 0, second = 1;
  int fraction = 255;
};

inline Lod texture_lod(unsigned step, unsigned levels, unsigned minimum, std::uint64_t modes) {
  const bool sharpen = (modes & (1ULL << 49)) != 0;
  const bool detail = (modes & (1ULL << 50)) != 0;
  const bool magnify = step < 32;
  const unsigned level = magnify ? 0 : std::bit_width(step >> 5) - 1;
  const bool distant = level >= levels || step >= 0x4000;
  Lod lod;
  if (step < 0x4000 && (!distant || sharpen || detail)) {
    if (!magnify) {
      lod.fraction = static_cast<int>(((step << 3) >> level) & 255);
    } else if (sharpen || detail) {
      lod.fraction = static_cast<int>(std::max(minimum, step) << 3) - (sharpen ? 256 : 0);
    } else {
      lod.fraction = 0;
    }
  }
  if (modes & (1ULL << 48)) {
    const auto base = distant ? levels : level;
    if (detail) {
      lod.first = base + !magnify;
      lod.second = base + (distant || magnify ? 1 : 2);
    } else {
      lod.first = base;
      lod.second = base + !(distant || (magnify && !sharpen));
    }
  }
  return lod;
}

struct Tile {
  Axis s, t;
  unsigned origin, stride, size, format, palette;

  Tile(std::uint64_t word, std::uint64_t bounds)
      : s(word, bounds, 0), t(word, bounds, 1), origin((word >> 32) & 511), stride((word >> 41) & 511),
        size((word >> 51) & 3), format((word >> 53) & 7), palette((word >> 20) & 15) {}
};

// A colour in four lanes of 16 bits, red in the lowest, to work on all of them at once.
using Packed = std::uint64_t;
constexpr Packed kLanes = 0x0001000100010001;

constexpr Packed pack(unsigned r, unsigned g, unsigned b, unsigned a) {
  return r | Packed{g} << 16 | Packed{b} << 32 | Packed{a} << 48;
}
inline Colour unpack_lanes(Packed value) {
  const auto lane = [value](unsigned n) { return static_cast<int>(value >> (16 * n) & 0xffff); };
  return {lane(0), lane(1), lane(2), lane(3)};
}

class TextureMemory {
public:
  std::span<std::uint8_t> bytes() { return bytes_; }

  void command(std::uint64_t word, std::uint64_t image, std::span<const std::uint8_t> ram) {
    const auto op = (word >> 56) & 63;
    const auto index = (word >> 24) & 7;
    if (op == 0x35) {
      descriptors_[index] = word;
      return;
    }
    bounds_[index] = word;
    if (op == 0x32) {
      return;
    }
    const auto target = tile(static_cast<unsigned>(index));
    const unsigned width = ((image >> 32) & 1023) + 1;
    const unsigned size = (image >> 51) & 3;
    const unsigned origin = image & 0xffffff;
    const bool block = op == 0x33;
    const bool lut = op == 0x30;
    const auto get = [&](unsigned pos, unsigned shift) { return static_cast<unsigned>((word >> pos) & 4095) >> shift; };
    const unsigned sl = get(44, block ? 0 : 2), tl = get(32, block ? 0 : 2);
    const unsigned sh = get(12, block ? 0 : 2), th = block ? tl : get(0, 2);
    const unsigned dxt = get(0, 0);
    if (sh < sl || th < tl || !size) {
      return;
    }
    if (lut) {
      const auto source = origin + ((tl * width + sl) << (size - 1));
      load_palette(target, ram, source, size, sh - sl + 1);
      return;
    }
    const unsigned count = (((sh - sl + 1) << (size - 1)) + 7) & ~7u;
    const auto read = [&](unsigned a) { return (a & 0xffffff) < ram.size() ? ram[a & 0xffffff] : 0; };
    for (unsigned y = 0; y <= th - tl; ++y) {
      const unsigned source = origin + ((((tl + y) * width) + sl) << (size - 1));
      for (unsigned j = 0; j < count; ++j) {
        const unsigned row = block ? ((j >> 3) * dxt) >> 11 : y;
        const unsigned base = (target.origin + target.stride * row) * 8;
        const auto value = static_cast<std::uint8_t>(read(source + j));
        if (target.format == 1) {
          // Packed UYVY becomes a chroma plane below a luma plane.
          const auto offset = (base + (j >> 1)) ^ ((row & 1) * 4);
          bytes_[(offset & 2047) | ((j & 1) << 11)] = value;
        } else if (target.size == 3) {
          // RGBA32 splits RG and BA between the two 2 KiB halves.
          const auto offset = base + (j >> 2) * 2 + (j & 1);
          bytes_[((offset ^ ((row & 1) * 4)) & 2047) | ((j & 2) << 10)] = value;
        } else {
          bytes_[((base + j) ^ ((row & 1) * 4)) & 4095] = value;
        }
      }
    }
  }

  Tile tile(unsigned n) const { return {descriptors_[n & 7], bounds_[n & 7]}; }

  // Copy mode moves four raw halfwords per group. Only the first two
  // lanes expand small unpaletted texels. No filtering or clamping.
  unsigned copy_word(const Tile& tile, int s, int t, unsigned lane, bool lut) const {
    const int u = (tile.s.shifted(s) - tile.s.lo * 8) >> 5;
    const auto v = tile.t.wrap((tile.t.shifted(t) - tile.t.lo * 8) >> 5);
    const auto base = (tile.origin + tile.stride * v) * 8;
    const auto fetch = [&](unsigned offset, bool expand) -> unsigned {
      const auto x = tile.s.wrap(u + static_cast<int>(offset));
      const auto byte = (x << std::min(tile.size, 2u)) >> 1;
      const auto a = ((base + byte) ^ ((v & 1) * 4)) & (lut || tile.size == 3 ? 2047 : 4095);
      if (lut) {
        return palette(tile, a, x, lane);
      }
      if (!expand) {
        return (bytes_[a & ~1u] << 8) | bytes_[a | 1];
      }
      return tile.size ? bytes_[a] : ((bytes_[a] >> ((x & 1) ? 0 : 4)) & 15) * 17;
    };
    if (!lut && lane < 2 && tile.size != 2) {
      return (fetch(2 * lane, true) << 8) | fetch(2 * lane + 1, true);
    }
    return fetch(lane, false);
  }

  Colour sample(const Tile& tile, int s, int t, std::uint64_t modes, unsigned cycle,
                const Colour& previous = {}) const {
    const int u = tile.s.local(s), v = tile.t.local(t);
    const int a = u & 31, b = v & 31;
    const bool upper = a + b >= 32;
    const bool quad = (modes & (1ULL << 45)) != 0;
    const bool lut = (modes & (1ULL << 47)) != 0;
    const bool filter = (modes & (1ULL << (43 - cycle))) != 0;
    const bool mid = (modes & (1ULL << 44)) != 0;
    const bool dynamic = cycle && filter && (modes & (1ULL << 41));
    if (dynamic && !quad) {
      const int value = signed_field(static_cast<unsigned>(previous[2]), 9);
      return {value, value, value, value};
    }
    if (tile.format == 1 && !lut) {
      return yuv(tile, u, v, quad, filter, mid, dynamic ? &previous : nullptr);
    }
    const auto pick = [&](int x, int y) {
      const unsigned bank = (x + 2 * y) ^ (upper ? 3 : 0);
      return texel(tile, tile.s.wrap((u >> 5) + (quad ? x : 0)),
                   tile.t.wrap((v >> 5) + (quad ? y : 0)), modes, bank);
    };
    if (!quad && !lut) {
      return unpack_lanes(pick(0, 0));
    }
    if (!filter) {
      return unpack_lanes(upper ? pick(1, 1) : pick(0, 0));
    }
    if (dynamic) {
      const auto fetch = [&](int x, int y) { return unpack_lanes(pick(x, y)); };
      const auto origin = fetch(0, 0), right = fetch(1, 0), down = fetch(0, 1), corner = fetch(1, 1);
      Colour result{};
      for (unsigned n = 0; n < 4; ++n) {
        result[n] = weighted(previous, origin[n], right[n], down[n], corner[n], upper, mid && a == 16 && b == 16);
      }
      return result;
    }
    const auto base = upper ? pick(1, 1) : pick(0, 0), right = pick(1, 0), down = pick(0, 1);
    if (a == 16 && b == 16 && mid) {
      return unpack_lanes((base + right + down + pick(0, 0) + 2 * kLanes) >> 2 & 255 * kLanes);
    }
    // The three weights come to 32, so that no lane runs into the next.
    const auto across = static_cast<unsigned>(upper ? 32 - b : a), along = static_cast<unsigned>(upper ? 32 - a : b);
    return unpack_lanes((base * (32 - across - along) + right * across + down * along + 16 * kLanes) >> 5 &
                        255 * kLanes);
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.sync_array("tmem", std::span(bytes_));
    archive.sync_array("tile", std::span(descriptors_));
    archive.sync_array("bounds", std::span(bounds_));
  }

private:
  // In convert-one filter mode the first cycle supplies two signed
  // multipliers and the bias. The coordinates still select the triangle.
  static int weighted(const Colour& previous, int origin, int right, int down, int corner, bool upper, bool mid) {
    const int x = signed_field(static_cast<unsigned>(previous[0]), 9);
    const int y = signed_field(static_cast<unsigned>(previous[1]), 9);
    const int bias = signed_field(static_cast<unsigned>(previous[2]), 9);
    const int base = upper || mid ? corner : origin;
    const int ds = (right - base) * (upper || mid ? y : x);
    const int dt = (down - base) * (upper || mid ? x : y);
    const int extra = mid ? 64 * (origin - corner) : 0;
    return bias + ((ds + dt + extra + 128) >> 8);
  }

  Colour yuv(const Tile& tile, int u, int v, bool quad, bool filter, bool mid, const Colour* previous) const {
    const auto s = tile.s.wrap(u >> 5), t = tile.t.wrap(v >> 5);
    const auto next = tile.s.wrap((u >> 5) + 1);
    const auto below = tile.t.wrap((v >> 5) + 1);
    const auto fetch = [&](unsigned x, unsigned y, unsigned pair) {
      const auto base = (tile.origin + tile.stride * y) * 8;
      const auto swap = (y & 1) * 4;
      const auto uv = ((base + 2 * pair) ^ swap) & 2047;
      const auto luma = bytes_[2048 + (((base + x) ^ swap) & 2047)];
      return Colour{bytes_[uv] - 128, bytes_[uv + 1] - 128, luma, luma};
    };
    const auto origin = fetch(s, t, s >> 1);
    if (!quad) {
      return origin;
    }
    // Chroma is shared by horizontal pairs. Its filter crosses the
    // diagonal independently of luma, including at mirrored edges.
    const auto pair = (next + (next - s)) >> 1;
    const auto right = fetch(next, t, pair), down = fetch(s, below, s >> 1);
    const auto corner = fetch(next, below, pair);
    const int b = v & 31;
    Colour result{};
    for (unsigned n = 0; n < 4; ++n) {
      const int a = n < 2 ? static_cast<int>((s & 1) * 16) + ((u & 31) >> 1) : u & 31;
      const bool upper = a + b >= 32;
      const int base = upper ? corner[n] : origin[n];
      if (previous) {
        result[n] = weighted(*previous, origin[n], right[n], down[n], corner[n], upper, mid && a == 16 && b == 16);
      } else if (!filter) {
        result[n] = base;
      } else if (mid && a == 16 && b == 16) {
        result[n] = (origin[n] + right[n] + down[n] + corner[n] + 2) >> 2;
      } else {
        const int ds = (right[n] - base) * (upper ? 32 - b : a);
        const int dt = (down[n] - base) * (upper ? 32 - a : b);
        result[n] = base + ((ds + dt + 16) >> 5);
      }
    }
    return result;
  }

  void load_palette(const Tile& target, std::span<const std::uint8_t> ram,
                    unsigned source, unsigned size, unsigned width) {
    // A 16-bit source advances by one entry. Other widths use a full
    // doubleword per iteration. The tile size determines the spacing
    // between writes, so a narrow tile can overwrite the previous entry.
    const unsigned step = size == 2 ? 1 : 16 >> size;
    const unsigned stride = (size == 2 ? 4 : step) << target.size;
    const auto read = [&](unsigned address) -> std::uint8_t {
      address &= 0xffffff;
      return address < ram.size() ? ram[address] : 0;
    };
    for (unsigned i = 0; i * step < width; ++i) {
      const auto address = source + ((i * step) << (size - 1));
      const auto base = target.origin * 8 + ((i * stride) & ~3u) * 2;
      for (unsigned bank = 0; bank < 4; ++bank) {
        const auto from = address + ((address & 1) ? bank * 2 : 0);
        auto to = (base + bank * 2) & 4095;
        if (target.size == 3) {
          // RG and BA occupy corresponding banks in opposite halves.
          to = ((target.origin * 8 + i * stride + (bank & 1) * 2) & 2047) | ((bank & 2) << 10);
        }
        bytes_[to] = read(from);
        bytes_[to + 1] = read(from + 1);
      }
    }
  }

  static Packed rgba16(unsigned word) {
    const auto expand = [](unsigned c) { return (c & 31) * 8 + ((c & 31) >> 2); };
    return pack(expand(word >> 11), expand(word >> 6), expand(word >> 1), (word & 1) ? 255 : 0);
  }

  unsigned palette(const Tile& tile, unsigned address, unsigned s, unsigned bank) const {
    // Wide texels select an entry with their high byte.
    unsigned index = bytes_[address & 2047];
    if (!tile.size) {
      index = tile.palette * 16 + ((index >> ((s & 1) ? 0 : 4)) & 15);
    }
    const auto entry = 2048 + index * 8 + bank * 2;
    return (bytes_[entry] << 8) | bytes_[entry + 1];
  }

  Packed texel(const Tile& tile, unsigned s, unsigned t, std::uint64_t modes, unsigned bank) const {
    const auto base = (tile.origin + tile.stride * t) * 8;
    const auto offset = ((s << std::min(tile.size, 2u)) >> 1);
    const auto address = ((base + offset) ^ ((t & 1) * 4)) & 4095;
    const auto half = [&](unsigned a) { return static_cast<unsigned>((bytes_[a] << 8) | bytes_[a + 1]); };
    const auto ia = [](unsigned i, unsigned a) { return pack(i, i, i, a); };
    if (modes & (1ULL << 47)) {
      const auto entry = palette(tile, address, s, bank);
      return modes & (1ULL << 46) ? ia(entry >> 8, entry & 255) : rgba16(entry);
    }
    if (tile.size == 3) {
      return pack(bytes_[address & 2047], bytes_[(address & 2047) + 1], bytes_[address | 2048],
                  bytes_[(address | 2048) + 1]);
    }
    if (tile.size == 2) {
      const auto word = half(address);
      return tile.format == 3 ? ia(word >> 8, word & 255) : rgba16(word);
    }
    const unsigned value = bytes_[address];
    const unsigned nibble = (value >> ((s & 1) ? 0 : 4)) & 15;
    if (tile.format == 3) {
      if (tile.size) {
        return ia((value >> 4) * 17, (value & 15) * 17);
      }
      const auto i = nibble >> 1;
      return ia((i << 5) | (i << 2) | (i >> 1), (nibble & 1) ? 255 : 0);
    }
    const unsigned intensity = tile.size ? value : nibble * 17;
    return ia(intensity, intensity);
  }

  std::array<std::uint8_t, 4096> bytes_{};
  std::array<std::uint64_t, 8> descriptors_{}, bounds_{};
};

} // namespace vitrine::devices::n64_rdp
