// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/ppu/background.cc, changed for Vitrine (README.md)

#include <algorithm>

#include "ppu.hh"

namespace nba::core {

void PPU::InitBackground() {
  const u64 timestamp_now = scheduler.GetTimestampNow();

  bg.timestamp_init = timestamp_now;
  bg.timestamp_last_sync = timestamp_now;
  bg.cycle = 0U;

  for(auto& text : bg.text) {
    text.fetches = 0;
  }

  const bool first_scanline = mmio.vcount == 0;

  for(int id = 0; id < 2; id++) {
    auto& bgx = mmio.bgx[id];
    auto& bgy = mmio.bgy[id];

    // @todo: should BGY be latched when BGX was written and vice versa?
    if(bgx.written || first_scanline) {
      bgx._current = bgx.initial;
      bgx.written = false;
    }
    if(bgy.written || first_scanline) {
      bgy._current = bgy.initial;
      bgy.written = false;
    }

    bg.affine[id].x = bgx._current;
    bg.affine[id].y = bgy._current;
  }
}

void PPU::DrawBackground() {
  const u64 timestamp_now = scheduler.GetTimestampNow();

  const int cycles = (int)(timestamp_now - bg.timestamp_last_sync);

  if(cycles == 0 || bg.cycle >= 1232U) {
    return;
  }

  const int mode = mmio.dispcnt.mode;

  switch(mode) {
    case 0: DrawBackgroundImpl<0>(cycles); break;
    case 1: DrawBackgroundImpl<1>(cycles); break;
    case 2: DrawBackgroundImpl<2>(cycles); break;
    case 3: DrawBackgroundImpl<3>(cycles); break;
    case 4: DrawBackgroundImpl<4>(cycles); break;
    case 5: DrawBackgroundImpl<5>(cycles); break;
    case 6:
    case 7: DrawBackgroundImpl<7>(cycles); break;
  }

  bg.timestamp_last_sync = timestamp_now;
}

// (Vitrine) What RenderMode0BG() does in the cycles from `from` up to `to`, one background after the other. It gives up
// without having changed anything but the picture's buffer, which is drawn again, where a fetch would lie outside of the
// backgrounds' memory: what is read there depends on the other backgrounds' last fetch.
bool PPU::DrawTextBackgrounds(uint enabled, uint from, uint to) {
  if(ForcedBlank()) {
    return false;
  }

  const u32 boundary = GetSpriteVRAMBoundary();
  Background::Text texts[4];
  uint last_fetch_cycle = 0U;
  u32 last_fetch_address = 0U;

  for(uint id = 0; id < 4; id++) {
    Background::Text text = bg.text[id];

    if((enabled & (1U << id)) == 0U) {
      continue;
    }

    const auto& bgcnt = mmio.bgcnt[id];
    const bool full_palette = bgcnt.full_palette;
    const uint bits = full_palette ? 8U : 4U;
    const uint mask = full_palette ? 0xFFU : 0x0FU;
    const uint bghofs = mmio.bghofs[id];
    const uint line = mmio.vcount + mmio.bgvofs[id] - (bgcnt.mosaic_enable ? (uint)mmio.mosaic.bg._counter_y : 0U);
    const uint grid_y = line >> 3;
    uint fetch_cycle = 0U;
    u32 fetch_address = 0U;

    const auto Fetch = [&](uint cycle, u32 address) {
      fetch_cycle = cycle;
      fetch_address = address;
      return read<u16>(vram, address);
    };

    for(uint cycle = from + ((id - from) & 3U); cycle < to;) {
      if(text.fetches > 0 && text.piso.remaining == 0) {
        if(text.tile.address >= boundary) {
          return false;
        }

        u16 data = Fetch(cycle, text.tile.address);

        if(text.tile.flip_x) {
          data = (u16)((data >> 8) | (data << 8));

          if(!full_palette) {
            data = (u16)(((data & 0xF0F0U) >> 4) | ((data & 0x0F0FU) << 4));
          }

          text.tile.address -= sizeof(u16);
        } else {
          text.tile.address += sizeof(u16);
        }

        text.piso.data = data;
        text.piso.remaining = 4;
        text.fetches--;
      }

      // The dots up to the next fetch, of a tile or of the map.
      const uint first_step = (cycle >> 2) + (bghofs & 7U);
      int dots = 1;

      if(text.piso.remaining > 0) {
        dots = std::min({
          std::max(text.piso.remaining * 4 / (int)bits, 1), (int)((0U - first_step) & 7U) + 1, (int)((to - cycle + 3U) >> 2)});
      }

      const uint palette = full_palette ? 0U : text.tile.palette << 4;
      const int screen_x = (int)(cycle >> 2) - 9;
      uint data = text.piso.data;

      for(int dot = 0; dot < dots; dot++) {
        const uint index = data & mask;

        if((uint)(screen_x + dot) < 240U) {
          bg.buffer[screen_x + dot][id] = index != 0U ? index | palette : 0U;
        }

        data >>= bits;
      }

      text.piso.data = (u16)data;
      text.piso.remaining -= dots * (int)bits / 4;

      cycle += (uint)(dots - 1) * 4U;

      const uint step = first_step + (uint)(dots - 1);

      if(cycle < 1007U && step >= 8U && (step & 7U) == 0U) {
        const uint grid_x = (bghofs >> 3) + (step >> 3) - 1U;
        const uint screen_h = (grid_x >> 5) & 1U;
        const uint screen_v = (grid_y >> 5) & 1U;
        uint map_block = bgcnt.map_block;

        switch(bgcnt.size) {
          case 1: map_block += screen_h; break;
          case 2: map_block += screen_v; break;
          case 3: map_block += screen_h + (screen_v << 1); break;
        }

        const u32 address = (map_block << 11) + ((grid_y & 31U) << 6) + ((grid_x & 31U) << 1);

        if(address >= boundary) {
          return false;
        }

        const u16 tile = Fetch(cycle, address);

        if(cycle < 1004U) {
          const uint number = tile & 0x3FFU;
          const uint tile_y = (tile & (1U << 11)) ? 7U - (line & 7U) : line & 7U;

          text.tile.palette = tile >> 12;
          text.tile.flip_x = tile & (1U << 10);
          text.tile.address = ((u32)bgcnt.tile_block << 14) + (number << (full_palette ? 6 : 5)) +
                              (tile_y << (full_palette ? 3 : 2)) + (text.tile.flip_x ? (full_palette ? 6U : 2U) : 0U);
          text.fetches = full_palette ? 4 : 2;
          text.piso.remaining = 0;
        }
      }

      cycle += 4U;
    }

    texts[id] = text;

    if(fetch_cycle > last_fetch_cycle) {
      last_fetch_cycle = fetch_cycle;
      last_fetch_address = fetch_address;
    }
  }

  for(uint id = 0; id < 4; id++) {
    if(enabled & (1U << id)) {
      bg.text[id] = texts[id];
    }
  }

  if(last_fetch_cycle != 0U) {
    bg.timestamp_vram_access = bg.timestamp_init + last_fetch_cycle;
    vram_bg_latch = read<u16>(vram, last_fetch_address & ~1U);
  }

  return true;
}

template<int mode> void PPU::DrawBackgroundImpl(int cycles) {
  const u16 latched_dispcnt_and_current_dispcnt = mmio.dispcnt_latch[0] & mmio.dispcnt.hword;

  /**
   * @todo: we are losing out on some possible optimizations,
   * by implementing the various BG modes in separate methods,
   * which we have to call on a per-cycle basis.
   */
  for(int i = 0; i < cycles; i++) {
    // We add one to the cycle counter for convenience,
    // because it makes some of the timing math simpler.
    const uint cycle = 1U + bg.cycle;

    // (Vitrine) Past the picture and with no tile left to fetch, the shift registers only run dry.
    if(cycle >= 1007U && cycle < 1232U) {
      bool idle = true;

      if constexpr(mode <= 1) {
        for(uint id = 0; id < (mode == 0 ? 4U : 2U); id++) {
          idle = idle && (!(latched_dispcnt_and_current_dispcnt & (256U << id)) || bg.text[id].fetches <= 0);
        }
      }

      if(idle) {
        const uint skipped = std::min((uint)(cycles - i), 1232U - cycle);

        if constexpr(mode <= 1) {
          for(uint id = 0; id < (mode == 0 ? 4U : 2U); id++) {
            if(!(latched_dispcnt_and_current_dispcnt & (256U << id))) {
              continue;
            }

            auto& piso = bg.text[id].piso;
            const uint turns = (skipped + 3U - ((id - cycle) & 3U)) >> 2;
            const uint bits = mmio.bgcnt[id].full_palette ? 8U : 4U;

            piso.data = (u16)(turns * bits < 16U ? piso.data >> (turns * bits) : 0U);
            piso.remaining -= (int)(turns * bits >> 2);
          }
        }

        bg.cycle += skipped;
        i += (int)skipped - 1;
        continue;
      }
    }

    // (Vitrine) a longer stretch at once
    if constexpr(mode == 0) {
      const uint to = std::min(cycle + (uint)(cycles - i), 1007U);

      if(i == 0 && to >= cycle + 16U && DrawTextBackgrounds((latched_dispcnt_and_current_dispcnt >> 8) & 15U, cycle, to)) {
        bg.cycle += to - cycle;
        i += (int)(to - cycle) - 1;
        continue;
      }
    }

    // text-mode backgrounds
    if constexpr(mode <= 1) {
      const uint id = cycle & 3U; // BG0 - BG3

      if((id <= 1 || mode == 0) && (latched_dispcnt_and_current_dispcnt & (256U << id))) {
        RenderMode0BG(id, cycle);
      }
    }

    if(cycle < 1007U) {
      // affine backgrounds
      if constexpr(mode == 1 || mode == 2) {
        const int id = ~(cycle >> 1) & 1; // 0: BG2, 1: BG3

        if((id == 0 || mode == 2) && (latched_dispcnt_and_current_dispcnt & (1024U << id))) {
          RenderMode2BG(id, cycle);
        }
      }

      if constexpr(mode == 3) {
        if(latched_dispcnt_and_current_dispcnt & 1024U) {
          RenderMode3BG(cycle);
        }
      }

      if constexpr(mode == 4) {
        if(latched_dispcnt_and_current_dispcnt & 1024U) {
          RenderMode4BG(cycle);
        }
      }

      if constexpr(mode == 5) {
        if(latched_dispcnt_and_current_dispcnt & 1024U) {
          RenderMode5BG(cycle);
        }
      }
    }

    // @todo: research mosaic timing and narrow down the BG X/Y timing more precisely.
    if(cycle == 1232U) {
      auto& mosaic = mmio.mosaic;

      if(mmio.vcount < 159) {
        if(++mosaic.bg._counter_y == mosaic.bg.size_y) {
          mosaic.bg._counter_y = 0;
        } else {
          mosaic.bg._counter_y &= 15;
        }
      } else {
        mosaic.bg._counter_y = 0;
      }

      auto& bgx = mmio.bgx;
      auto& bgy = mmio.bgy;
      auto& bgpb = mmio.bgpb;
      auto& bgpd = mmio.bgpd;

      const auto AdvanceBGXY = [&](int id) {
        auto bg_id = 2 + id;

        /* Do not update internal X/Y unless the latched BG enable bit is set.
         * This behavior was confirmed on real hardware.
         */
        if(latched_dispcnt_and_current_dispcnt & (256U << bg_id)) {
          if(mmio.bgcnt[bg_id].mosaic_enable) {
            if(mosaic.bg._counter_y == 0) {
              bgx[id]._current += mosaic.bg.size_y * bgpb[id];
              bgy[id]._current += mosaic.bg.size_y * bgpd[id];
            }
          } else {
            bgx[id]._current += bgpb[id];
            bgy[id]._current += bgpd[id];
          }
        }
      };

      if constexpr(mode >= 1 && mode <= 5) {
        AdvanceBGXY(0);
      }

      if constexpr(mode == 2) {
        AdvanceBGXY(1);
      }
    }

    if(++bg.cycle == 1232U) {
      break;
    }
  }
}

} // namespace nba::core
