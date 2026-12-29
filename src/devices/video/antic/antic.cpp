// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/antic.cpp (the display list sequencing, the DMA cycle map and its
//   timings, the NMI timing), GPL-2.0-or-later, Copyright (C) 2008 Avery Lee

#include "devices/video/antic/antic.h"

namespace vitrine::devices {

namespace {

// Cycles between playfield fetches, by mode (0: none).
constexpr std::array<int, 16> kFetchStep = {0, 0, 2, 2, 2, 2, 4, 4, 8, 8, 4, 4, 4, 2, 2, 2};
// Scan lines per mode line.
constexpr std::array<int, 16> kRows = {1, 1, 8, 10, 8, 16, 8, 16, 8, 4, 4, 2, 1, 2, 1, 1};
// Two bits of a low-resolution pixel as GTIA's playfield code.
constexpr std::array<std::uint8_t, 4> kPf2 = {0, Gtia::kPF0, Gtia::kPF1, Gtia::kPF2};

}  // namespace

void Antic::reset_cold() {
  dmactl_ = chactl_ = hscrol_ = vscrol_ = pmbase_ = chbase_ = nmien_ = 0;
  nmist_ = 0x7F;
  penh_ = 0;
  penv_ = 0xFF;
  dlist_ = 0;
  chbase_pending_ = 0;
  chbase_delay_ = 0;
  ir_ = ir_prev_ = dl_next_ = 0;
  dlist_latch_ = 0;
  row_counter_ = 0;
  row_count_ = 1;
  row_stop_vscroll_ = false;
  latched_vscroll_ = latched_vscroll2_ = 0;
  dl_active_ = extra_loads_ = dl_dma_in_time_ = false;
  memscan_ = 0;
  linebuf_.fill(0);
  wsync_ = false;
  wsync_countdown_ = 0;
  rnmi_ = false;
  reset_warm();
}

void Antic::reset_warm() {
  x_ = 0;
  y_ = 0;
  dmactl_ = 0;
  nmien_ = 0;
  extra_loads_ = false;
  pf_dma_enabled_ = pf_active_ = false;
  hscroll_enabled_ = hscroll_delay_ = false;
  hscroll_offset_ = 0;
  width_ = 0;
  pending_nmi_ = early_nmien_ = 0;
  late_nmi_ = nmi_ = false;
  frame_end_ = false;
  fetch_index_ = char_index_ = 0;
  update_timing();
}

std::uint8_t Antic::read(int reg) const {
  switch (reg & 15) {
    case 0x0B: {
      // VCOUNT: the line, as it increments at cycle 111 (and wraps to 0 a cycle later)
      int y = y_;
      if (x_ >= 111) {
        ++y;
        if (x_ >= 112 && y >= lines_) {
          y = 0;
        }
      }
      return static_cast<std::uint8_t>(y >> 1);
    }
    case 0x0C: return penh_;
    case 0x0D: return penv_;
    case 0x0F: return nmist_;
    default: return 0xFF;
  }
}

std::uint8_t Antic::reg(int r) const {
  switch (r & 15) {
    case 0x00: return dmactl_;
    case 0x01: return chactl_;
    case 0x02: return static_cast<std::uint8_t>(dlist_);
    case 0x03: return static_cast<std::uint8_t>(dlist_ >> 8);
    case 0x04: return hscrol_;
    case 0x05: return vscrol_;
    case 0x07: return pmbase_;
    case 0x09: return chbase_;
    case 0x0E: return nmien_;
    default: return read(r);
  }
}

void Antic::write(int reg, std::uint8_t value, Gtia& gtia) {
  switch (reg & 15) {
    case 0x00:
      value &= 0x3F;
      if (value != dmactl_) {
        gtia.render_to(2 * x_ + 2);
        dmactl_ = value;
        update_timing();
      }
      break;
    case 0x01: chactl_ = static_cast<std::uint8_t>(value & 7); break;
    case 0x02: dlist_ = static_cast<std::uint16_t>((dlist_ & 0xFF00) | value); break;
    case 0x03: dlist_ = static_cast<std::uint16_t>((dlist_ & 0x00FF) | (value << 8)); break;
    case 0x04:
      value &= 15;
      if (value != hscrol_) {
        hscrol_ = value;
        if (hscroll_enabled_) {
          hscroll_delay_ = (value & 1) != 0;
          hscroll_offset_ = (value & 14) >> 1;
          update_timing();
        }
      }
      break;
    case 0x05:
      vscrol_ = static_cast<std::uint8_t>(value & 15);
      if (x_ >= 1 && x_ < 109) {
        latched_vscroll_ = vscrol_;
      }
      break;
    case 0x07: pmbase_ = static_cast<std::uint8_t>(value & 0xFC); break;
    case 0x09:
      chbase_pending_ = value;
      chbase_delay_ = 2;
      break;
    case 0x0A: {  // WSYNC: the CPU held until cycle 105 (of the next line when written after cycle 103)
      const int line = x_ <= 103 ? y_ : (y_ + 1) % lines_;
      // a second write before the first has pulled RDY (INC WSYNC's two writes) keeps the first, unless it is
      // for a later line
      if (!wsync_ || wsync_countdown_ == 0 || line != wsync_line_) {
        wsync_ = true;
        wsync_countdown_ = 3;
        wsync_line_ = line;
      }
      break;
    }
    case 0x0E: nmien_ = static_cast<std::uint8_t>(value & 0xC0); break;
    case 0x0F:  // NMIRES (a pending NMI written at cycle 7 survives)
      nmist_ = 0x1F;
      if (x_ == 7 && pending_nmi_ != 0) {
        nmist_ |= pending_nmi_;
      }
      break;
    default: break;
  }
}

// A new mode line's instruction: its rows, its scrolling, and whether it loads an address next.
void Antic::begin_mode_line_timing() {
  const int mode = ir_ & 15;
  if (mode == 1 || (mode >= 2 && (ir_ & 0x40) != 0)) {
    extra_loads_ = true;
  }
  row_counter_ = 0;
  row_count_ = mode == 0 ? ((ir_ >> 4) & 7) + 1 : kRows[static_cast<std::size_t>(mode)];
  // vertical scrolling: entering a scrolled region starts at VSCROL; leaving it stops at VSCROL
  std::uint8_t prev = ir_prev_, cur = ir_;
  if ((prev & 15) < 2) {
    prev = 0;
  }
  if ((cur & 15) < 2) {
    cur = 0;
  }
  if (((cur ^ prev) & 0x20) != 0) {
    if ((cur & 0x20) != 0) {
      row_counter_ = vscrol_;
    } else {
      row_stop_vscroll_ = true;
    }
  }
  hscroll_enabled_ = mode != 1 && (cur & 0x10) != 0;
  pf_dma_enabled_ = true;
  pf_active_ = true;
}

void Antic::update_timing() {
  width_ = dmactl_ & 3;
  int fetch_width = width_;
  if (hscroll_enabled_ && fetch_width != 0 && fetch_width != 3) {
    ++fetch_width;
  }
  static constexpr int kDisplayStart[4] = {110, 32, 24, 22};
  static constexpr int kDisplayEnd[4] = {110, 96, 104, 112};
  display_start_ = kDisplayStart[width_];
  display_end_ = kDisplayEnd[width_];
  pf_start_ = pf_end_ = 114;
  const int mode = ir_ & 15;
  if (mode >= 2 && fetch_width != 0) {
    static constexpr int kTextStart[4] = {0, 26, 18, 10};
    static constexpr int kLength[4] = {0, 64, 80, 96};
    pf_start_ = kTextStart[fetch_width] + (mode >= 8 ? 2 : 0) + hscroll_offset_;
    pf_end_ = pf_start_ + kLength[fetch_width];
  }
  build_pattern();
}

void Antic::build_pattern() {
  // (only the cycles still to come change: what has been fetched this line stays)
  const int from = x_ + 1;
  for (int c = from; c < static_cast<int>(pattern_.size()); ++c) {
    pattern_[static_cast<std::size_t>(c)] = kNone;
  }
  const int mode = ir_ & 15;
  const int step = kFetchStep[static_cast<std::size_t>(mode)];
  if (step != 0 && pf_active_ && pf_start_ < pf_end_) {
    const bool text = mode < 8;
    for (int c = pf_start_; c < pf_end_; c += step) {
      if (text) {
        if (pf_dma_enabled_ && c >= from && c < 114) {
          pattern_[static_cast<std::size_t>(c)] = kFetch;
        }
        if (c + 3 >= from && c + 3 < 114) {
          pattern_[static_cast<std::size_t>(c + 3)] = kChar;
        }
      } else if (c >= from && c < 114) {
        pattern_[static_cast<std::size_t>(c)] = pf_dma_enabled_ ? kFetch : kDecode;
      }
    }
  }
  // memory refresh: nine cycles from 25, every 4, each pushed to the next free cycle (none after 106)
  const auto busy = [&](int c) {
    const std::uint8_t t = pattern_[static_cast<std::size_t>(c)] & kTypeMask;
    return (t == kFetch || t == kChar) && c < 106;
  };
  int r = 24;
  for (int xr = 25; xr < 61; xr += 4) {
    if (r >= xr) {
      continue;
    }
    r = xr;
    while (r < 107) {
      if (!busy(r)) {
        if (r >= from) {
          pattern_[static_cast<std::size_t>(r)] |= kRefresh;
        }
        ++r;
        break;
      }
      ++r;
    }
  }
}

void Antic::prefill(Gtia& gtia) {
  // a high-resolution line's playfield is PF2 across its window, the pixels decoded over it
  if (hires_mode() && width_ != 0) {
    std::uint8_t* pf = gtia.playfield();
    for (int cc = 2 * display_start_; cc < 2 * display_end_; ++cc) {
      pf[cc] = Gtia::kPF2;
    }
  }
}

std::uint16_t Antic::char_address(std::uint8_t c) const {
  const int mode = ir_ & 15;
  const int reflect = (chactl_ & 4) != 0 ? 7 : 0;
  if (mode == 6 || mode == 7) {
    const int row = (mode == 7 ? row_counter_ >> 1 : row_counter_ & 7) ^ reflect;
    return static_cast<std::uint16_t>(((chbase_ & 0xFE) << 8) + ((c & 0x3F) << 3) + row);
  }
  const int row = (mode == 5 ? row_counter_ >> 1 : row_counter_ & 7) ^ reflect;
  return static_cast<std::uint16_t>(((chbase_ & 0xFC) << 8) + ((c & 0x7F) << 3) + row);
}

void Antic::decode_bitmap(std::uint8_t byte, int display_cycle, Gtia& gtia) const {
  const int mode = ir_ & 15;
  const int lo = 2 * display_start_, hi = 2 * display_end_;
  int cc = 2 * display_cycle + (hscroll_delay_ ? 1 : 0);
  std::uint8_t* pf = gtia.playfield();
  std::uint8_t* an = gtia.an();
  const auto put = [&](int at, std::uint8_t code, int n) {
    for (int k = 0; k < n; ++k, ++at) {
      if (at >= lo && at < hi) {
        pf[at] = code;
      }
    }
  };
  switch (mode) {
    case 8:  // 4 pixels of 2 bits, 4 colour clocks each
      for (int i = 0; i < 4; ++i, cc += 4) {
        put(cc, kPf2[static_cast<std::size_t>((byte >> (6 - 2 * i)) & 3)], 4);
      }
      break;
    case 9:  // 8 pixels of 1 bit, 2 colour clocks each
      for (int i = 0; i < 8; ++i, cc += 2) {
        put(cc, ((byte >> (7 - i)) & 1) != 0 ? Gtia::kPF0 : 0, 2);
      }
      break;
    case 10:  // 4 pixels of 2 bits, 2 colour clocks each
      for (int i = 0; i < 4; ++i, cc += 2) {
        put(cc, kPf2[static_cast<std::size_t>((byte >> (6 - 2 * i)) & 3)], 2);
      }
      break;
    case 11:
    case 12:  // 8 pixels of 1 bit, 1 colour clock each
      for (int i = 0; i < 8; ++i, ++cc) {
        put(cc, ((byte >> (7 - i)) & 1) != 0 ? Gtia::kPF0 : 0, 1);
      }
      break;
    case 13:
    case 14:  // 4 pixels of 2 bits, 1 colour clock each
      for (int i = 0; i < 4; ++i, ++cc) {
        put(cc, kPf2[static_cast<std::size_t>((byte >> (6 - 2 * i)) & 3)], 1);
      }
      break;
    case 15:  // 8 high-resolution pixels, two a colour clock
      for (int i = 0; i < 4; ++i, ++cc) {
        if (cc >= lo && cc < hi) {
          an[cc] = static_cast<std::uint8_t>((byte >> (6 - 2 * i)) & 3);
        }
      }
      break;
    default: break;
  }
}

void Antic::decode_text(std::uint8_t c, std::uint8_t d, int display_cycle, Gtia& gtia) const {
  const int mode = ir_ & 15;
  const int lo = 2 * display_start_, hi = 2 * display_end_;
  int cc = 2 * display_cycle + (hscroll_delay_ ? 1 : 0);
  std::uint8_t* pf = gtia.playfield();
  std::uint8_t* an = gtia.an();
  switch (mode) {
    case 2:
    case 3: {
      const std::uint8_t himask = (c & 0x80) != 0 ? 0xFF : 0x00;
      const auto inv = static_cast<std::uint8_t>(himask & ((chactl_ & 2) != 0 ? 0xFF : 0x00));
      const std::uint8_t blink = (chactl_ & 1) != 0 ? 0x00 : 0xFF;
      if (mode == 2) {
        // rows 8 and 9 (vertically scrolled) are blank but for the characters with descenders
        if ((row_counter_ & 14) == 8 && (c & 0x60) != 0x60) {
          d = 0;
        }
        d = static_cast<std::uint8_t>((d & (~himask | blink)) ^ inv);
      } else {
        // mode 3: the characters $60-$7F drop two rows (their first two shown at rows 8 and 9)
        std::uint8_t mask = row_counter_ >= 2 ? 0xFF : 0x00;
        if ((row_counter_ & 6) == 0 && (c & 0x60) != 0x60) {
          mask ^= 0xFF;
        }
        d = static_cast<std::uint8_t>(d & (~himask | blink));
        d = static_cast<std::uint8_t>(inv ^ (mask & d));
      }
      for (int i = 0; i < 4; ++i, ++cc) {
        if (cc >= lo && cc < hi) {
          an[cc] = static_cast<std::uint8_t>((d >> (6 - 2 * i)) & 3);
        }
      }
      break;
    }
    case 4:
    case 5: {
      const std::uint8_t three = (c & 0x80) != 0 ? Gtia::kPF3 : Gtia::kPF2;
      for (int i = 0; i < 4; ++i, ++cc) {
        const int v = (d >> (6 - 2 * i)) & 3;
        if (cc >= lo && cc < hi) {
          pf[cc] = v == 3 ? three : kPf2[static_cast<std::size_t>(v)];
        }
      }
      break;
    }
    case 6:
    case 7: {
      const auto color = static_cast<std::uint8_t>(1 << (c >> 6));
      for (int i = 0; i < 8; ++i, ++cc) {
        if (cc >= lo && cc < hi) {
          pf[cc] = ((d >> (7 - i)) & 1) != 0 ? color : 0;
        }
      }
      break;
    }
    default: break;
  }
}

void Antic::advance(Gtia& gtia) {
  if (++x_ < 114) {
    return;
  }
  x_ = 0;
  gtia.end_line();
  if (++y_ >= lines_) {
    y_ = 0;
    dl_active_ = false;
  } else if (y_ >= 248) {
    if (y_ == 248) {
      frame_end_ = true;
    }
    dl_active_ = false;
    extra_loads_ = false;
  }
  // a new line: the playfield is rebuilt at cycle 1
  pf_active_ = false;
  pf_dma_enabled_ = false;
  for (auto& p : pattern_) {
    p = kNone;
  }
  gtia.begin_line(y_, hires_mode(), y_ < 8 || y_ >= 248);
}

void Antic::sync_state(emu::StateArchive& ar) {
  ar.section("Antic", 1, [&] {
    ar.sync("lines", lines_);
    ar.sync("x", x_);
    ar.sync("y", y_);
    ar.sync("dmactl", dmactl_);
    ar.sync("chactl", chactl_);
    ar.sync("hscrol", hscrol_);
    ar.sync("vscrol", vscrol_);
    ar.sync("pmbase", pmbase_);
    ar.sync("chbase", chbase_);
    ar.sync("nmien", nmien_);
    ar.sync("nmist", nmist_);
    ar.sync("penh", penh_);
    ar.sync("penv", penv_);
    ar.sync("dlist", dlist_);
    ar.sync("chbase_pending", chbase_pending_);
    ar.sync("chbase_delay", chbase_delay_);
    ar.sync("ir", ir_);
    ar.sync("ir_prev", ir_prev_);
    ar.sync("dl_next", dl_next_);
    ar.sync("dlist_latch", dlist_latch_);
    ar.sync("row_counter", row_counter_);
    ar.sync("row_count", row_count_);
    ar.sync("row_stop_vscroll", row_stop_vscroll_);
    ar.sync("latched_vscroll", latched_vscroll_);
    ar.sync("latched_vscroll2", latched_vscroll2_);
    ar.sync("dl_active", dl_active_);
    ar.sync("extra_loads", extra_loads_);
    ar.sync("dl_dma_in_time", dl_dma_in_time_);
    ar.sync("memscan", memscan_);
    ar.sync("pf_dma_enabled", pf_dma_enabled_);
    ar.sync("pf_active", pf_active_);
    ar.sync("hscroll_enabled", hscroll_enabled_);
    ar.sync("hscroll_delay", hscroll_delay_);
    ar.sync("hscroll_offset", hscroll_offset_);
    ar.sync("width", width_);
    ar.sync("pf_start", pf_start_);
    ar.sync("pf_end", pf_end_);
    ar.sync("display_start", display_start_);
    ar.sync("display_end", display_end_);
    ar.sync_array("pattern", std::span(pattern_));
    ar.sync_array("linebuf", std::span(linebuf_));
    ar.sync("fetch_index", fetch_index_);
    ar.sync("char_index", char_index_);
    ar.sync("pending_nmi", pending_nmi_);
    ar.sync("early_nmien", early_nmien_);
    ar.sync("late_nmi", late_nmi_);
    ar.sync("nmi", nmi_);
    ar.sync("rnmi", rnmi_);
    ar.sync("wsync", wsync_);
    ar.sync("wsync_countdown", wsync_countdown_);
    ar.sync("wsync_line", wsync_line_);
    ar.sync("frame_end", frame_end_);
  });
}

}  // namespace vitrine::devices
