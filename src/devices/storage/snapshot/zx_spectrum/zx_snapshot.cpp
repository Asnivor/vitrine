// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"

#include "common/compress.h"

#include <algorithm>
#include <string>

namespace vitrine::devices::zx {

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

bool is_sna(std::span<const std::uint8_t> d) {
  return (d.size() == 49179 || d.size() == 131103 || d.size() == 147487) && d[25] <= 2 && d[26] <= 7 && le16(d, 23) >= 0x4000;
}

bool is_z80(std::span<const std::uint8_t> d) {
  if (d.size() < 30 || (d[29] & 3) == 3) {
    return false;
  }
  if (le16(d, 6) != 0) {
    const auto body = d.subspan(30);
    if (d[12] == 0xFF || (d[12] & 0x20) == 0) {
      return body.size() == 3 * kBank;
    }
    std::size_t size = 0;
    for (std::size_t i = 0; i < body.size();) {
      const bool run = i + 3 < body.size() && body[i] == 0xED && body[i + 1] == 0xED;
      size += run ? body[i + 2] : 1;
      i += run ? 4 : 1;
    }
    return size == 3 * kBank || size == 3 * kBank + 4; // with the end mark, 00 ED ED 00
  }
  const std::size_t extra = d.size() < 32 ? 0 : le16(d, 30);
  if (extra != 23 && extra != 54 && extra != 55) {
    return false;
  }
  std::size_t at = 32 + extra;
  while (at + 3 <= d.size()) {
    const std::size_t length = le16(d, at);
    at += 3 + (length == 0xFFFF ? kBank : length);
  }
  return at == d.size() && at > 32 + extra;
}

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
    case 14: s.timex = Snapshot::Timex::TC2048; break;
    case 15: s.timex = Snapshot::Timex::TC2068; break;
    case 128: s.timex = Snapshot::Timex::TS2068; break;
    default: throw SnapshotError("unsupported hardware in the .z80 snapshot");
    }
  }
  if (v2 ? hw == 1 || hw == 4 : hw == 1 || hw == 5) {
    s.if1_paged = d[36] == 0xFF;  // an Interface 1: &FF if its ROM was paged in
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
  if (s.timex != Snapshot::Timex::None) {
    s.timex_horizontal_select = d[35];
    s.timex_display_control = d[36];
    if (s.timex != Snapshot::Timex::TC2048) {
      s.ay_selected = d[38];
      std::array<std::uint8_t, 16> ay{};
      std::copy_n(d.begin() + 39, 16, ay.begin());
      s.ay_registers = ay;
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

// ---- .szx: a "ZXST" header, then blocks of a 4-character id and a 32-bit length ----
//   header: magic, major and minor version, machine (0 16K, 1 48K, 2 128K, 3 +2, 4 +2A, 5 +3, 6 +3e,
//           7 Pentagon 128, 8 TC2048, 9 TC2068, 12 TS2068), flags
//   Z80R:   AF BC DE HL AF' BC' DE' HL' IX IY SP PC (16-bit LE), I R IFF1 IFF2 IM, cycles (32),
//           hold-int cycles, flags, MEMPTR
//   SPCR:   border, port &7FFD, port &1FFD (or &EFF7), port &FE, 4 reserved
//   RAMP:   flags (16-bit; bit 0: zlib-compressed), page number, the page
//   AY:     flags, the selected register, the 16 registers
//   IF1:    flags (bit 0 the Interface 1 fitted, bit 2 its ROM paged in), the Microdrives' count, reserved, a
//           custom ROM's size and bytes (none here)
//   MFCE:   the Multiface: model (0 the One, 1 the 128), flags (1 paged, 2 the RAM zlib-compressed, 4 software
//           lockout, 8 the red button disabled, 16 switched off, 32 16K of RAM), its RAM (8K, or 16K)
//   PLSD:   the +D: flags (32-bit; 1 paged, 2 the RAM zlib-compressed, 4 the last step was outwards), the sizes of
//           the RAM and of a ROM of the user's as stored (32-bit each), the ROM's type (0 G+DOS, 1 UNI-DOS, 2 the
//           user's), the control port, the drives' count, the controller's track, sector, data and status, the RAM,
//           the ROM (left: the machine's own is fitted)
//   SCLD:   the Timex ports &F4 and &FF
//   PLTT:   ULAplus: flags (1: the 64-colour palette on), the selected register, the 64 entries
//           (then, from zx-state 1.5, Timex port &FF, not used)
// Other blocks (keyboard, joysticks, tape, disk, peripherals) are not needed to resume the machine.

bool is_szx(std::span<const std::uint8_t> d) {
  return d.size() >= 8 && d[0] == 'Z' && d[1] == 'X' && d[2] == 'S' && d[3] == 'T';
}

Snapshot read_szx(std::span<const std::uint8_t> d) {
  if (!is_szx(d)) {
    throw SnapshotError("this is not a .szx snapshot");
  }
  Snapshot s;
  switch (d[6]) {
  case 0:
  case 1: s.machine = Snapshot::Machine::K48; break;
  case 2:
  case 7: s.machine = Snapshot::Machine::K128; break;  // the Pentagon pages as a 128 does
  case 3: s.machine = Snapshot::Machine::Plus2; break;
  case 4: s.machine = Snapshot::Machine::Plus2a; break;
  case 5:
  case 6: s.machine = Snapshot::Machine::Plus3; break;
  case 8: s.timex = Snapshot::Timex::TC2048; break;
  case 9: s.timex = Snapshot::Timex::TC2068; break;
  case 12: s.timex = Snapshot::Timex::TS2068; break;
  default: throw SnapshotError("unsupported machine in the .szx snapshot");
  }
  const auto le32 = [&](std::size_t at) {
    return static_cast<std::uint32_t>(d[at] | (d[at + 1] << 8) | (d[at + 2] << 16)) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
  };
  bool have_regs = false;
  std::size_t at = 8;
  while (at + 8 <= d.size()) {
    const std::string id(reinterpret_cast<const char*>(d.data() + at), 4);
    const std::size_t size = le32(at + 4);
    at += 8;
    if (at + size > d.size()) {
      throw SnapshotError("the snapshot is truncated");
    }
    const auto b = d.subspan(at, size);
    if (id == "Z80R" && size >= 29) {
      s.af = le16(b, 0);
      s.bc = le16(b, 2);
      s.de = le16(b, 4);
      s.hl = le16(b, 6);
      s.af_ = le16(b, 8);
      s.bc_ = le16(b, 10);
      s.de_ = le16(b, 12);
      s.hl_ = le16(b, 14);
      s.ix = le16(b, 16);
      s.iy = le16(b, 18);
      s.sp = le16(b, 20);
      s.pc = le16(b, 22);
      s.i = b[24];
      s.r = b[25];
      s.iff1 = b[26] != 0;
      s.iff2 = b[27] != 0;
      s.im = b[28] & 0x03;
      have_regs = true;
    } else if (id == "SPCR" && size >= 4) {
      s.border = b[0] & 0x07;
      if (s.is_128()) {
        s.port_7ffd = b[1];
      }
      if (s.machine == Snapshot::Machine::Plus2a || s.machine == Snapshot::Machine::Plus3) {
        s.port_1ffd = b[2];
      }
    } else if (id == "RAMP" && size >= 3) {
      const bool compressed = (le16(b, 0) & 0x0001) != 0;
      const int page = b[2];
      std::vector<std::uint8_t> data(kBank);
      if (compressed) {
        const auto out = zlib_inflate_into(b.subspan(3, size - 3), data);
        if (!out || *out != kBank) {
          throw SnapshotError("a memory page in the snapshot will not decompress");
        }
      } else {
        if (size - 3 < kBank) {
          throw SnapshotError("the snapshot is truncated");
        }
        std::copy_n(b.begin() + 3, kBank, data.begin());
      }
      if (page >= 0 && page < 8) {
        s.banks[static_cast<std::size_t>(page)] = std::move(data);
      }
    } else if (id == std::string("IF1\0", 4) && size >= 2) {
      if ((le16(b, 0) & 0x01) != 0) {
        s.if1_paged = (le16(b, 0) & 0x04) != 0;  // enabled; paged
      }
    } else if (id == "MFCE" && size >= 2) {
      Snapshot::Multiface m;
      m.one = b[0] == 0;
      const auto flags = b[1];
      m.paged = (flags & 0x01) != 0;
      m.lockout = (flags & 0x04) != 0;
      m.red_disabled = (flags & 0x08) != 0;
      std::vector<std::uint8_t> ram((flags & 0x20) != 0 ? 0x4000 : 0x2000);
      if ((flags & 0x02) != 0) {
        const auto out = zlib_inflate_into(b.subspan(2), ram);
        if (!out || *out != ram.size()) {
          throw SnapshotError("the Multiface's RAM in the snapshot will not decompress");
        }
      } else {
        if (size - 2 < ram.size()) {
          throw SnapshotError("the snapshot is truncated");
        }
        std::copy_n(b.begin() + 2, ram.size(), ram.begin());
      }
      std::copy_n(ram.begin(), m.ram.size(), m.ram.begin());  // (a 16K RAM's first 8K: what the Multiface maps)
      if ((flags & 0x10) == 0) {
        s.multiface = m;  // (switched off: as if not fitted)
      }
    } else if (id == "PLSD" && size >= 19) {
      Snapshot::PlusD p;
      const auto flags = le32(at);
      const std::size_t stored = le32(at + 4);
      if (stored > size - 19) {
        throw SnapshotError("the snapshot is truncated");
      }
      p.paged = (flags & 0x01) != 0;
      p.control = b[13];
      p.track = b[15];
      p.sector = b[16];
      p.data = b[17];
      const auto ram = b.subspan(19, stored);
      if ((flags & 0x02) != 0) {
        const auto out = zlib_inflate_into(ram, p.ram);
        if (!out || *out != p.ram.size()) {
          throw SnapshotError("the +D's RAM in the snapshot will not decompress");
        }
      } else {
        if (stored < p.ram.size()) {
          throw SnapshotError("the snapshot is truncated");
        }
        std::copy_n(ram.begin(), p.ram.size(), p.ram.begin());
      }
      s.plus_d = p;
    } else if (id == "SCLD" && size >= 2) {
      s.timex_horizontal_select = b[0];
      s.timex_display_control = b[1];
    } else if (id == "PLTT" && size >= 66) {
      Snapshot::Ulaplus u;
      u.on = (b[0] & 0x01) != 0;
      u.reg = b[1];
      std::copy_n(b.begin() + 2, 64, u.palette.begin());
      s.ulaplus = u;
    } else if (id == std::string("AY\0\0", 4) && size >= 18) {
      s.ay_selected = b[1];
      std::array<std::uint8_t, 16> ay{};
      std::copy_n(b.begin() + 2, 16, ay.begin());
      s.ay_registers = ay;
    }
    at += size;
  }
  if (!have_regs) {
    throw SnapshotError("the snapshot has no Z80 registers");
  }
  if (!s.is_128()) {
    // the 48K's RAM: pages 5, 2 and 0 at &4000, &8000, &C000 (a 16K has only page 5)
    for (const int page : {1, 3, 4, 6, 7}) {
      s.banks[static_cast<std::size_t>(page)].reset();
    }
  }
  return s;
}

std::vector<std::uint8_t> write_szx(const Snapshot& s) {
  std::vector<std::uint8_t> d{'Z', 'X', 'S', 'T', 1, 4};
  switch (s.machine) {
  case Snapshot::Machine::K48:
    switch (s.timex) {
    case Snapshot::Timex::None: d.push_back(1); break;
    case Snapshot::Timex::TC2048: d.push_back(8); break;
    case Snapshot::Timex::TC2068: d.push_back(9); break;
    case Snapshot::Timex::TS2068: d.push_back(12); break;
    }
    break;
  case Snapshot::Machine::K128: d.push_back(2); break;
  case Snapshot::Machine::Plus2: d.push_back(3); break;
  case Snapshot::Machine::Plus2a: d.push_back(4); break;
  case Snapshot::Machine::Plus3: d.push_back(5); break;
  }
  d.push_back(0);  // flags
  const auto put16 = [&](std::vector<std::uint8_t>& v, std::uint16_t x) {
    v.push_back(static_cast<std::uint8_t>(x));
    v.push_back(static_cast<std::uint8_t>(x >> 8));
  };
  const auto block = [&](const char* id, const std::vector<std::uint8_t>& body) {
    d.insert(d.end(), id, id + 4);
    const auto n = static_cast<std::uint32_t>(body.size());
    for (int i = 0; i < 4; ++i) {
      d.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
    }
    d.insert(d.end(), body.begin(), body.end());
  };
  std::vector<std::uint8_t> z80r;
  for (const auto r : {s.af, s.bc, s.de, s.hl, s.af_, s.bc_, s.de_, s.hl_, s.ix, s.iy, s.sp, s.pc}) {
    put16(z80r, r);
  }
  z80r.insert(z80r.end(), {s.i, s.r, static_cast<std::uint8_t>(s.iff1), static_cast<std::uint8_t>(s.iff2),
                           static_cast<std::uint8_t>(s.im)});
  z80r.insert(z80r.end(), {0, 0, 0, 0, 0, 0, 0, 0});  // cycles, hold-int cycles, flags, MEMPTR
  block("Z80R", z80r);
  block("SPCR", {s.border, s.port_7ffd, s.port_1ffd.value_or(0), s.border, 0, 0, 0, 0});
  if (s.if1_paged) {
    // the Interface 1: enabled (bit 0), paged (bit 2), eight Microdrives, its ROM not included
    std::vector<std::uint8_t> if1(2 + 1 + 3 + 32 + 2, 0);
    if1[0] = static_cast<std::uint8_t>(0x01 | (*s.if1_paged ? 0x04 : 0x00));
    if1[2] = 8;
    block("IF1\0", if1);
  }
  for (std::size_t b = 0; b < 8; ++b) {
    if (!s.banks[b]) {
      continue;
    }
    std::vector<std::uint8_t> ramp{0, 0, static_cast<std::uint8_t>(b)};  // uncompressed
    ramp.insert(ramp.end(), s.banks[b]->begin(), s.banks[b]->end());
    ramp.resize(3 + kBank, 0);
    block("RAMP", ramp);
  }
  if (s.ay_registers) {
    std::vector<std::uint8_t> ay{0, s.ay_selected};
    ay.insert(ay.end(), s.ay_registers->begin(), s.ay_registers->end());
    block("AY\0\0", ay);
  }
  if (s.timex != Snapshot::Timex::None) {
    block("SCLD", {s.timex_horizontal_select, s.timex_display_control});
  }
  if (s.multiface) {
    const auto& m = *s.multiface;
    std::vector<std::uint8_t> mfce{static_cast<std::uint8_t>(m.one ? 0 : 1),
                                   static_cast<std::uint8_t>((m.paged ? 0x01 : 0) | (m.lockout ? 0x04 : 0) |
                                                             (m.red_disabled ? 0x08 : 0))};
    mfce.insert(mfce.end(), m.ram.begin(), m.ram.end());  // (uncompressed)
    block("MFCE", mfce);
  }
  if (s.plus_d) {
    const auto& p = *s.plus_d;
    std::vector<std::uint8_t> plsd(19, 0);
    plsd[0] = p.paged ? 0x01 : 0;
    plsd[5] = static_cast<std::uint8_t>(p.ram.size() >> 8); // (uncompressed)
    plsd[13] = p.control;
    plsd[14] = 2; // drives
    plsd[15] = p.track;
    plsd[16] = p.sector;
    plsd[17] = p.data;
    plsd.insert(plsd.end(), p.ram.begin(), p.ram.end());
    block("PLSD", plsd);
  }
  if (s.ulaplus) {
    std::vector<std::uint8_t> pltt{static_cast<std::uint8_t>(s.ulaplus->on ? 1 : 0), s.ulaplus->reg};
    pltt.insert(pltt.end(), s.ulaplus->palette.begin(), s.ulaplus->palette.end());
    block("PLTT", pltt);
  }
  return d;
}

std::vector<std::uint8_t> write_z80(const Snapshot& s) {
  std::vector<std::uint8_t> d(32 + 55, 0);
  const auto put16 = [&d](std::size_t at, std::uint16_t v) {
    d[at] = static_cast<std::uint8_t>(v & 0xFF);
    d[at + 1] = static_cast<std::uint8_t>(v >> 8);
  };
  d[0] = static_cast<std::uint8_t>(s.af >> 8);
  d[1] = static_cast<std::uint8_t>(s.af & 0xFF);
  put16(2, s.bc);
  put16(4, s.hl);
  put16(6, 0);  // version 2 or later: PC is in the extra header
  put16(8, s.sp);
  d[10] = s.i;
  d[11] = static_cast<std::uint8_t>(s.r & 0x7F);
  d[12] = static_cast<std::uint8_t>(((s.r >> 7) & 0x01) | ((s.border & 0x07) << 1));
  put16(13, s.de);
  put16(15, s.bc_);
  put16(17, s.de_);
  put16(19, s.hl_);
  d[21] = static_cast<std::uint8_t>(s.af_ >> 8);
  d[22] = static_cast<std::uint8_t>(s.af_ & 0xFF);
  put16(23, s.iy);
  put16(25, s.ix);
  d[27] = s.iff1 ? 1 : 0;
  d[28] = s.iff2 ? 1 : 0;
  d[29] = static_cast<std::uint8_t>(s.im & 0x03);
  put16(30, 55);  // version 3, with &1FFD
  put16(32, s.pc);
  switch (s.machine) {
  case Snapshot::Machine::K48:
    d[34] = s.if1_paged                              ? 1  // (with an Interface 1)
            : s.timex == Snapshot::Timex::TC2048 ? 14
            : s.timex == Snapshot::Timex::TC2068 ? 15
            : s.timex == Snapshot::Timex::TS2068 ? 128
                                                 : 0;
    break;
  case Snapshot::Machine::K128: d[34] = s.if1_paged ? 5 : 4; break;
  case Snapshot::Machine::Plus2: d[34] = 12; break;
  case Snapshot::Machine::Plus2a: d[34] = 13; break;
  case Snapshot::Machine::Plus3: d[34] = 7; break;
  }
  if (s.if1_paged && *s.if1_paged) {
    d[36] = 0xFF;  // its ROM paged in
  }
  if (s.timex != Snapshot::Timex::None) {
    d[35] = s.timex_horizontal_select;
    d[36] = s.timex_display_control;
    if (s.ay_registers) {
      d[38] = s.ay_selected;
      std::copy(s.ay_registers->begin(), s.ay_registers->end(), d.begin() + 39);
    }
  }
  if (s.is_128()) {
    d[35] = s.port_7ffd;
    d[37] = 0x04;  // the AY is in use
    d[38] = s.ay_selected;
    if (s.ay_registers) {
      std::copy(s.ay_registers->begin(), s.ay_registers->end(), d.begin() + 39);
    }
    d[32 + 54] = s.port_1ffd.value_or(0);
  }
  const auto page = [&](int number, const std::optional<std::vector<std::uint8_t>>& bank) {
    d.insert(d.end(), {0xFF, 0xFF, static_cast<std::uint8_t>(number)});  // &FFFF: 16K, uncompressed
    if (bank && bank->size() == kBank) {
      d.insert(d.end(), bank->begin(), bank->end());
    } else {
      d.insert(d.end(), kBank, 0);
    }
  };
  if (s.is_128()) {
    for (int b = 0; b < 8; ++b) {
      page(b + 3, s.banks[static_cast<std::size_t>(b)]);
    }
  } else {
    page(8, s.banks[5]);
    page(4, s.banks[2]);
    page(5, s.banks[0]);
  }
  return d;
}

} // namespace vitrine::devices::zx
