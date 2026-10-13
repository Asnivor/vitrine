// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/media/snapshot.h"

#include <algorithm>

namespace vitrine::cores::zx {

namespace {

constexpr std::size_t kBank = 0x4000;

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8));
}

std::vector<std::uint8_t> slice(std::span<const std::uint8_t> d, std::size_t at, std::size_t n) {
  if (at + n > d.size()) {
    throw SnapshotError("the snapshot is truncated");
  }
  return {d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + n)};
}

// The .z80 compression: ED ED nn bb is nn copies of bb.
std::vector<std::uint8_t> decompress(std::span<const std::uint8_t> src, std::size_t limit) {
  std::vector<std::uint8_t> out;
  out.reserve(limit);
  for (std::size_t i = 0; i < src.size() && out.size() < limit;) {
    if (i + 3 < src.size() && src[i] == 0xED && src[i + 1] == 0xED) {
      out.insert(out.end(), src[i + 2], src[i + 3]);
      i += 4;
    } else {
      out.push_back(src[i++]);
    }
  }
  out.resize(limit, 0);
  return out;
}

} // namespace

// .sna: a 27-byte header and the 48K of RAM; on a 48K the PC is on the stack. The 128K form adds
// the PC, port &7FFD, a TR-DOS flag and the other banks.
Snapshot read_sna(std::span<const std::uint8_t> d) {
  if (d.size() != 49179 && d.size() != 131103 && d.size() != 147487) {
    throw SnapshotError("this is not a .sna snapshot (unexpected size)");
  }
  Snapshot s;
  s.i = d[0];
  s.hl_ = le16(d, 1);
  s.de_ = le16(d, 3);
  s.bc_ = le16(d, 5);
  s.af_ = le16(d, 7);
  s.hl = le16(d, 9);
  s.de = le16(d, 11);
  s.bc = le16(d, 13);
  s.iy = le16(d, 15);
  s.ix = le16(d, 17);
  s.iff2 = (d[19] & 0x04) != 0;
  s.iff1 = s.iff2;
  s.r = d[20];
  s.af = le16(d, 21);
  s.sp = le16(d, 23);
  s.im = d[25] & 0x03;
  s.border = d[26] & 0x07;
  s.banks[5] = slice(d, 27, kBank);
  s.banks[2] = slice(d, 27 + kBank, kBank);
  if (d.size() == 49179) {
    s.machine = Snapshot::Machine::K48;
    s.banks[0] = slice(d, 27 + 2 * kBank, kBank);
    // RETN: the PC is on the stack.
    auto at = [&](std::uint16_t addr) -> std::uint8_t {
      const auto& bank = addr < 0x8000 ? *s.banks[5] : addr < 0xC000 ? *s.banks[2] : *s.banks[0];
      return bank[addr & 0x3FFF];
    };
    if (s.sp < 0x4000) {
      throw SnapshotError("the snapshot's stack pointer is in ROM");
    }
    s.pc = static_cast<std::uint16_t>(at(s.sp) | (at(static_cast<std::uint16_t>(s.sp + 1)) << 8));
    s.sp = static_cast<std::uint16_t>(s.sp + 2);
    return s;
  }
  s.machine = Snapshot::Machine::K128;
  const std::size_t tail = 27 + 3 * kBank;
  s.pc = le16(d, tail);
  s.port_7ffd = d[tail + 2];
  const int paged = s.port_7ffd & 0x07;
  s.banks[static_cast<std::size_t>(paged)] = slice(d, 27 + 2 * kBank, kBank);
  std::size_t at = tail + 4;
  for (int b = 0; b < 8; ++b) {
    if (b == 5 || b == 2 || b == paged) {
      continue;
    }
    if (at + kBank > d.size()) {
      break;
    }
    s.banks[static_cast<std::size_t>(b)] = slice(d, at, kBank);
    at += kBank;
  }
  return s;
}

// .z80 v1 (30-byte header, compressed or not, 48K only) and v2/v3 (an extra header, then pages).
Snapshot read_z80(std::span<const std::uint8_t> d) {
  if (d.size() < 30) {
    throw SnapshotError("this is not a .z80 snapshot (too short)");
  }
  Snapshot s;
  s.af = static_cast<std::uint16_t>((d[0] << 8) | d[1]);
  s.bc = le16(d, 2);
  s.hl = le16(d, 4);
  s.pc = le16(d, 6);
  s.sp = le16(d, 8);
  s.i = d[10];
  std::uint8_t flags = d[12] == 0xFF ? 1 : d[12];
  s.r = static_cast<std::uint8_t>((d[11] & 0x7F) | ((flags & 0x01) << 7));
  s.border = (flags >> 1) & 0x07;
  const bool compressed_v1 = (flags & 0x20) != 0;
  s.de = le16(d, 13);
  s.bc_ = le16(d, 15);
  s.de_ = le16(d, 17);
  s.hl_ = le16(d, 19);
  s.af_ = static_cast<std::uint16_t>((d[21] << 8) | d[22]);
  s.iy = le16(d, 23);
  s.ix = le16(d, 25);
  s.iff1 = d[27] != 0;
  s.iff2 = d[28] != 0;
  s.im = d[29] & 0x03;

  if (s.pc != 0) {
    // version 1: 48K, one block
    const auto body = d.subspan(30);
    const auto ram = compressed_v1 ? decompress(body, 3 * kBank) : slice(d, 30, std::min<std::size_t>(body.size(), 3 * kBank));
    if (ram.size() < 3 * kBank) {
      throw SnapshotError("the snapshot is truncated");
    }
    s.banks[5] = std::vector<std::uint8_t>(ram.begin(), ram.begin() + kBank);
    s.banks[2] = std::vector<std::uint8_t>(ram.begin() + kBank, ram.begin() + 2 * kBank);
    s.banks[0] = std::vector<std::uint8_t>(ram.begin() + 2 * kBank, ram.end());
    return s;
  }

  if (d.size() < 32) {
    throw SnapshotError("the snapshot is truncated");
  }
  const std::size_t extra = le16(d, 30);
  const bool v2 = extra == 23;
  if (extra != 23 && extra != 54 && extra != 55) {
    throw SnapshotError("unknown .z80 version");
  }
  if (d.size() < 32 + extra) {
    throw SnapshotError("the snapshot is truncated");
  }
  s.pc = le16(d, 32);
  const int hw = d[34];
  const bool modified = (d[37] & 0x80) != 0;
  if (v2) {
    if (hw == 0 || hw == 1) {
      s.machine = Snapshot::Machine::K48;
    } else if (hw == 3 || hw == 4) {
      s.machine = modified ? Snapshot::Machine::Plus2 : Snapshot::Machine::K128;
    } else {
      throw SnapshotError("unsupported hardware in the .z80 snapshot");
    }
  } else {
    switch (hw) {
    case 0:
    case 1:
    case 3: s.machine = Snapshot::Machine::K48; break;
    case 4:
    case 5:
    case 6: s.machine = modified ? Snapshot::Machine::Plus2 : Snapshot::Machine::K128; break;
    case 7:
    case 8: s.machine = Snapshot::Machine::Plus3; break;
    case 12: s.machine = Snapshot::Machine::Plus2; break;
    case 13: s.machine = Snapshot::Machine::Plus2a; break;
    default: throw SnapshotError("unsupported hardware in the .z80 snapshot");
    }
  }
  if (s.is_128()) {
    s.port_7ffd = d[35];
    s.ay_selected = d[38];
    std::array<std::uint8_t, 16> ay{};
    std::copy_n(d.begin() + 39, 16, ay.begin());
    s.ay_registers = ay;
    if (!v2 && extra == 55) {
      s.port_1ffd = d[32 + 54];
    }
  }
  // Pages: 3 bytes each (length, page number) then the data (length &FFFF: 16K uncompressed).
  std::size_t at = 32 + extra;
  while (at + 3 <= d.size()) {
    const std::size_t len = le16(d, at);
    const int page = d[at + 2];
    at += 3;
    std::vector<std::uint8_t> data;
    if (len == 0xFFFF) {
      data = slice(d, at, kBank);
      at += kBank;
    } else {
      if (at + len > d.size()) {
        throw SnapshotError("the snapshot is truncated");
      }
      data = decompress(d.subspan(at, len), kBank);
      at += len;
    }
    int bank = -1;
    if (s.is_128()) {
      if (page >= 3 && page <= 10) {
        bank = page - 3;
      }
    } else {
      bank = page == 8 ? 5 : page == 4 ? 2 : page == 5 ? 0 : -1;
    }
    if (bank >= 0) {
      s.banks[static_cast<std::size_t>(bank)] = std::move(data);
    }
  }
  return s;
}

} // namespace vitrine::cores::zx
