// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/ppu/window.cc, changed for Vitrine (README.md)

#include <algorithm>

#include "ppu.hh"

namespace nba::core {

void PPU::InitWindow() {
  const int vcount = mmio.vcount;

  for(int i = 0; i < 2; i++) {
    const auto& winv = mmio.winv[i];

    if(vcount == winv.min) {
      window.v_flag[i] = true;
    }

    if(vcount == winv.max) {
      window.v_flag[i] = false;
    }
  }

  window.timestamp_last_sync = scheduler.GetTimestampNow();
  window.cycle = 0;
}

void PPU::DrawWindow() {
  const u64 timestamp_now = scheduler.GetTimestampNow();

  const int cycles = (int)(timestamp_now - window.timestamp_last_sync);

  if(cycles == 0 || window.cycle >= 1024U) {
    return;
  }

  // (Vitrine) only every fourth cycle does anything
  const uint end = std::min(window.cycle + (uint)cycles, 1024U);

  for(int i = 0; i < 2; i++) {
    const uint min = mmio.winh[i].min;
    const uint max = mmio.winh[i].max;
    const bool v_flag = window.v_flag[i];
    bool h_flag = window.h_flag[i];

    for(uint x = (window.cycle + 3U) >> 2; x < (end + 3U) >> 2; x++) {
      if(x == min) {
        h_flag = true;
      }

      if(x == max) {
        h_flag = false;
      }

      if(x < 240) {
        window.buffer[x][i] = h_flag && v_flag;
      }
    }

    window.h_flag[i] = h_flag;
  }

  window.cycle = end;

  window.timestamp_last_sync = timestamp_now;
}

} // namespace nba::core
