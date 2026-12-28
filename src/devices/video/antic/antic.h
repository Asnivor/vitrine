// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/antic.cpp (the display list sequencing, the DMA cycle map and its
//   timings, the NMI timing), GPL-2.0-or-later, Copyright (C) 2008 Avery Lee

#pragma once

#include "devices/video/gtia/gtia.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Atari's ANTIC (C012296): the display list processor. It runs the beam (114 machine cycles a line, 262 lines
// NTSC or 312 PAL), takes the bus from the CPU for its DMA (the display list, the playfield, the player and
// missile graphics, memory refresh), turns the playfield into GTIA's colour codes, and raises the display
// list and vertical blank NMIs. WSYNC holds the CPU (RDY) until cycle 105.
//
// The cycle map follows the Altirra Hardware Reference Manual and Altirra's ANTIC: missile DMA at cycle 0,
// the display list at 1 (and 6-7 for an address), players at 2-5, the NMI at 8; playfield fetches every 2, 4
// or 8 cycles from 10/18/26 (character modes) or 12/20/28 (bitmap modes) for wide, normal and narrow
// playfields, a cycle later for every two of HSCROL; character data three cycles after each name; nine
// refresh cycles from 25, every 4, pushed along by the playfield's; nothing real after cycle 105. Not
// modelled: "abnormal" DMA from playfield timing changed mid-line.
//
// The machine calls step() at the start of each cycle (DMA done through `Bus`, which provides
// `std::uint8_t antic_read(std::uint16_t)` and `std::uint8_t bus_data()`), runs the CPU unless step() says
// the bus was taken, then advance().
class Antic {
public:
  Antic() { reset_cold(); }

  void set_pal(bool pal) { lines_ = pal ? 312 : 262; }
  [[nodiscard]] int lines() const { return lines_; }

  // Power on: everything cleared, NMIST reading $7F (VBI and RNMI seen set, as on the chip).
  void reset_cold();
  // The RESET line (XL/XE): the counters, DMACTL and NMIEN reset; the rest keep.
  void reset_warm();

  // ---- the bus ($D400-$D40F); `gtia` for the registers that change what it is shown ----
  [[nodiscard]] std::uint8_t read(int reg) const;
  void write(int reg, std::uint8_t value, Gtia& gtia);

  template <class Bus>
  bool step(Bus& bus, Gtia& gtia);
  // To the next cycle; a new line at 114 (GTIA finishes the old one and begins the new).
  void advance(Gtia& gtia);

  // ---- for the machine ----
  [[nodiscard]] int x() const { return x_; }
  [[nodiscard]] int y() const { return y_; }
  // An NMI to give the CPU this cycle (taken once).
  [[nodiscard]] bool take_nmi() {
    const bool n = nmi_;
    nmi_ = false;
    return n;
  }
  // WSYNC (the HRM's 4.9): RDY is pulled so that the CPU's first read two cycles or more after the write is held,
  // and that read happens at cycle 105 (or the first cycle after it ANTIC doesn't take). A write up to cycle 103
  // waits for this line's 105, a later one for the next line's. After the CPU's cycle, the machine asks whether to
  // pull RDY now; before it, whether the hold is ending (wsync_releasing: from cycle 105 of its line).
  [[nodiscard]] bool wsync_assert_tick() {
    if (!wsync_ || wsync_countdown_ == 0 || --wsync_countdown_ != 0) {
      return false;
    }
    if (y_ == wsync_line_ && x_ >= 105) {
      wsync_ = false;  // (too late to hold anything: the CPU is already where it would resume)
      return false;
    }
    return true;
  }
  [[nodiscard]] bool wsync_releasing() const {
    return wsync_ && wsync_countdown_ == 0 && y_ == wsync_line_ && x_ >= 105;
  }
  void wsync_done() { wsync_ = false; }
  // The 400/800's RESET key: an RNMI at the next vertical blank.
  void request_reset_nmi() { rnmi_ = true; }
  // The light pen (the beam's position as the pen saw it).
  void set_light_pen(int cc, int line) {
    penh_ = static_cast<std::uint8_t>(cc);
    penv_ = static_cast<std::uint8_t>(line >> 1);
  }
  // Set as the beam reaches line 248 (the vertical blank): a frame's picture is done.
  [[nodiscard]] bool take_frame_end() {
    const bool f = frame_end_;
    frame_end_ = false;
    return f;
  }

  // ---- for tools ----
  [[nodiscard]] std::uint16_t dlist() const { return dlist_; }
  [[nodiscard]] std::uint8_t dmactl() const { return dmactl_; }
  [[nodiscard]] std::uint8_t nmien() const { return nmien_; }
  [[nodiscard]] std::uint8_t reg(int r) const;

  void sync_state(emu::StateArchive& ar);

private:
  enum : std::uint8_t { kNone = 0, kFetch = 1, kDecode = 2, kChar = 3, kTypeMask = 3, kRefresh = 4 };

  void begin_mode_line_timing();
  void update_timing();
  void build_pattern();
  void prefill(Gtia& gtia);
  void decode_bitmap(std::uint8_t byte, int display_cycle, Gtia& gtia) const;
  void decode_text(std::uint8_t c, std::uint8_t d, int display_cycle, Gtia& gtia) const;
  [[nodiscard]] std::uint16_t char_address(std::uint8_t c) const;
  [[nodiscard]] bool hires_mode() const {
    const int m = ir_ & 15;
    return m == 2 || m == 3 || m == 15;
  }
  void inc_dlist() { dlist_ = static_cast<std::uint16_t>((dlist_ & 0xFC00) | ((dlist_ + 1) & 0x03FF)); }
  [[nodiscard]] int row_stop(std::uint8_t latched) const {
    return row_stop_vscroll_ ? latched : ((row_count_ - 1) & 15);
  }

  int lines_ = 262;
  int x_ = 0, y_ = 0;

  // registers
  std::uint8_t dmactl_ = 0, chactl_ = 0, hscrol_ = 0, vscrol_ = 0, pmbase_ = 0, chbase_ = 0, nmien_ = 0;
  std::uint8_t nmist_ = 0x7F, penh_ = 0, penv_ = 0xFF;
  std::uint16_t dlist_ = 0;
  std::uint8_t chbase_pending_ = 0;
  int chbase_delay_ = 0;

  // the display list
  std::uint8_t ir_ = 0, ir_prev_ = 0, dl_next_ = 0;
  std::uint16_t dlist_latch_ = 0;
  int row_counter_ = 0, row_count_ = 1;
  bool row_stop_vscroll_ = false;
  std::uint8_t latched_vscroll_ = 0, latched_vscroll2_ = 0;
  bool dl_active_ = false, extra_loads_ = false, dl_dma_in_time_ = false;
  std::uint16_t memscan_ = 0;

  // this line's playfield
  bool pf_dma_enabled_ = false;  // the mode line's first line: names or graphics fetched
  bool pf_active_ = false;
  bool hscroll_enabled_ = false, hscroll_delay_ = false;
  int hscroll_offset_ = 0;
  int width_ = 0;  // DMACTL bits 0-1: 0 off, 1 narrow, 2 normal, 3 wide
  int pf_start_ = 114, pf_end_ = 114;
  int display_start_ = 110, display_end_ = 110;
  std::array<std::uint8_t, 116> pattern_{};
  std::array<std::uint8_t, 64> linebuf_{};
  int fetch_index_ = 0, char_index_ = 0;

  // NMIs and WSYNC
  std::uint8_t pending_nmi_ = 0, early_nmien_ = 0;
  bool late_nmi_ = false, nmi_ = false, rnmi_ = false;
  bool wsync_ = false;
  int wsync_countdown_ = 0;  // machine cycles until RDY is pulled (0: pulled)
  int wsync_line_ = 0;       // the line whose cycle 105 ends the hold
  bool frame_end_ = false;
};

template <class Bus>
bool Antic::step(Bus& bus, Gtia& gtia) {
  bool busy = false;
  const int x = x_;
  const bool display = y_ >= 8 && y_ < 248;
  if (chbase_delay_ > 0 && --chbase_delay_ == 0) {
    chbase_ = chbase_pending_;
  }
  if (x < 11) {
    switch (x) {
      case 0:
        // missile DMA (player DMA brings it too)
        if ((dmactl_ & 0x0C) != 0 && display) {
          const auto addr = (dmactl_ & 0x10) != 0
                                ? static_cast<std::uint16_t>(((pmbase_ & 0xF8) << 8) + 0x0300 + y_)
                                : static_cast<std::uint16_t>(((pmbase_ & 0xFC) << 8) + 0x0180 + (y_ >> 1));
          gtia.missile_dma(bus.antic_read(addr), x, y_);
          busy = true;
        }
        dl_dma_in_time_ = (dmactl_ & 0x20) != 0;
        dlist_latch_ = dlist_;
        break;
      case 1: {
        pf_dma_enabled_ = false;
        pf_active_ = false;
        if (y_ == 8) {
          dl_active_ = true;
          row_counter_ = 0;
          row_count_ = 1;
          row_stop_vscroll_ = false;
          ir_ = ir_prev_;
        }
        const int stop = row_stop(latched_vscroll_);
        latched_vscroll_ = vscrol_;
        if (row_counter_ != stop) {
          row_counter_ = (row_counter_ + 1) & 15;
          pf_active_ = true;
          if ((ir_ & 15) != 1) {
            extra_loads_ = false;
          }
        } else {
          row_counter_ = 0;
          row_stop_vscroll_ = false;
          if (dl_active_) {
            extra_loads_ = false;
            ir_prev_ = ir_;
            if (dl_dma_in_time_) {
              ir_ = bus.antic_read(dlist_latch_);
              busy = true;
              inc_dlist();
            }
            begin_mode_line_timing();
          }
        }
        hscroll_offset_ = hscroll_enabled_ ? (hscrol_ & 14) >> 1 : 0;
        hscroll_delay_ = hscroll_enabled_ && (hscrol_ & 1) != 0;
        fetch_index_ = char_index_ = 0;
        update_timing();
        gtia.render_to(2 * x + 2);
        gtia.set_hires(hires_mode());
        prefill(gtia);
        break;
      }
      case 2: case 3: case 4: case 5:
        if ((dmactl_ & 0x08) != 0 && display) {
          const int i = x - 2;
          const auto addr = (dmactl_ & 0x10) != 0
                                ? static_cast<std::uint16_t>(((pmbase_ & 0xF8) << 8) + 0x0400 + 0x0100 * i + y_)
                                : static_cast<std::uint16_t>(((pmbase_ & 0xFC) << 8) + 0x0200 + 0x0080 * i + (y_ >> 1));
          gtia.player_dma(i, bus.antic_read(addr), x, y_);
          busy = true;
        }
        break;
      case 6:
        if (extra_loads_ && (dmactl_ & 0x20) != 0) {
          dl_next_ = bus.antic_read(dlist_);
          busy = true;
          inc_dlist();
        }
        latched_vscroll2_ = vscrol_;
        break;
      case 7: {
        if (extra_loads_ && (dmactl_ & 0x20) != 0) {
          const std::uint8_t hi = bus.antic_read(dlist_);
          busy = true;
          inc_dlist();
          const auto addr = static_cast<std::uint16_t>(dl_next_ | (hi << 8));
          if ((ir_ & 15) == 1) {
            dlist_ = addr;
            if ((ir_ & 0x40) != 0) {  // JVB: wait for the vertical blank
              dl_active_ = false;
              extra_loads_ = false;
              ir_ = static_cast<std::uint8_t>(ir_ & ~0x4F);
              row_count_ = 1;
            }
          } else {
            memscan_ = addr;
            extra_loads_ = false;
          }
        }
        early_nmien_ = nmien_;
        pending_nmi_ = 0;
        if (y_ == 248) {
          pending_nmi_ = 0x40;
          nmist_ = static_cast<std::uint8_t>((nmist_ | 0x40) & ~0x80);
          ir_prev_ = ir_;
          ir_ &= 0x20;
        } else if ((ir_ & 0x80) != 0 && row_counter_ == row_stop(latched_vscroll2_)) {
          pending_nmi_ = 0x80;
          nmist_ = static_cast<std::uint8_t>((nmist_ | 0x80) & ~0x40);
        }
        break;
      }
      case 8: {
        const std::uint8_t now = static_cast<std::uint8_t>(pending_nmi_ & early_nmien_);
        const std::uint8_t late = static_cast<std::uint8_t>(pending_nmi_ & nmien_ & ~early_nmien_);
        late_nmi_ = false;
        if (now != 0) {
          nmi_ = true;
        } else if (late != 0) {
          late_nmi_ = true;
        }
        if (y_ == 248 && rnmi_) {
          rnmi_ = false;
          nmist_ |= 0x20;
          nmi_ = true;
        }
        break;
      }
      case 9:
        if (late_nmi_) {
          nmi_ = true;
          late_nmi_ = false;
        }
        break;
      default: break;
    }
  }

  const std::uint8_t p = pattern_[static_cast<std::size_t>(x)];
  if ((p & kRefresh) != 0) {
    busy = true;
  }
  switch (p & kTypeMask) {
    case kFetch: {
      std::uint8_t v;
      if (x < 106) {
        v = bus.antic_read(static_cast<std::uint16_t>(memscan_));
        busy = true;
      } else {
        v = bus.bus_data();  // (a virtual fetch: what is on the bus)
      }
      memscan_ = static_cast<std::uint16_t>((memscan_ & 0xF000) | ((memscan_ + 1) & 0x0FFF));
      const auto i = static_cast<std::size_t>(fetch_index_++ & 63);
      linebuf_[i] = v;
      if ((ir_ & 15) >= 8) {
        decode_bitmap(v, x + 4, gtia);
      }
      break;
    }
    case kDecode:
      decode_bitmap(linebuf_[static_cast<std::size_t>(fetch_index_++ & 63)], x + 4, gtia);
      break;
    case kChar: {
      const std::uint8_t c = linebuf_[static_cast<std::size_t>(char_index_++ & 63)];
      std::uint8_t d;
      if (x < 106) {
        d = bus.antic_read(char_address(c));
        busy = true;
      } else {
        d = bus.bus_data();
      }
      decode_text(c, d, x + 3, gtia);
      break;
    }
    default: break;
  }
  return busy;
}

}  // namespace vitrine::devices
