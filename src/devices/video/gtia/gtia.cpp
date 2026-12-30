// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/gtiatables.cpp (the priority logic's equations) and
//   src/Altirra/source/gtia.cpp, gtiarenderer.cpp (register timing, the player shifters, the GTIA modes),
//   GPL-2.0-or-later, Copyright (C) 2008-2010 Avery Lee

#include "devices/video/gtia/gtia.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The colour table's entries (Altirra's order).
enum : std::uint8_t {
  kCP0 = 0, kCP1, kCP2, kCP3, kCPF0, kCPF1, kCPF2, kCPF3, kCBAK, kCBlack,
  kCP0P1, kCP2P3, kCPF0P0, kCPF0P1, kCPF0P0P1, kCPF1P0, kCPF1P1, kCPF1P0P1, kCPF2P2, kCPF2P3, kCPF2P2P3, kCPF3P2, kCPF3P3,
  kCPF3P2P3
};

constexpr std::uint8_t P0 = 0x10, P1 = 0x20, P2 = 0x40, P3 = 0x80;

// The priority logic (Altirra's reading of the GTIA's equations): for each PRIOR setting (bits 0-3, and bit 5
// as 16) and each set of active inputs (PF0-PF2 one-hot in bits 0-2, PF3 bit 3, P0-P3 bits 4-7), the colour
// table entry shown.
struct PriorityTables {
  std::array<std::array<std::uint8_t, 256>, 32> t{};
  PriorityTables() {
    for (int prior = 0; prior < 32; ++prior) {
      const bool multi = (prior & 16) != 0;
      const bool pri0 = (prior & 1) != 0, pri1 = (prior & 2) != 0, pri2 = (prior & 4) != 0, pri3 = (prior & 8) != 0;
      const bool pri01 = pri0 || pri1, pri12 = pri1 || pri2, pri23 = pri2 || pri3, pri03 = pri0 || pri3;
      for (int i = 0; i < 256; ++i) {
        static constexpr std::uint8_t kPf[8] = {0, 1, 2, 2, 4, 4, 4, 4};
        const std::uint8_t v = kPf[i & 7];
        const bool pf0 = (v & 1) != 0, pf1 = (v & 2) != 0, pf2 = (v & 4) != 0, pf3 = (i & 8) != 0;
        const bool p0 = (i & 16) != 0, p1 = (i & 32) != 0, p2 = (i & 64) != 0, p3 = (i & 128) != 0;
        const bool p01 = p0 || p1, p23 = p2 || p3, pf01 = pf0 || pf1, pf23 = pf2 || pf3;
        const bool sp0 = p0 && !(pf01 && pri23) && !(pri2 && pf23);
        const bool sp1 = p1 && !(pf01 && pri23) && !(pri2 && pf23) && (!p0 || multi);
        const bool sp2 = p2 && !p01 && !(pf23 && pri12) && !(pf01 && !pri0);
        const bool sp3 = p3 && !p01 && !(pf23 && pri12) && !(pf01 && !pri0) && (!p2 || multi);
        const bool sf3 = pf3 && !(p23 && pri03) && !(p01 && !pri2);
        const bool sf2 = pf2 && !(p23 && pri03) && !(p01 && !pri2) && !sf3;
        const bool sf1 = pf1 && !(p23 && pri0) && !(p01 && pri01) && !sf3;
        const bool sf0 = pf0 && !(p23 && pri0) && !(p01 && pri01) && !sf3;
        const bool sb = !p01 && !p23 && !pf01 && !pf23;
        int out = (sf0 ? 0x001 : 0) | (sf1 ? 0x002 : 0) | (sf2 ? 0x004 : 0) | (sf3 ? 0x008 : 0) | (sp0 ? 0x010 : 0) |
                  (sp1 ? 0x020 : 0) | (sp2 ? 0x040 : 0) | (sp3 ? 0x080 : 0) | (sb ? 0x100 : 0);
        std::uint8_t c = kCBlack;
        switch (out) {
          case 0x001: c = kCPF0; break;
          case 0x002: c = kCPF1; break;
          case 0x004: c = kCPF2; break;
          case 0x008: c = kCPF3; break;
          case 0x010: c = kCP0; break;
          case 0x011: c = kCPF0P0; break;
          case 0x012: c = kCPF1P0; break;
          case 0x020: c = kCP1; break;
          case 0x021: c = kCPF0P1; break;
          case 0x022: c = kCPF1P1; break;
          case 0x030: c = kCP0P1; break;
          case 0x031: c = kCPF0P0P1; break;
          case 0x032: c = kCPF1P0P1; break;
          case 0x040: c = kCP2; break;
          case 0x044: c = kCPF2P2; break;
          case 0x048: c = kCPF3P2; break;
          case 0x080: c = kCP3; break;
          case 0x084: c = kCPF2P3; break;
          case 0x088: c = kCPF3P3; break;
          case 0x0C0: c = kCP2P3; break;
          case 0x0C4: c = kCPF2P2P3; break;
          case 0x0C8: c = kCPF3P2P3; break;
          case 0x100: c = kCBAK; break;
          default: c = kCBlack; break;
        }
        t[static_cast<std::size_t>(prior)][static_cast<std::size_t>(i)] = c;
      }
    }
  }
};

const PriorityTables& priorities() {
  static const PriorityTables t;
  return t;
}

// The player shifters' size state machine (Altirra's): the next state from each, and a shift when it is 0.
constexpr std::uint8_t kTransitions[4][4] = {{0, 0, 0, 0}, {1, 0, 1, 0}, {0, 2, 2, 0}, {1, 2, 3, 0}};

// GTIA mode 10's colour for each pair of high-resolution bits: P0-P3, PF0-PF3, BAK (8-11), PF0-PF3.
constexpr std::uint8_t kMode10[16] = {P0, P1, P2, P3, 1, 2, 4, 8, 0, 0, 0, 0, 1, 2, 4, 8};
// ... and the playfield bits it raises for collisions (the player colours raise none).
constexpr std::uint8_t kMode10Pf[16] = {0, 0, 0, 0, 1, 2, 4, 8, 0, 0, 0, 0, 1, 2, 4, 8};
// A low-resolution playfield as two high-resolution bits, for the GTIA modes: BAK and PF0 0, PF1 1, PF2 2, PF3 3.
constexpr std::uint8_t kTo320[16] = {0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3};

}  // namespace

void Gtia::reset() {
  regs_.fill(0);
  colors_.fill(0);
  prior_ = 0;
  vdelay_ = gractl_ = 0;
  console_out_ = 0;
  trig_latched_ = trig_;
  sprites_ = {};
  p_pf_.fill(0);
  p_pl_.fill(0);
  m_pf_.fill(0);
  m_pl_.fill(0);
  merge_.fill(0);
  an_.fill(0);
  rendered_ = -2;
  queued_ = 0;
  frame_.assign(static_cast<std::size_t>(kWidth * kLines), 0);
}

void Gtia::queue(int pos, std::uint8_t reg, std::uint8_t value) {
  if (queued_ == static_cast<int>(queue_.size())) {
    // (never in practice: a line has 114 cycles and at most one write each, most applied as they come)
    render_to(std::min(queue_[0].pos + 1, 228));
    if (queued_ == static_cast<int>(queue_.size())) {
      apply(queue_[0].reg, queue_[0].value);
      std::copy(queue_.begin() + 1, queue_.begin() + queued_, queue_.begin());
      --queued_;
    }
  }
  int i = queued_;
  while (i > 0 && queue_[static_cast<std::size_t>(i - 1)].pos > pos) {
    queue_[static_cast<std::size_t>(i)] = queue_[static_cast<std::size_t>(i - 1)];
    --i;
  }
  queue_[static_cast<std::size_t>(i)] = {static_cast<std::int16_t>(pos), reg, value};
  ++queued_;
}

void Gtia::set_color(int index, std::uint8_t value) {
  colors_[static_cast<std::size_t>(index)] = static_cast<std::uint8_t>(value & 0xFE);
  update_combined();
}

void Gtia::update_combined() {
  auto& c = colors_;
  c[kCBlack] = 0;
  c[kCP0P1] = static_cast<std::uint8_t>(c[kCP0] | c[kCP1]);
  c[kCP2P3] = static_cast<std::uint8_t>(c[kCP2] | c[kCP3]);
  c[kCPF0P0] = static_cast<std::uint8_t>(c[kCPF0] | c[kCP0]);
  c[kCPF0P1] = static_cast<std::uint8_t>(c[kCPF0] | c[kCP1]);
  c[kCPF0P0P1] = static_cast<std::uint8_t>(c[kCPF0] | c[kCP0P1]);
  c[kCPF1P0] = static_cast<std::uint8_t>(c[kCPF1] | c[kCP0]);
  c[kCPF1P1] = static_cast<std::uint8_t>(c[kCPF1] | c[kCP1]);
  c[kCPF1P0P1] = static_cast<std::uint8_t>(c[kCPF1] | c[kCP0P1]);
  c[kCPF2P2] = static_cast<std::uint8_t>(c[kCPF2] | c[kCP2]);
  c[kCPF2P3] = static_cast<std::uint8_t>(c[kCPF2] | c[kCP3]);
  c[kCPF2P2P3] = static_cast<std::uint8_t>(c[kCPF2] | c[kCP2P3]);
  c[kCPF3P2] = static_cast<std::uint8_t>(c[kCPF3] | c[kCP2]);
  c[kCPF3P3] = static_cast<std::uint8_t>(c[kCPF3] | c[kCP3]);
  c[kCPF3P2P3] = static_cast<std::uint8_t>(c[kCPF3] | c[kCP2P3]);
}

void Gtia::apply(std::uint8_t reg, std::uint8_t value) {
  switch (reg) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
      sprites_[reg].pos = value;
      break;
    case 0x08: case 0x09: case 0x0A: case 0x0B:
      sprites_[reg & 3].size = static_cast<std::uint8_t>(value & 3);
      break;
    case 0x0C:
      for (std::size_t i = 0; i < 4; ++i) {
        sprites_[4 + i].size = static_cast<std::uint8_t>((value >> (2 * i)) & 3);
      }
      break;
    case 0x0D: case 0x0E: case 0x0F: case 0x10:
      sprites_[static_cast<std::size_t>(reg - 0x0D)].latch = value;
      break;
    case 0x11:
      for (std::size_t i = 0; i < 4; ++i) {
        sprites_[4 + i].latch = static_cast<std::uint8_t>((value << (6 - 2 * i)) & 0xC0);
      }
      break;
    case 0x12: case 0x13: case 0x14: case 0x15: set_color(kCP0 + (reg - 0x12), value); break;
    case 0x16: case 0x17: case 0x18: case 0x19: set_color(kCPF0 + (reg - 0x16), value); break;
    case 0x1A: set_color(kCBAK, value); break;
    case 0x1B: prior_ = ctia_ ? static_cast<std::uint8_t>(value & 0x3F) : value; break;
    case 0x1E:
      p_pf_.fill(0);
      p_pl_.fill(0);
      m_pf_.fill(0);
      m_pl_.fill(0);
      break;
    default:
      if (reg >= 0x40 && reg < 0x44) {  // missile DMA for missile (reg - 0x40), VDELAY applied as it queued
        const std::size_t i = reg - 0x40u;
        sprites_[4 + i].latch = static_cast<std::uint8_t>((value << (6 - 2 * i)) & 0xC0);
      }
      break;
  }
}

std::uint8_t Gtia::peek(int reg) const {
  reg &= 0x1F;
  switch (reg) {
    case 0x00: case 0x01: case 0x02: case 0x03: return static_cast<std::uint8_t>(m_pf_[static_cast<std::size_t>(reg)] & 15);
    case 0x04: case 0x05: case 0x06: case 0x07: return static_cast<std::uint8_t>(p_pf_[static_cast<std::size_t>(reg - 4)] & 15);
    case 0x08: case 0x09: case 0x0A: case 0x0B: return static_cast<std::uint8_t>(m_pl_[static_cast<std::size_t>(reg - 8)] & 15);
    case 0x0C: case 0x0D: case 0x0E: case 0x0F: return static_cast<std::uint8_t>(p_pl_[static_cast<std::size_t>(reg - 12)] & 15);
    case 0x10: case 0x11: case 0x12: case 0x13: {
      const auto i = static_cast<std::size_t>(reg - 0x10);
      return (gractl_ & 4) != 0 ? trig_latched_[i] : trig_[i];
    }
    case 0x14: return pal_ ? 0x01 : 0x0F;
    case 0x1F: return static_cast<std::uint8_t>(~console_out_ & console_in_ & 0x0F);
    default: return 0x0F;
  }
}

std::uint8_t Gtia::read(int reg, int x) {
  if ((reg & 0x1F) < 0x10) {
    render_to(std::min(2 * x + 2, 228));  // (the collisions as far as the beam)
  }
  return peek(reg);
}

void Gtia::write(int reg, std::uint8_t value, int x) {
  reg &= 0x1F;
  regs_[static_cast<std::size_t>(reg)] = value;
  const int xpos = 2 * x;
  switch (reg) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
      queue(xpos + 5, static_cast<std::uint8_t>(reg), value);
      break;
    case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
    case 0x0D: case 0x0E: case 0x0F: case 0x10: case 0x11:
    case 0x1E:
      queue(xpos + 3, static_cast<std::uint8_t>(reg), value);
      break;
    case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A:
      queue(xpos + 1, static_cast<std::uint8_t>(reg), value);
      break;
    case 0x1B:
      queue(xpos + 1, static_cast<std::uint8_t>(reg), value);
      break;
    case 0x1C: vdelay_ = value; break;
    case 0x1D:
      if ((~gractl_ & value & 4) != 0) {
        trig_latched_ = trig_;
      }
      gractl_ = value;
      break;
    case 0x1F: console_out_ = static_cast<std::uint8_t>(value & 0x0F); break;
    default: break;
  }
}

void Gtia::player_dma(int index, std::uint8_t value, int x, int y) {
  if ((gractl_ & 2) == 0) {
    return;
  }
  if ((y & 1) != 0 || (vdelay_ & (0x10 << index)) == 0) {
    queue(2 * x + 3, static_cast<std::uint8_t>(0x0D + index), value);
  }
}

void Gtia::missile_dma(std::uint8_t value, int x, int y) {
  if ((gractl_ & 1) == 0) {
    return;
  }
  // VDELAY: a delayed missile takes its DMA on odd lines only
  const std::uint8_t mask = (y & 1) != 0 ? 0x0F : static_cast<std::uint8_t>(~vdelay_ & 0x0F);
  for (int i = 0; i < 4; ++i) {
    if ((mask & (1 << i)) != 0) {
      queue(2 * x + 3, static_cast<std::uint8_t>(0x40 + i), value);
    }
  }
}

void Gtia::begin_line(int y, bool hires, bool vblank) {
  y_ = y;
  hires_ = hires;
  vblank_ = vblank;
  rendered_ = -2;
  std::fill(merge_.begin(), merge_.end(), std::uint8_t{0});
  std::fill(an_.begin(), an_.end(), std::uint8_t{0});
}

void Gtia::end_line() {
  render_to(228);
  // what is queued beyond the line's end takes effect early in the next
  for (int i = 0; i < queued_; ++i) {
    queue_[static_cast<std::size_t>(i)].pos = static_cast<std::int16_t>(queue_[static_cast<std::size_t>(i)].pos - 228);
  }
}

void Gtia::render_to(int cc) {
  while (rendered_ < cc) {
    const int x = rendered_;
    while (queued_ > 0 && queue_[0].pos <= x) {
      apply(queue_[0].reg, queue_[0].value);
      std::copy(queue_.begin() + 1, queue_.begin() + queued_, queue_.begin());
      --queued_;
    }
    if (x >= 0) {
      pixel(x);
    }
    ++rendered_;
  }
}

void Gtia::pixel(int cc) {
  // the shifters: each triggers at its position, and shifts out its top bit
  std::uint8_t pm = 0, missiles = 0;
  for (std::size_t i = 0; i < 8; ++i) {
    Sprite& s = sprites_[i];
    if (s.pos == cc) {
      if (s.state != 0) {
        s.state = 0;
        s.shift = static_cast<std::uint8_t>(s.shift << 1);
      }
      s.shift |= s.latch;
    }
    if (s.shift == 0) {
      continue;
    }
    if ((s.shift & 0x80) != 0) {
      if (i < 4) {
        pm |= static_cast<std::uint8_t>(0x10 << i);
      } else {
        missiles |= static_cast<std::uint8_t>(1 << (i - 4));
      }
    }
    s.state = kTransitions[s.size][s.state];
    if (s.state == 0) {
      s.shift = static_cast<std::uint8_t>(s.shift << 1);
    }
  }
  if (vblank_ || cc < kFirstVisible || cc >= kLastVisible) {
    return;
  }

  const std::uint8_t mode = ctia_ ? 0 : static_cast<std::uint8_t>(prior_ & 0xC0);
  const std::uint8_t pf = merge_[static_cast<std::size_t>(cc)];
  // the two high-resolution bits behind this colour clock, and the four of a GTIA mode's pixel
  const auto anbits = [&](int at) -> std::uint8_t {
    const auto a = static_cast<std::size_t>(at);
    return hires_ ? an_[a] : kTo320[merge_[a] & 15];
  };
  std::uint8_t pfbits = 0;  // the playfield as the priority logic and the collisions see it
  std::uint8_t pfcoll = 0;
  std::uint8_t nibble = 0;
  if (mode == 0) {
    pfbits = pf;
    pfcoll = hires_ ? (an_[static_cast<std::size_t>(cc)] != 0 ? kPF2 : 0) : pf;
  } else if (mode == 0x80) {
    const int a = (cc - 1) & ~1;
    nibble = static_cast<std::uint8_t>(anbits(a) * 4 + anbits(a + 1));
    const bool open = merge_[static_cast<std::size_t>(a + 1)] != 0;
    pfbits = open ? kMode10[nibble] : static_cast<std::uint8_t>(kMode10[nibble] & 0xF0);
    pfcoll = open ? kMode10Pf[nibble] : 0;
  } else {
    const int a = cc & ~1;
    nibble = static_cast<std::uint8_t>(anbits(a) * 4 + anbits(a + 1));
  }

  // collisions (before a fifth player turns the missiles into PF3)
  for (std::size_t i = 0; i < 4; ++i) {
    if ((pm & (0x10 << i)) != 0) {
      p_pf_[i] |= pfcoll;
      p_pl_[i] |= static_cast<std::uint8_t>((pm >> 4) & ~(1 << i));
    }
    if ((missiles & (1 << i)) != 0) {
      m_pf_[i] |= pfcoll;
      m_pl_[i] |= static_cast<std::uint8_t>(pm >> 4);
    }
  }
  std::uint8_t sprites = pm;
  if (missiles != 0) {
    if ((prior_ & 0x10) != 0) {
      pfbits |= kPF3;  // the fifth player
    } else {
      sprites |= static_cast<std::uint8_t>(missiles << 4);
    }
  }
  const auto& table = priorities().t[static_cast<std::size_t>((prior_ & 15) | ((prior_ & 32) != 0 ? 16 : 0))];
  std::uint8_t* out = frame_.data() + static_cast<std::ptrdiff_t>(y_ - kFirstLine) * kWidth + (cc - kFirstVisible) * 2;
  std::uint8_t c0, c1;
  if (mode == 0x80) {
    // mode 10 (9 colours): the playfield's colour comes from the pair's bits, the players over it
    c0 = c1 = colors_[table[static_cast<std::size_t>(pfbits | sprites)]];
  } else if (mode == 0x40) {
    // mode 9 (16 luminances of COLBK's hue): the playfield is off; its luminance ORs in where no player is
    std::uint8_t c = colors_[table[static_cast<std::size_t>((pfbits & kPF3) | sprites)]];
    if ((sprites & 0xF0) == 0) {
      c = static_cast<std::uint8_t>(c | nibble);
    }
    c0 = c1 = c;
  } else if (mode == 0xC0) {
    // mode 11 (16 hues at COLBK's luminance); hue 0 is black's luminance
    std::uint8_t c = colors_[table[static_cast<std::size_t>((pfbits & kPF3) | sprites)]];
    if ((sprites & 0xF0) == 0) {
      const auto chroma = static_cast<std::uint8_t>(nibble << 4);
      c = static_cast<std::uint8_t>(c | chroma);
      if (chroma == 0) {
        c = static_cast<std::uint8_t>(c & 0xF0);
      }
    }
    c0 = c1 = c;
  } else {
    const std::uint8_t c = colors_[table[static_cast<std::size_t>(pfbits | sprites)]];
    c0 = c1 = c;
    if (hires_) {
      const std::uint8_t bits = an_[static_cast<std::size_t>(cc)];
      const auto lum = static_cast<std::uint8_t>(colors_[kCPF1] & 0x0F);
      if ((bits & 2) != 0) {
        c0 = static_cast<std::uint8_t>((c & 0xF0) | lum);
      }
      if ((bits & 1) != 0) {
        c1 = static_cast<std::uint8_t>((c & 0xF0) | lum);
      }
    }
  }
  out[0] = c0;
  out[1] = c1;
}

void Gtia::sync_state(emu::StateArchive& ar) {
  ar.section("Gtia", 1, [&] {
    ar.sync_array("regs", std::span(regs_));
    ar.sync_array("colors", std::span(colors_));
    ar.sync("prior", prior_);
    ar.sync("vdelay", vdelay_);
    ar.sync("gractl", gractl_);
    ar.sync("console_out", console_out_);
    ar.sync("console_in", console_in_);
    ar.sync_array("trig", std::span(trig_));
    ar.sync_array("trig_latched", std::span(trig_latched_));
    for (auto& s : sprites_) {
      ar.sync("shift", s.shift);
      ar.sync("state", s.state);
      ar.sync("size", s.size);
      ar.sync("latch", s.latch);
      ar.sync("pos", s.pos);
    }
    ar.sync_array("p_pf", std::span(p_pf_));
    ar.sync_array("p_pl", std::span(p_pl_));
    ar.sync_array("m_pf", std::span(m_pf_));
    ar.sync_array("m_pl", std::span(m_pl_));
    ar.sync_array("merge", std::span(merge_));
    ar.sync_array("an", std::span(an_));
    ar.sync("y", y_);
    ar.sync("hires", hires_);
    ar.sync("vblank", vblank_);
    ar.sync("rendered", rendered_);
    ar.sync("queued", queued_);
    for (auto& q : queue_) {
      ar.sync("pos", q.pos);
      ar.sync("reg", q.reg);
      ar.sync("value", q.value);
    }
  });
}

}  // namespace vitrine::devices
