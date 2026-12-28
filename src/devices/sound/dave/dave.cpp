// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder (MAME)
// Derived from: MAME @ db241df3f0
//               src/mame/enterprise/dave.cpp (Curt Coder), BSD-3-Clause: the interrupt controller, the
// paging and the ports
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/dave/dave.h"

#include <algorithm>

namespace vitrine::devices {

namespace {
constexpr std::int64_t k1HzToggle = Dave::kCpuHz / 2;  // the 1 Hz divider flips twice a second
constexpr int kCyclesPerSoundTick = 16;                 // the tone counters' 250 kHz (8 MHz / 32)
constexpr int kOutputScale = 96;                        // a 6-bit volume step to the synth's units
} // namespace

void Dave::configure(int ram_bytes) {
  ram_bytes_ = std::clamp(ram_bytes, 64 * 1024, 4 * 1024 * 1024);
  ram_.assign(4 * 1024 * 1024, 0xFF);
  present_.fill(false);
  // RAM occupies the top pages of the 4 MB space, so the video pages (FC-FF) are always there
  for (int i = 0; i < ram_bytes_ / kPageSize; ++i) {
    present_[static_cast<std::size_t>(kPages - 1 - i)] = true;
  }
  reset();
}

void Dave::reset() {
  page_.fill(0);
  irq_status_ = irq_enable_ = 0;
  one_hz_count_ = sel_count_ = 0;
  sound_sub_ = 0;
  keys_.fill(0xFF);
  b5_ = b7_ = bf_ = 0;
  joy_ = 0;
  tape_ear_ = false;
  regs_.fill(0);
  tone_count_.fill(0);
  tone_level_.fill(0);
  noise_count_ = 0;
  // The polynomial counters are seeded with all ones (the documentation's best guess for power-on; any
  // non-zero seed gives the same 2^n - 1 sequence).
  poly4_ = 0x0F;
  poly5_ = 0x1F;
  poly7_ = 0x7F;
  polyvar_ = 0x1FFFF;
  noise_level_ = 0;
  final_.fill(0);
  last_final_.fill(false);
  falling_.fill(false);
}

std::uint8_t Dave::read_physical(std::uint32_t address) const {
  address &= 0x3FFFFF;
  return present(static_cast<int>(address >> 14)) ? ram_[address] : 0xFF;
}

void Dave::write_physical(std::uint32_t address, std::uint8_t value) {
  address &= 0x3FFFFF;
  if (present(static_cast<int>(address >> 14))) {
    ram_[address] = value;
  }
}

std::uint8_t Dave::read(std::uint16_t address) const {
  return read_physical((static_cast<std::uint32_t>(page_[address >> 14]) << 14) | (address & (kPageSize - 1)));
}

void Dave::write(std::uint16_t address, std::uint8_t value) {
  write_physical((static_cast<std::uint32_t>(page_[address >> 14]) << 14) | (address & (kPageSize - 1)), value);
}

std::uint8_t* Dave::video_ram() {
  return present(0xFC) ? ram_.data() + (0xFCu << 14) : nullptr;
}

const std::uint8_t* Dave::video_ram() const { return const_cast<Dave*>(this)->video_ram(); }

int Dave::wait_states(std::uint16_t address) const {
  // BF bits 2-3: 00 a wait on every memory access, 01 on opcode fetches only, 1x none; the video pages are
  // Nick's and always cost a slot (the core times those)
  return page_[address >> 14] >= 0xFC ? 2 : 0;
}

void Dave::set_int1(bool level) {
  if (level && (irq_status_ & kInt1Level) == 0) {
    irq_status_ |= kInt1Latch;
  }
  irq_status_ = static_cast<std::uint8_t>(level ? irq_status_ | kInt1Level : irq_status_ & ~kInt1Level);
}

void Dave::set_int2(bool level) {
  if (level && (irq_status_ & kInt2Level) == 0) {
    irq_status_ |= kInt2Latch;
  }
  irq_status_ = static_cast<std::uint8_t>(level ? irq_status_ | kInt2Level : irq_status_ & ~kInt2Level);
}

void Dave::selectable_edge() {
  irq_status_ ^= kSelLevel;
  if ((irq_status_ & kSelLevel) != 0) {
    irq_status_ |= kSelLatch;
  }
}

// A tone channel clocking the selectable interrupt latches it on every counter overflow, not just the rising
// edge of B4 bit 0: the Dave documentation (A7 bit 5-6: every underflow to 0 toggles bit 0 and sets bit 1) and
// MAME's dave_device::update_tone_channel (which ORs IRQ_50HZ_LATCH on every edge of the tone channel).
void Dave::selectable_tone_overflow() {
  irq_status_ ^= kSelLevel;
  irq_status_ |= kSelLatch;
}

int Dave::tone_period(int channel) const {
  const auto u = static_cast<std::size_t>(channel * 2);
  return (regs_[u] | ((regs_[u + 1] & 0x0F) << 8)) + 1;
}

void Dave::clock_polynomial(std::uint32_t& state, int bits, int tap_a, int tap_b) {
  const std::uint32_t mask = (1u << bits) - 1;
  const std::uint32_t feedback = ((state >> tap_a) ^ (state >> tap_b)) & 1u;
  state = ((state << 1) & mask) | feedback;
  if (state == 0) {
    state = mask;  // the all-zero state would never leave zero
  }
}

std::uint32_t& Dave::noise_counter() { return (regs_[6] & 0x10) != 0 ? poly7_ : polyvar_; }

std::uint32_t Dave::noise_polynomial() const { return (regs_[6] & 0x10) != 0 ? poly7_ : polyvar_; }

void Dave::tick(int tstates, std::uint32_t now) {
  if (tstates <= 0) {
    return;
  }
  // the 1 Hz divider
  one_hz_count_ += tstates;
  while (one_hz_count_ >= k1HzToggle) {
    one_hz_count_ -= k1HzToggle;
    irq_status_ ^= k1HzLevel;
    if ((irq_status_ & k1HzLevel) != 0) {
      irq_status_ |= k1HzLatch;
    }
  }
  // the selectable source: 1 kHz or 50 Hz (a tone channel's edges are counted in sound_tick)
  const int sel = (regs_[7] >> 5) & 3;
  if (sel < 2) {
    const std::int64_t toggle = sel == 0 ? kCpuHz / 2000 : kCpuHz / 100;
    sel_count_ += tstates;
    while (sel_count_ >= toggle) {
      sel_count_ -= toggle;
      selectable_edge();
    }
  }
  // the sound's 250 kHz
  sound_sub_ += tstates;
  const auto start = static_cast<std::int64_t>(now) - tstates;
  int done = 0;
  while (sound_sub_ >= kCyclesPerSoundTick) {
    sound_sub_ -= kCyclesPerSoundTick;
    done += kCyclesPerSoundTick;
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(0, start + std::min(done, tstates)));
    sound_tick(at);
  }
}

void Dave::sound_tick(std::uint32_t at) {
  const bool swap = (regs_[6] & 0x10) != 0;  // exchange the 7-bit and variable polynomial counters

  // The polynomial counters used by the tones run continuously at 250 kHz, independently of the tones
  // that sample them. The 4-bit and 5-bit counters always clock at 250 kHz; of the 7-bit and variable
  // pair, the one on the tone side does. The selectable length is A6 bits 2-3 (17, 15, 11 or 9 bits).
  int var_bits = 17, var_tap_a = 16, var_tap_b = 13;
  switch ((regs_[6] >> 2) & 3) {
  case 1: var_bits = 15, var_tap_a = 14, var_tap_b = 13; break;
  case 2: var_bits = 11, var_tap_a = 10, var_tap_b = 8; break;
  case 3: var_bits = 9, var_tap_a = 8, var_tap_b = 4; break;
  default: break;
  }
  clock_polynomial(poly4_, 4, 3, 2);
  clock_polynomial(poly5_, 5, 4, 2);
  if (swap) {
    clock_polynomial(polyvar_, var_bits, var_tap_a, var_tap_b);
  } else {
    clock_polynomial(poly7_, 7, 6, 5);
  }

  // The tone channels. On a counter overflow the pure tone toggles its flip-flop; with distortion it
  // takes the selected polynomial counter's output instead. The high-pass filter clears the flip-flop
  // on the controlling channel's falling edge: tone 0 uses tone 1, tone 1 uses tone 2 and tone 2 uses
  // the noise. The edges are the channels' final outputs, one 250 kHz tick old (the model registers them).
  for (int ch = 0; ch < 3; ++ch) {
    const auto u = static_cast<std::size_t>(ch);
    if ((regs_[7] & (1 << ch)) != 0) {  // held in sync: low and stopped
      tone_level_[u] = 0;
      tone_count_[u] = 0;
      continue;
    }
    if (++tone_count_[u] >= tone_period(ch)) {
      tone_count_[u] = 0;
      switch ((regs_[static_cast<std::size_t>(ch * 2 + 1)] >> 4) & 3) {
      case 1: tone_level_[u] = static_cast<int>(poly4_ & 1); break;
      case 2: tone_level_[u] = static_cast<int>(poly5_ & 1); break;
      case 3:
        tone_level_[u] = static_cast<int>((swap ? polyvar_ : poly7_) & 1);
        break;
      default: tone_level_[u] ^= 1; break;
      }
      const int sel = (regs_[7] >> 5) & 3;
      if (sel == ch + 2) {
        selectable_tone_overflow();  // the tone counter itself clocks the selectable interrupt, on every overflow
      }
    }
    const int clock_channel = ch == 0 ? 1 : ch == 1 ? 2 : 3;
    const bool hpf = (regs_[static_cast<std::size_t>(ch * 2 + 1)] & 0x40) != 0;
    if (hpf && falling_[static_cast<std::size_t>(clock_channel)]) {
      tone_level_[u] = 0;
    }
  }

  // The noise polynomial counter is clocked at 31.25 kHz (every eighth 250 kHz tick) or by a tone
  // channel's falling edge. Its length is A6 bits 2-3, unless the counters are swapped, when it is the
  // fixed 7-bit one. The low-pass filter samples it on tone 2's falling edge instead, the high-pass
  // filter clears it on tone 0's, and the ring modulator XNORs it with tone 1.
  const int src = regs_[6] & 3;
  bool noise_clocked = false;
  if (src == 0) {
    if (++noise_count_ >= 8) {
      noise_count_ = 0;
      noise_clocked = true;
    }
  } else {
    noise_clocked = falling_[static_cast<std::size_t>(src - 1)];
  }
  auto& counter = noise_counter();
  if (noise_clocked) {
    if (swap) {
      clock_polynomial(poly7_, 7, 6, 5);
    } else {
      clock_polynomial(polyvar_, var_bits, var_tap_a, var_tap_b);
    }
  }
  const auto counter_out = static_cast<int>(counter & 1);
  const bool low_pass = (regs_[6] & 0x20) != 0;
  if (low_pass ? falling_[2] : noise_clocked) {
    noise_level_ = counter_out;
  }
  if ((regs_[6] & 0x40) != 0 && falling_[0]) {
    noise_level_ = 0;
  }

  // Ring modulation: XNOR the channel with the one the documentation names (tone 0 with tone 2, tone 1
  // with the noise, tone 2 with tone 0, the noise with tone 1), using the previous tick's other input so
  // the cross-coupled channels have a settled value.
  const int pre[4] = {tone_level_[0], tone_level_[1], tone_level_[2], noise_level_};
  final_[0] = (regs_[1] & 0x80) != 0 ? static_cast<int>(pre[0] == last_final_[2]) : pre[0];
  final_[1] = (regs_[3] & 0x80) != 0 ? static_cast<int>(pre[1] == last_final_[3]) : pre[1];
  final_[2] = (regs_[5] & 0x80) != 0 ? static_cast<int>(pre[2] == last_final_[0]) : pre[2];
  final_[3] = (regs_[6] & 0x80) != 0 ? static_cast<int>(pre[3] == last_final_[1]) : pre[3];
  for (std::size_t i = 0; i < final_.size(); ++i) {
    falling_[i] = last_final_[i] != 0 && final_[i] == 0;
    last_final_[i] = final_[i];
  }
  output(at);
}

void Dave::output(std::uint32_t at) {
  int side[2] = {0, 0};
  for (int s = 0; s < 2; ++s) {
    const int base = s == 0 ? 8 : 12;
    const bool da = (regs_[7] & (s == 0 ? 0x08 : 0x10)) != 0;
    if (da) {
      side[s] = regs_[static_cast<std::size_t>(base)] & 0x3F;  // the D/A: the register's value, nothing else
      continue;
    }
    for (int ch = 0; ch < 3; ++ch) {
      if (final_[static_cast<std::size_t>(ch)] != 0) {
        side[s] += regs_[static_cast<std::size_t>(base + ch)] & 0x3F;
      }
    }
    if (final_[3] != 0) {
      side[s] += regs_[static_cast<std::size_t>(base + 3)] & 0x3F;
    }
  }
  const int l = side[0] * kOutputScale, r = side[1] * kOutputScale;
  if ((l != out_[0] || r != out_[1]) && synth_ != nullptr) {
    synth_->add_delta(at, l - out_[0], r - out_[1]);
  }
  out_[0] = l;
  out_[1] = r;
}

void Dave::set_key(int row, int column, bool down) {
  if (row < 0 || row >= 10 || column < 0 || column >= 8) {
    return;
  }
  auto& bits = keys_[static_cast<std::size_t>(row)];
  const auto mask = static_cast<std::uint8_t>(1u << column);
  bits = static_cast<std::uint8_t>(down ? bits & ~mask : bits | mask);
}

void Dave::set_joystick(int row, bool down) {
  if (row < 0 || row >= 10) {
    return;
  }
  const auto mask = static_cast<std::uint16_t>(1u << row);
  joy_ = static_cast<std::uint16_t>(down ? joy_ | mask : joy_ & ~mask);
}

std::uint8_t Dave::read_port(std::uint8_t port) {
  switch (port) {
  case 0xB0:
  case 0xB1:
  case 0xB2:
  case 0xB3:
    return page_[port & 3];
  case 0xB4:
    return irq_status_;
  case 0xB5: {
    const auto row = static_cast<std::size_t>(b5_ & 0x0F);
    return row < keys_.size() ? keys_[row] : 0xFF;
  }
  case 0xB6: {
    // the joysticks' three lines (active low, only the first of them wired here), the tape input on bits 6 and 7
    std::uint8_t v = ((joy_ >> (b5_ & 0x0F)) & 1) != 0 ? 0x06 : 0x07;
    if (tape_ear_) {
      v |= 0xC0;
    }
    return v;
  }
  default:
    return 0xFF;  // A0-AF and B8-BF read back nothing
  }
}

void Dave::write_port(std::uint8_t port, std::uint8_t value) {
  if (port >= 0xA0 && port <= 0xAF) {
    regs_[port & 0x0F] = value;
    if (port == 0xA7) {
      // a change of interrupt source restarts its count
      sel_count_ = 0;
    }
    return;
  }
  switch (port) {
  case 0xB0:
  case 0xB1:
  case 0xB2:
  case 0xB3:
    page_[port & 3] = value;
    break;
  case 0xB4:
    irq_enable_ = value;
    irq_status_ &= static_cast<std::uint8_t>(~(value & kLatches));
    break;
  case 0xB5:
    b5_ = value;
    break;
  case 0xB7:
    b7_ = value;
    break;
  case 0xBF:
    bf_ = value;
    break;
  default:
    break;
  }
}

void Dave::sync_state(emu::StateArchive& ar) {
  ar.section("Dave", 4, [&] {
    ar.sync_array("Page", std::span(page_));
    ar.sync("IrqStatus", irq_status_);
    ar.sync("IrqEnable", irq_enable_);
    ar.sync("OneHzCount", one_hz_count_);
    ar.sync("SelCount", sel_count_);
    ar.sync("SoundSub", sound_sub_);
    ar.sync_array("Keys", std::span(keys_));
    ar.sync("B5", b5_);
    ar.sync("B7", b7_);
    ar.sync("BF", bf_);
    ar.sync("Joy", joy_);
    ar.sync("TapeEar", tape_ear_);
    ar.sync_array("Regs", std::span(regs_));
    ar.sync_array("ToneCount", std::span(tone_count_));
    ar.sync_array("ToneLevel", std::span(tone_level_));
    ar.sync("NoiseCount", noise_count_);
    ar.sync("Poly4", poly4_);
    ar.sync("Poly5", poly5_);
    ar.sync("Poly7", poly7_);
    ar.sync("PolyVar", polyvar_);
    ar.sync("NoiseLevel", noise_level_);
    ar.sync_array("Final", std::span(final_));
    ar.sync_array("LastFinal", std::span(last_final_));
    ar.sync_array("Falling", std::span(falling_));
    ar.sync_array("Out", std::span(out_));
  });
}

} // namespace vitrine::devices
