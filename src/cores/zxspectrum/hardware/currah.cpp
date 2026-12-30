// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) Nigel Barnes, Thomas Busse (MAME, BSD-3-Clause: licenses/MAME-uspeech-BSD-3-Clause.txt)
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/spectrum/uspeech.cpp (the Currah MicroSpeech: its ROM's paging, its addresses
// and the SP0256's clocks), BSD-3-Clause

#include "cores/zxspectrum/hardware/currah.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::zx {

CurrahSpeech::CurrahSpeech(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> al2, std::int64_t cpu_hz)
    : chip_(std::move(al2), kResetHz, cpu_hz) {
  std::copy_n(rom.begin(), std::min(rom.size(), kRomSize), rom_.begin());
}

std::uint8_t CurrahSpeech::read(std::uint16_t addr, int cycle, devices::StereoSynth& out) {
  if (addr >= 0x1000 && addr < 0x2000) {
    return chip_.at(cycle, out).load_request() ? 0x00 : 0x01;
  }
  return peek(addr);
}

std::uint8_t CurrahSpeech::peek(std::uint16_t addr) const {
  if (addr < 0x1000) {
    return rom_[addr & (kRomSize - 1)];
  }
  if (addr < 0x2000) {
    return chip_.chip().load_request() ? 0x00 : 0x01;
  }
  return 0xFF;
}

void CurrahSpeech::write(std::uint16_t addr, std::uint8_t value, int cycle, devices::StereoSynth& out) {
  switch (addr & 0xF001) {
  case 0x1000:
  case 0x1001: chip_.write(static_cast<std::uint8_t>(value & 0x3F), cycle, out); break;
  case 0x3000:
    clock_ = kLowHz;
    chip_.set_clock(clock_, cycle, out);
    break;
  case 0x3001:
    clock_ = kHighHz;
    chip_.set_clock(clock_, cycle, out);
    break;
  default: break;
  }
}

void CurrahSpeech::reset() {
  paged_ = false;
  chip_.reset();
  clock_ = kResetHz;
  chip_.set_clock_now(clock_);
}

void CurrahSpeech::sync_state(emu::StateArchive& ar) {
  ar.section("CurrahSpeech", 1, [&] {
    ar.sync("paged", paged_);
    ar.sync("clock", clock_);
    chip_.sync_fields(ar);
    if (ar.is_reading()) {
      chip_.set_clock_now(clock_);
    }
  });
}

} // namespace vitrine::cores::zx
