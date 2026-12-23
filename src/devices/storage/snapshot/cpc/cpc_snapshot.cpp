// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/cpc/cpc_snapshot.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::devices {

bool is_cpc_snapshot(std::span<const std::uint8_t> d) {
  return d.size() >= 0x100 && std::memcmp(d.data(), "MV - SNA", 8) == 0;
}

CpcSnapshot read_cpc_snapshot(std::span<const std::uint8_t> d) {
  if (!is_cpc_snapshot(d)) {
    throw std::runtime_error("not a CPC snapshot (no \"MV - SNA\" signature)");
  }
  CpcSnapshot s;
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8)); };
  s.version = d[0x10];
  s.f = d[0x11];
  s.a = d[0x12];
  s.c = d[0x13];
  s.b = d[0x14];
  s.e = d[0x15];
  s.d = d[0x16];
  s.l = d[0x17];
  s.h = d[0x18];
  s.r = d[0x19];
  s.i = d[0x1A];
  s.iff1 = d[0x1B] != 0;
  s.iff2 = d[0x1C] != 0;
  s.ix = word(0x1D);
  s.iy = word(0x1F);
  s.sp = word(0x21);
  s.pc = word(0x23);
  s.interrupt_mode = d[0x25] & 3;
  s.af2 = word(0x26);
  s.bc2 = word(0x28);
  s.de2 = word(0x2A);
  s.hl2 = word(0x2C);
  s.selected_pen = d[0x2E];
  for (std::size_t i = 0; i < 17; ++i) {
    s.inks[i] = static_cast<std::uint8_t>(d[0x2F + i] & 0x1F);
  }
  s.rmr = d[0x40];
  s.ram_config = d[0x41];
  s.crtc_selected = d[0x42];
  for (std::size_t i = 0; i < 18; ++i) {
    s.crtc_registers[i] = d[0x43 + i];
  }
  s.rom_select = d[0x55];
  s.ppi_a = d[0x56];
  s.ppi_b = d[0x57];
  s.ppi_c = d[0x58];
  s.ppi_control = d[0x59];
  s.psg_selected = d[0x5A];
  for (std::size_t i = 0; i < 16; ++i) {
    s.psg_registers[i] = d[0x5B + i];
  }
  const int dump_kb = word(0x6B);
  if (dump_kb > 0) {
    for (int page = 0; page * 64 < dump_kb; ++page) {
      std::vector<std::uint8_t> bytes(0x10000, 0);
      const std::size_t from = 0x100 + static_cast<std::size_t>(page) * 0x10000;
      if (from < d.size()) {
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(from), std::min<std::size_t>(0x10000, d.size() - from), bytes.begin());
      }
      s.pages.push_back(std::move(bytes));
    }
    return s;
  }
  // version 3 with no plain dump: MEMn chunks after the header, packed with &E5 runs
  std::size_t pos = 0x100;
  while (pos + 8 <= d.size()) {
    const std::string id(reinterpret_cast<const char*>(d.data() + pos), 4);
    const std::size_t length = d[pos + 4] | (d[pos + 5] << 8) | (d[pos + 6] << 16) | (static_cast<std::size_t>(d[pos + 7]) << 24);
    const std::size_t body = pos + 8;
    if (body + length > d.size()) {
      break;
    }
    if (id.starts_with("MEM") && id[3] >= '0' && id[3] <= '8') {
      const auto page = static_cast<std::size_t>(id[3] - '0');
      while (s.pages.size() <= page) {
        s.pages.emplace_back(0x10000, std::uint8_t{0});
      }
      auto& b = s.pages[page];
      if (length == 0x10000) {
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(body), length, b.begin());
      } else {
        std::size_t o = 0;
        const std::size_t end = body + length;
        for (std::size_t i = body; i < end && o < b.size();) {
          const std::uint8_t v = d[i++];
          if (v != 0xE5 || i >= end) {
            b[o++] = v;
            continue;
          }
          const int n = d[i++];
          if (n == 0) {
            b[o++] = 0xE5;
            continue;
          }
          const std::uint8_t fill = i < end ? d[i++] : 0;
          for (int k = 0; k < n && o < b.size(); ++k) {
            b[o++] = fill;
          }
        }
      }
    }
    pos = body + length;
  }
  return s;
}

} // namespace vitrine::devices
