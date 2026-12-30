// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// The microsequencer's data-format tables (kDataFormat, kDataFormatIndex) are from MAME
// src/devices/sound/sp0256.cpp, BSD-3-Clause, copyright-holders Joseph Zbiciak and Tim Lindner. The SPB640's
// behaviour is after the same file.

#include "devices/sound/sp0256/sp0256.h"

namespace vitrine::devices {

namespace {

constexpr int kBufferAt = 0x1800; // the SPB640, in the same space
constexpr int kRomBase = 0x1000;  // where the chip's own ROM sits in the chip's byte address space
constexpr int kPausePeriod = 64, kNoisePeriod = 64;

// The coefficient quantisation table (the SP0250 data sheet's, which the SP0256 shares).
constexpr std::array<std::int16_t, 128> kQuant = {
    0,   9,   17,  25,  33,  41,  49,  57,  65,  73,  81,  89,  97,  105, 113, 121, 129, 137, 145, 153, 161, 169,
    177, 185, 193, 201, 209, 217, 225, 233, 241, 249, 257, 265, 273, 281, 289, 297, 301, 305, 309, 313, 317, 321,
    325, 329, 333, 337, 341, 345, 349, 353, 357, 361, 365, 369, 373, 377, 381, 385, 389, 393, 397, 401, 405, 409,
    413, 417, 421, 425, 427, 429, 431, 433, 435, 437, 439, 441, 443, 445, 447, 449, 451, 453, 455, 457, 459, 461,
    463, 465, 467, 469, 471, 473, 475, 477, 479, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493,
    494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511,
};

std::int16_t coefficient(std::uint8_t x) {
  return (x & 0x80) != 0 ? kQuant[static_cast<std::size_t>((-x) & 0x7F)]
                         : static_cast<std::int16_t>(-kQuant[static_cast<std::size_t>(x)]);
}

std::uint32_t bit_reverse32(std::uint32_t v) {
  v = ((v & 0xFFFF0000u) >> 16) | ((v & 0x0000FFFFu) << 16);
  v = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8);
  v = ((v & 0xF0F0F0F0u) >> 4) | ((v & 0x0F0F0F0Fu) << 4);
  v = ((v & 0xCCCCCCCCu) >> 2) | ((v & 0x33333333u) << 2);
  v = ((v & 0xAAAAAAAAu) >> 1) | ((v & 0x55555555u) << 1);
  return v;
}

// How each instruction's bit fields load the filter registers (MAME). Each entry: bits 0-3 field length,
// 4-7 left shift, 8-11 parameter, 12 delta update, 13 field replace, 14 clear B5/F5, 15 clear all.
constexpr std::array<std::uint16_t, 177> kDataFormat = {
    0x8000, 0x8008, 0x0108, 0x0208, 0x0308, 0x0408, 0x0508, 0x0608, 0x0708, 0x0808, 0x0908, 0x0A08, 0x0B08,  // 0-12
    0x0C08, 0x0D08, 0x0E08, 0x0F08, 0x8026, 0x0108, 0x0834, 0x0926, 0x0A17, 0x0B26, 0x0C08, 0x0D08, 0x8026,  // 13-25
    0x0108, 0x0816, 0x0917, 0x0A08, 0x0B08, 0x0C08, 0x0D08, 0x4000, 0x0026, 0x2926, 0x2B26, 0x2D08, 0x4000,  // 26-38
    0x0026, 0x2917, 0x2B08, 0x2D08, 0x0000, 0x0000, 0x1024, 0x1105, 0x1243, 0x1333, 0x1443, 0x1533, 0x1643,  // 39-51
    0x1733, 0x1833, 0x1924, 0x1A14, 0x1B24, 0x1C05, 0x1D05, 0x1024, 0x1105, 0x1214, 0x1324, 0x1414, 0x1524,  // 52-64
    0x1614, 0x1724, 0x1814, 0x1915, 0x1A05, 0x1B05, 0x1C05, 0x1D05, 0x4000, 0x0026, 0x2335, 0x2535, 0x2735,  // 65-77
    0x4000, 0x0026, 0x2326, 0x2526, 0x2726, 0x8026, 0x0108, 0x0243, 0x0335, 0x0443, 0x0535, 0x0643, 0x0735,  // 78-90
    0x0834, 0x0926, 0x0A17, 0x0B26, 0x0E05, 0x0F05, 0x8026, 0x0108, 0x0216, 0x0326, 0x0416, 0x0526, 0x0616,  // 91-103
    0x0726, 0x0816, 0x0917, 0x0A08, 0x0B08, 0x0E05, 0x0F05, 0x1024, 0x1105, 0x1833, 0x1924, 0x1A14, 0x1B24,  // 104-116
    0x1C05, 0x1D05, 0x1024, 0x1105, 0x1814, 0x1915, 0x1A05, 0x1B05, 0x1C05, 0x1D05, 0x0026, 0x0108, 0x8026,  // 117-129
    0x0108, 0x0243, 0x0335, 0x0443, 0x0535, 0x0643, 0x0735, 0x0834, 0x0926, 0x0A17, 0x0B26, 0x0C08, 0x0D08,  // 130-142
    0x0E05, 0x0F05, 0x8026, 0x0108, 0x0216, 0x0326, 0x0416, 0x0526, 0x0616, 0x0726, 0x0816, 0x0917, 0x0A08,  // 143-155
    0x0B08, 0x0C08, 0x0D08, 0x0E05, 0x0F05, 0x4000, 0x0026, 0x0108, 0x2335, 0x2535, 0x2735, 0x0E05, 0x0F05,  // 156-168
    0x4000, 0x0026, 0x0108, 0x2326, 0x2526, 0x2726, 0x0E05, 0x0F05,                                          // 169-176
};

// The first and last kDataFormat entries for each opcode and mode (MAME): rows are opcodes in MAME's
// bit-reversed listing order; within a row, pairs for modes 0-3.
constexpr std::array<std::int16_t, 128> kDataFormatIndex = {
    -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,   // 0000
    -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,   // 1000
    17,  22,  17,  24,  25,  30,  25,  32,   // 0100
    83,  94,  129, 142, 97,  108, 145, 158,  // 1100
    83,  96,  129, 144, 97,  110, 145, 160,  // 0010
    73,  77,  74,  77,  78,  82,  79,  82,   // 1010
    33,  36,  34,  37,  38,  41,  39,  42,   // 0110
    127, 128, 127, 128, 127, 128, 127, 128,  // 1110
    1,   14,  1,   16,  1,   14,  1,   16,   // 0001
    45,  56,  45,  58,  59,  70,  59,  72,   // 1001
    161, 166, 162, 166, 169, 174, 170, 174,  // 0101
    111, 116, 111, 118, 119, 124, 119, 126,  // 1101
    161, 168, 162, 168, 169, 176, 170, 176,  // 0011
    -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,   // 1011
    -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,   // 0111
    0,   0,   0,   0,   0,   0,   0,   0,    // 1111
};

} // namespace

void Sp0256::reset() {
  r_ = {};
  b_coef_ = {};
  f_coef_ = {};
  z0_ = {};
  z1_ = {};
  rpt_ = -1;
  cnt_ = per_ = amp_ = 0;
  rng_ = 1;
  interp_ = false;
  halted_ = true;
  lrq_ready_ = true;
  ald_ = 0;
  pc_ = 0;
  stack_ = 0;
  mode_ = 0;
  page_ = kRomBase << 3;
  silent_ = true;
  sby_ = true;
  hold_pickup_ = false;
  buffer_from_ = buffer_used_ = buffer_bit_ = 0;
  reads_buffer_ = false;
}

void Sp0256::write(std::uint8_t allophone) {
  if (!lrq_ready_) {
    return;
  }
  lrq_ready_ = false;
  ald_ = (allophone & wiring_.address_mask) << 4;
  sby_ = false;
  hold_pickup_ = halted_;
}

void Sp0256::take_allophone() {
  if (!hold_pickup_) {
    return;
  }
  hold_pickup_ = false;
  if (halted_ && !lrq_ready_) {
    pick_up();
  }
}

void Sp0256::write_buffer(std::uint16_t word) {
  if (!buffer_full()) {
    buffer_[static_cast<std::size_t>((buffer_from_ + buffer_used_) % kBufferSize)] =
        static_cast<std::uint16_t>(word & 0x3FF);
    ++buffer_used_;
  }
}

// The word in front has been read, or the rest of it is given up. An empty buffer gives what it had there before.
void Sp0256::next_buffered() {
  if (buffer_used_ > 0) {
    buffer_from_ = (buffer_from_ + 1) % kBufferSize;
    --buffer_used_;
  }
}

void Sp0256::pick_up() {
  pc_ = ald_ | (kRomBase << 3);
  halted_ = false;
  reads_buffer_ = false;
  lrq_ready_ = true;
  ald_ = 0;
  r_ = {};
}

int Sp0256::sample() {
  for (int guard = 0; guard < 64; ++guard) {
    if (rpt_ <= 0) {
      micro();
    }
    if (halted_ || (silent_ && rpt_ <= 0)) {
      return 0;
    }
    int s = 0;
    if (filter(s)) {
      return s;
    }
  }
  return 0;
}

bool Sp0256::filter(int& sample) {
  sample = 0;
  bool interpolate = false;
  int s = 0;
  if (per_ != 0) {
    if (cnt_ <= 0) {
      cnt_ += per_;
      s = amp_;
      --rpt_;
      interpolate = interp_;
      z0_ = {};
      z1_ = {};
    } else {
      s = 0;
      --cnt_;
    }
  } else {
    if (--cnt_ <= 0) {
      interpolate = interp_;
      cnt_ = kNoisePeriod;
      --rpt_;
      z0_ = {};
      z1_ = {};
    }
    const bool bit = (rng_ & 1) != 0;
    rng_ = (rng_ >> 1) ^ (bit ? 0x4001 : 0);
    s = bit ? amp_ : -amp_;
  }
  if (interpolate) {
    r_[0] = static_cast<std::uint8_t>(r_[0] + r_[14]);
    r_[1] = static_cast<std::uint8_t>(r_[1] + r_[15]);
    amp_ = (r_[0] & 0x1F) << ((r_[0] & 0xE0) >> 5);
    per_ = r_[1];
  }
  if (rpt_ <= 0) {
    return false;
  }
  // six second-order sections, the application manual's form: y = x + B z^-2 + 2F z^-1 (B, F scaled by 512)
  for (std::size_t j = 0; j < 6; ++j) {
    s = static_cast<std::int16_t>(s);
    s += (b_coef_[j] * z1_[j]) >> 9;
    s += (f_coef_[j] * z0_[j]) >> 8;
    z1_[j] = z0_[j];
    z0_[j] = static_cast<std::int16_t>(s);
  }
  s = static_cast<std::int16_t>(s);
  s = s > 8191 ? 8191 : s < -8192 ? -8192 : s;
  sample = s * 4;
  return true;
}

void Sp0256::decode() {
  amp_ = (r_[0] & 0x1F) << ((r_[0] & 0xE0) >> 5);
  cnt_ = 0;  // an impulse straight away; the repeat count is one more than encoded to make up for it
  per_ = r_[1];
  for (std::size_t i = 0; i < 6; ++i) {
    b_coef_[i] = coefficient(r_[2 + 2 * i]);
    f_coef_[i] = coefficient(r_[3 + 2 * i]);
  }
  interp_ = r_[14] != 0 || r_[15] != 0;
}

// Up to 8 bits from the ROM at the current bit address, least significant first.
int Sp0256::get_bits(int length) {
  if (reads_buffer_) {
    const auto word = [this](int ahead) {
      return static_cast<int>(buffer_[static_cast<std::size_t>((buffer_from_ + ahead) % kBufferSize)]);
    };
    const int bits = ((word(1) << kBufferBits) | word(0)) >> buffer_bit_;
    buffer_bit_ += length;
    if (buffer_bit_ >= kBufferBits) {
      buffer_bit_ -= kBufferBits;
      next_buffered();
    }
    return bits & ((1 << length) - 1);
  }
  const int d0 = rom_byte(pc_ >> 3), d1 = rom_byte((pc_ + 8) >> 3);
  const int data = ((d1 << 8) | d0) >> (pc_ & 7);
  pc_ += length;
  return data & ((1 << length) - 1);
}

int Sp0256::rom_byte(int address) const {
  address &= 0xFFFF;
  return address >= wiring_.rom_at && address < wiring_.rom_at + static_cast<int>(rom_.size())
             ? rom_[static_cast<std::size_t>(address - wiring_.rom_at)]
             : 0;
}

// Runs the microsequencer until an instruction sets a repeat count, or it halts.
void Sp0256::micro() {
  for (int guard = 0; guard < 4096 && rpt_ <= 0; ++guard) {
    if (halted_ && !lrq_ready_ && !hold_pickup_) {
      pick_up();  // halted with an allophone queued: take it, which makes LRQ ready for the next
    }
    if (halted_ && hold_pickup_) {
      rpt_ = 0;  // the latch delay has not run yet: still silent, still waiting
      return;
    }
    if (halted_) {
      // nothing to say: silence, and SBY; checked again next sample
      lrq_ready_ = true;
      ald_ = 0;
      r_ = {};
      silent_ = true;
      sby_ = true;
      rpt_ = 0;
      return;
    }
    const int immed4 = get_bits(4);
    const int opcode = get_bits(4);
    int repeat = 0;
    bool transfer = false;
    switch (opcode) {
    case 0x0:
      if (immed4 != 0) {
        page_ = static_cast<std::int32_t>(bit_reverse32(static_cast<std::uint32_t>(immed4)) >> 13);  // SETPAGE
      } else {
        // RTS; a return to 0 halts
        const int target = stack_;
        stack_ = 0;
        halted_ = target == 0;
        pc_ = target;
        transfer = true;
      }
      break;
    case 0xE:
    case 0xD: {
      const int target = page_ | static_cast<int>(bit_reverse32(static_cast<std::uint32_t>(immed4)) >> 17) |
                         static_cast<int>(bit_reverse32(static_cast<std::uint32_t>(get_bits(8))) >> 21);
      transfer = true;
      if (opcode == 0xD) {
        stack_ = (pc_ + 7) & ~7;  // JSR returns to the next byte
      }
      pc_ = target;
      break;
    }
    case 0x1: mode_ = ((immed4 & 8) >> 2) | (immed4 & 4) | ((immed4 & 3) << 4); break;  // SETMODE
    default: repeat = immed4 | (mode_ & 0x30); break;
    }
    if (opcode != 1) {
      mode_ &= 0xF;
    }
    if (transfer && wiring_.buffer) {
      reads_buffer_ = pc_ == kBufferAt << 3;
      if (reads_buffer_ && buffer_bit_ != 0) { // it starts with a whole word
        buffer_bit_ = 0;
        next_buffered();
      }
    }
    if (transfer || repeat == 0) {
      continue;
    }
    rpt_ = repeat + 1;
    const auto index = static_cast<std::size_t>((opcode << 3) | (mode_ & 6));
    const int first = kDataFormatIndex[index], last = kDataFormatIndex[index + 1];
    for (int i = first; i >= 0 && i <= last; ++i) {
      const int cr = kDataFormat[static_cast<std::size_t>(i)];
      const int length = cr & 15, shift = (cr >> 4) & 15, param = (cr >> 8) & 15;
      const bool delta = (cr & 0x1000) != 0, field = (cr & 0x2000) != 0, clear5 = (cr & 0x4000) != 0,
                 clear_all = (cr & 0x8000) != 0;
      if (clear_all) {
        r_ = {};
        silent_ = true;
      }
      if (clear5) {
        r_[12] = r_[13] = 0;
      }
      if (length == 0) {
        continue;
      }
      int value = get_bits(length);
      if (delta && (value & (1 << (length - 1))) != 0) {
        value |= -(1 << length);  // sign-extend
      }
      value = static_cast<std::int8_t>(static_cast<std::uint8_t>(value << shift));
      silent_ = false;
      auto& reg = r_[static_cast<std::size_t>(param)];
      if (field) {
        reg = static_cast<std::uint8_t>((reg & ~(~0u << shift)) | (value & 0xFF));
      } else if (delta) {
        reg = static_cast<std::uint8_t>(reg + value);
      } else {
        reg = static_cast<std::uint8_t>(value);
      }
    }
    if (opcode == 0xF) {
      silent_ = true;  // PAUSE: silence for the repeat count
      r_[1] = kPausePeriod;
    }
    decode();
    return;
  }
}

void Sp0256::sync_state(emu::StateArchive& ar) {
  ar.section("sp0256", 1, [&] {
    ar.sync("pc", pc_);
    ar.sync("stack", stack_);
    ar.sync("page", page_);
    ar.sync("mode", mode_);
    ar.sync("halted", halted_);
    ar.sync("lrq_ready", lrq_ready_);
    ar.sync("ald", ald_);
    ar.sync("sby", sby_);
    ar.sync("silent", silent_);
    ar.sync("hold_pickup", hold_pickup_);
    ar.sync_array("r", std::span(r_));
    ar.sync("rpt", rpt_);
    ar.sync("cnt", cnt_);
    ar.sync("per", per_);
    ar.sync("amp", amp_);
    ar.sync("rng", rng_);
    ar.sync("interp", interp_);
    ar.sync_array("b_coef", std::span(b_coef_));
    ar.sync_array("f_coef", std::span(f_coef_));
    ar.sync_array("z0", std::span(z0_));
    ar.sync_array("z1", std::span(z1_));
  });
  if (wiring_.buffer) {
    ar.section("spb640", 1, [&] {
      ar.sync_array("words", std::span(buffer_));
      ar.sync("from", buffer_from_);
      ar.sync("used", buffer_used_);
      ar.sync("bit", buffer_bit_);
      ar.sync("read", reads_buffer_);
    });
  }
}

} // namespace vitrine::devices
