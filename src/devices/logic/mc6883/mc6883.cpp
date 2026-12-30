// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a
//               src/mc6883.c (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later). Research into how SAM
// VDG mode transitions affect addressing, and their glitches, by Stewart Orchard (the SAMx4 reproduction).
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/logic/mc6883/mc6883.h"

namespace vitrine::devices {

namespace {

// The address multiplexer (the data sheet's figure 6), by M: 4K, 16K, 64K, 64K (static).
constexpr std::array<std::uint16_t, 4> kRowMasks = {0x7F, 0x7F, 0xFF, 0xFF};
constexpr std::array<std::uint8_t, 4> kColShifts = {6, 7, 8, 8};
constexpr std::array<std::uint16_t, 4> kColMasks = {0x3F, 0x7F, 0xFF, 0xFF};
constexpr std::array<std::uint16_t, 4> kRas1Bits = {0x1000, 0x4000, 0, 0};

// The VDG's X and Y dividers for each V, and which bits HS# clears.
enum { DIV1 = 0, DIV2, DIV3, DIV12 };
enum { CLRN = 0, CLR3, CLR4 };
constexpr std::array<int, 8> kYDivs = {DIV12, DIV1, DIV3, DIV1, DIV2, DIV1, DIV1, DIV1};
constexpr std::array<int, 8> kXDivs = {DIV1, DIV3, DIV1, DIV2, DIV1, DIV1, DIV1, DIV1};
constexpr std::array<int, 8> kHClrs = {CLR4, CLR3, CLR4, CLR3, CLR4, CLR3, CLR4, CLRN};

struct VInit {
  int input_from;
  std::uint16_t val_mod, out_mask;
};
// B15_5, YDIV4, YDIV3, YDIV2, B4, XDIV3, XDIV2, B3_0, Ground
constexpr std::array<VInit, 9> kVInit = {{{4, 2048, 0},
                                          {2, 4, 2},
                                          {4, 3, 2},
                                          {4, 2, 1},
                                          {7, 2, 1},
                                          {7, 3, 2},
                                          {7, 2, 1},
                                          {-1, 16, 8},
                                          {-1, 0, 0}}};

constexpr std::array<std::uint8_t, 8> kIoS = {4, 5, 6, 7, 7, 7, 7, 2};
constexpr std::array<std::uint8_t, 8> kDataS = {7, 7, 7, 7, 1, 2, 3, 3};

} // namespace

Mc6883::Mc6883() {
  for (int i = 0; i < kCounters; ++i) {
    vc_[static_cast<std::size_t>(i)].input_from = kVInit[static_cast<std::size_t>(i)].input_from;
    vc_[static_cast<std::size_t>(i)].val_mod = kVInit[static_cast<std::size_t>(i)].val_mod;
    vc_[static_cast<std::size_t>(i)].out_mask = kVInit[static_cast<std::size_t>(i)].out_mask;
  }
  // the dividers' sources for V = 0 (Y / 12, X / 1)
  vc_[B15_5].input_from = YDIV4;
  vc_[B4].input_from = B3_0;
  Vprev_ = 0;
  update_from_register();
  reset();
}

void Mc6883::reset() {
  set_register(0);
  vdg_fsync(true);
  running_fast_ = false;
  extend_slow_cycle_ = false;
}

int Mc6883::mem_cycle(bool rnw, std::uint16_t a) {
  const bool is_ffxx = (a >> 8) == 0xFF;
  const unsigned io = (a >> 5) & 7;
  const bool is_io0 = is_ffxx && io == 0;   // &FF0x, &FF1x
  const bool is_io1 = is_ffxx && io == 1;   // &FF2x, &FF3x
  const bool is_io2 = is_ffxx && io == 2;   // &FF4x, &FF5x
  const bool is_sam_reg = is_ffxx && io == 6;  // &FFCx, &FFDx
  const bool is_irq_vec = is_ffxx && io == 7;  // &FFEx, &FFFx
  const bool is_8xxx = ((a >> 13) & 7) == 4;
  const bool is_axxx = ((a >> 13) & 7) == 5;
  const bool is_cxxx = ((a >> 14) & 3) == 3 && !is_ffxx;
  const bool is_upper_32k = is_8xxx || is_axxx || is_cxxx;
  const bool is_ram = (a & 0x8000) == 0 || (TY_ && !is_ffxx);

  if (is_io0) S = 4;
  else if (is_io1) S = 5;
  else if (is_io2) S = 6;
  else if (is_irq_vec) S = 2;
  else if (is_ffxx) S = 7;
  else if (is_upper_32k && TY_ && rnw) S = 0;
  else if (is_8xxx) S = 1;
  else if (is_axxx) S = 2;
  else if (is_cxxx) S = 3;
  else if (rnw) S = 0;
  else S = 7;

  nWE = is_ram ? rnw : true;
  RAS0 = RAS1 = false;
  const bool fast_cycle = (R_ & 2) != 0 || (R_ == 1 && !(is_ram || is_io0));

  bool want_update = false;
  if (is_sam_reg && !rnw) {
    const unsigned bit = a & 1;
    switch ((a >> 1) & 0xF) {
    case 0x0: V_ = (V_ & ~1u) | bit; break;
    case 0x1: V_ = (V_ & ~2u) | (bit << 1); break;
    case 0x2: V_ = (V_ & ~4u) | (bit << 2); break;
    case 0x3: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 9)) | (bit << 9)); break;
    case 0x4: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 10)) | (bit << 10)); break;
    case 0x5: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 11)) | (bit << 11)); break;
    case 0x6: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 12)) | (bit << 12)); break;
    case 0x7: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 13)) | (bit << 13)); break;
    case 0x8: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 14)) | (bit << 14)); break;
    case 0x9: F_ = static_cast<std::uint16_t>((F_ & ~(1u << 15)) | (bit << 15)); break;
    case 0xA: P_ = bit != 0; break;
    case 0xB: R_ = (R_ & ~1u) | bit; break;
    case 0xC: R_ = (R_ & ~2u) | (bit << 1); break;
    case 0xD: M_ = (M_ & ~1u) | bit; break;
    case 0xE: M_ = (M_ & ~2u) | (bit << 1); break;
    default: TY_ = bit != 0; break;
    }
    want_update = true;
  }

  if (is_ram) {
    RAS1 = ram_ras1_ != 0 && (a & ram_ras1_bit_) != 0;
    RAS0 = (a & ram_ras1_bit_) == 0;
    Zrow = translate_row(a);
    Zcol = translate_col(a) | ram_page_bit_;
  }

  int ticks;
  if (!running_fast_) {
    if (!fast_cycle) {
      ticks = 16;  // slow
    } else {
      ticks = 15;  // slow to fast
      running_fast_ = true;
    }
  } else if (!fast_cycle) {
    // fast to slow: still interleaved, or re-interleaving
    if (!extend_slow_cycle_) {
      ticks = 17;
    } else {
      ticks = 25;
      extend_slow_cycle_ = false;
    }
    running_fast_ = false;
  } else {
    ticks = 8;  // fast, which may come out of step with the VDG's
    extend_slow_cycle_ = !extend_slow_cycle_;
  }

  if (want_update) {
    update_from_register();
  }
  return ticks;
}

unsigned Mc6883::decode(bool rnw, std::uint16_t a) const {
  if ((a >> 8) == 0xFF) {
    return kIoS[(a >> 5) & 7];
  }
  if ((a & 0x8000) != 0 && !TY_) {
    return kDataS[a >> 13];
  }
  return rnw ? 0 : kDataS[a >> 13];
}

bool Mc6883::ram_address(std::uint16_t a, unsigned& row, unsigned& col, bool& ras1) const {
  const bool is_ffxx = (a >> 8) == 0xFF;
  const bool is_ram = (a & 0x8000) == 0 || (TY_ && !is_ffxx);
  if (!is_ram) {
    return false;
  }
  ras1 = ram_ras1_ != 0 && (a & ram_ras1_bit_) != 0;
  row = translate_row(a);
  col = translate_col(a) | ram_page_bit_;
  return true;
}

void Mc6883::vcounter_update(int i) {
  auto& c = vc_[static_cast<std::size_t>(i)];
  const bool new_input = vc_[static_cast<std::size_t>(c.input_from)].output;
  if (new_input != c.input) {
    c.input = new_input;
    if (!new_input) {
      vcounter_set(i, (c.value + 1) % c.val_mod);
    }
  }
}

void Mc6883::vcounter_set(int i, int val) {
  auto& c = vc_[static_cast<std::size_t>(i)];
  c.value = static_cast<std::uint16_t>(val);
  c.output = (val & c.out_mask) != 0;
  // never need to check Ground or B3_0
  for (int j = 0; j < kCounters - 2; ++j) {
    if (vc_[static_cast<std::size_t>(j)].input_from == i) {
      vcounter_update(j);
    }
  }
}

void Mc6883::vcounter_reset(int i) {
  auto& c = vc_[static_cast<std::size_t>(i)];
  c.input = false;
  c.value = 0;
  c.output = false;
}

void Mc6883::vdg_hsync(bool level) {
  if (level) {
    return;
  }
  switch (clr_mode_) {
  case CLR4:  // clear bits 4..1
    vc_[B3_0].value = 0;
    vc_[B3_0].output = false;
    vc_[XDIV3].input = false;
    vc_[XDIV2].input = false;
    vc_[B4].input = false;
    vc_[B4].value = 0;
    vc_[B4].output = false;
    vcounter_update(YDIV2);
    vcounter_update(YDIV3);
    vcounter_update(YDIV4);
    vcounter_update(B15_5);
    break;
  case CLR3:  // clear bits 3..1
    vc_[B3_0].value = 0;
    vc_[B3_0].output = false;
    vcounter_update(XDIV2);
    vcounter_update(XDIV3);
    vcounter_update(B4);
    break;
  default: break;
  }
}

void Mc6883::vdg_fsync(bool level) {
  if (!level) {
    return;
  }
  for (int i : {B3_0, XDIV2, XDIV3, B4, YDIV2, YDIV3, YDIV4, B15_5}) {
    vcounter_reset(i);
  }
  vc_[B15_5].value = static_cast<std::uint16_t>(F_ >> 5);
}

int Mc6883::vdg_bytes(int nbytes) {
  // In fast mode there's no time to latch video RAM: the VDG sees whatever the CPU addressed.
  const unsigned b3_0 = vc_[B3_0].value;
  const unsigned v = (static_cast<unsigned>(vc_[B15_5].value) << 5) | (static_cast<unsigned>(vc_[B4].value) << 4) | b3_0;
  if (mpu_rate_fast_) {
    Vrow = Zrow;
    Vcol = Zcol;
  } else {
    Vrow = translate_row(v);
    Vcol = translate_col(v);
  }
  if (b3_0 + static_cast<unsigned>(nbytes) < 16) {
    vcounter_set(B3_0, static_cast<int>(b3_0) + nbytes);
    return nbytes;
  }
  // the 16-byte boundary: bit 3 falls into the X divider
  nbytes = static_cast<int>(16 - b3_0);
  vcounter_set(B3_0, 15);  // in case the rising edge of b3 was skipped
  vcounter_set(B3_0, 0);
  return nbytes;
}

void Mc6883::update_from_register() {
  const int old_ydiv = kYDivs[Vprev_], old_xdiv = kXDivs[Vprev_];
  const int new_ydiv = kYDivs[V_], new_xdiv = kXDivs[V_];
  clr_mode_ = kHClrs[V_];
  Vprev_ = V_;

  if (new_ydiv != old_ydiv) {
    switch (new_ydiv) {
    case DIV12:
      if (old_ydiv == DIV3) {  // glitch
        vc_[B15_5].input_from = Ground;
        vcounter_update(B15_5);
      } else if (old_ydiv == DIV2) {
        vc_[B15_5].input_from = B4;
        vcounter_update(B15_5);
      }
      vc_[B15_5].input_from = YDIV4;
      break;
    case DIV3:
      if (old_ydiv == DIV12) {
        vc_[B15_5].input_from = Ground;
        vcounter_update(B15_5);
      }
      vc_[B15_5].input_from = YDIV3;
      break;
    case DIV2:
      if (old_ydiv == DIV12) {
        vc_[B15_5].input_from = B4;
        vcounter_update(B15_5);
      }
      vc_[B15_5].input_from = YDIV2;
      break;
    default: vc_[B15_5].input_from = B4; break;
    }
    vcounter_update(YDIV2);
    vcounter_update(YDIV3);
    vcounter_update(YDIV4);
    vcounter_update(B15_5);
  }

  if (new_xdiv != old_xdiv) {
    switch (new_xdiv) {
    case DIV3:
      if (old_xdiv == DIV2) {
        vc_[B4].input_from = Ground;
        vcounter_update(B4);
      }
      vc_[B4].input_from = XDIV3;
      break;
    case DIV2:
      if (old_xdiv == DIV3) {
        vc_[B4].input_from = Ground;
        vcounter_update(B4);
      }
      vc_[B4].input_from = XDIV2;
      break;
    default: vc_[B4].input_from = B3_0; break;
    }
    vcounter_update(XDIV2);
    vcounter_update(XDIV3);
    vcounter_update(B4);
  }

  const unsigned msize = M_ & 3;
  ram_row_mask_ = kRowMasks[msize];
  ram_col_shift_ = kColShifts[msize];
  ram_col_mask_ = kColMasks[msize];
  ram_ras1_bit_ = kRas1Bits[msize];
  if (msize <= 1) {  // 4K, 16K
    ram_page_bit_ = 0;
    ram_ras1_ = 0x80;
  } else {  // 64K
    ram_page_bit_ = P_ ? 0x80 : 0;
    ram_ras1_ = 0;
  }
  mpu_rate_fast_ = (R_ & 2) != 0;
}

std::uint16_t Mc6883::register_value() const {
  unsigned v = V_ & 7;
  v |= (F_ & 0xFE00u) >> 6;
  v |= P_ ? 0x0400u : 0;
  v |= (R_ & 3) << 11;
  v |= (M_ & 3) << 13;
  v |= TY_ ? 0x8000u : 0;
  return static_cast<std::uint16_t>(v);
}

void Mc6883::set_register(std::uint16_t v) {
  V_ = v & 7u;
  F_ = static_cast<std::uint16_t>((v << 6) & 0xFE00);
  P_ = ((v >> 10) & 1) != 0;
  R_ = (v >> 11) & 3u;
  M_ = (v >> 13) & 3u;
  TY_ = ((v >> 15) & 1) != 0;
  update_from_register();
}

void Mc6883::sync_state(emu::StateArchive& ar) {
  ar.section("Mc6883", 1, [&] {
    ar.sync("S", S);
    ar.sync("zrow", Zrow);
    ar.sync("zcol", Zcol);
    ar.sync("vrow", Vrow);
    ar.sync("vcol", Vcol);
    ar.sync("nwe", nWE);
    ar.sync("ras0", RAS0);
    ar.sync("ras1", RAS1);
    ar.sync("V", V_);
    ar.sync("F", F_);
    ar.sync("P", P_);
    ar.sync("R", R_);
    ar.sync("M", M_);
    ar.sync("TY", TY_);
    ar.sync("mpu_rate_fast", mpu_rate_fast_);
    ar.sync("running_fast", running_fast_);
    ar.sync("extend_slow", extend_slow_cycle_);
    ar.sync("vprev", Vprev_);
    ar.sync("clr_mode", clr_mode_);
    for (auto& c : vc_) {
      ar.sync("value", c.value);
      ar.sync("input", c.input);
      ar.sync("output", c.output);
      ar.sync("from", c.input_from);
    }
    if (ar.is_reading()) {
      // the derived multiplexer settings (Vprev as saved, so the counters' sources aren't re-glitched)
      const unsigned keep = Vprev_;
      Vprev_ = V_;
      update_from_register();
      Vprev_ = keep;
    }
  });
}

} // namespace vitrine::devices
