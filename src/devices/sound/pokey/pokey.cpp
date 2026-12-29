// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/ATAudio/source/pokeytables.cpp (the polynomial counters) and
//   src/ATAudio/source/pokey.cpp (the measured mixing curve), GPL-2.0-or-later, Copyright (C) 2008-2018 Avery Lee

#include "devices/sound/pokey/pokey.h"

#include <vector>

namespace vitrine::devices {

namespace {

// The noise counters' patterns, as the audio circuits see them (Altirra's XNOR generators, cleared at the
// start): bit 0 of each entry. The 9- and 17-bit ones carry 8 entries more, for RANDOM's eight bits.
struct PolyTables {
  std::array<std::uint8_t, 15> p4{};
  std::array<std::uint8_t, 31> p5{};
  std::vector<std::uint8_t> p9, p17;
  PolyTables() : p9(511 + 8), p17(131071 + 8) {
    std::uint32_t poly4 = 0;
    for (std::size_t i = 0; i < p4.size(); ++i) {
      poly4 = (poly4 >> 1) + (~((poly4 << 2) ^ (poly4 << 3)) & 8);
      p4[i] = static_cast<std::uint8_t>(poly4 & 1);
    }
    std::uint32_t poly5 = 0;
    for (std::size_t i = 0; i < p5.size(); ++i) {
      poly5 = (poly5 >> 1) + (~((poly5 << 2) ^ (poly5 << 4)) & 16);
      p5[i] = static_cast<std::uint8_t>(poly5 & 1);
    }
    std::uint32_t poly9 = 0;
    for (std::size_t i = 0; i < 511; ++i) {
      poly9 = (poly9 >> 1) + (~((poly9 << 8) ^ (poly9 << 3)) & 0x100);
      p9[i] = static_cast<std::uint8_t>(poly9 & 1);
    }
    std::uint32_t poly17 = 0;
    for (std::size_t i = 0; i < 131071; ++i) {
      poly17 = (poly17 >> 1) + (~((poly17 << 16) ^ (poly17 << 11)) & 0x10000);
      p17[i] = static_cast<std::uint8_t>((poly17 >> 8) & 1);
    }
    for (std::size_t i = 0; i < 8; ++i) {
      p9[511 + i] = p9[i];
      p17[131071 + i] = p17[i];
    }
  }
};

const PolyTables& polys() {
  static const PolyTables t;
  return t;
}

// Each volume's index into the mixing table: the counts of channels with volume bit 0 set, with bit 1
// set, and the bit 2 steps (bit 3 counting two), packed 1, 5 and 25 apart (Altirra's).
constexpr std::array<int, 16> kVolMix = {0, 1, 5, 6, 25, 26, 30, 31, 50, 51, 55, 56, 75, 76, 80, 81};

// The DAC and output stage, measured on the chip (Altirra's fit): uneven volume bits and a gradual
// saturation as the channels add up. Generated from its formula as integers, so the mix is the same
// everywhere; all four channels at volume 15 give about 19300.
constexpr std::array<std::int16_t, 325> kMixNonlinear = {
    0,     612,   1223,  1835,  2447,  1325,  1937,  2549,  3160,  3772,  2650,  3262,  3874,  4485,  5097,  3976,
    4587,  5199,  5811,  6412,  5301,  5913,  6510,  7084,  7634,  2854,  3466,  4078,  4689,  5301,  4180,  4791,
    5403,  6014,  6608,  5505,  6115,  6704,  7270,  7812,  6800,  7362,  7901,  8418,  8914,  7988,  8502,  8994,
    9467,  9920,  5709,  6314,  6895,  7453,  7988,  6990,  7544,  8075,  8585,  9074,  8162,  8668,  9154,  9620,
    10067, 9233,  9696,  10140, 10566, 10974, 10212, 10635, 11041, 11430, 11804, 8333,  8832,  9312,  9771,  10212,
    9389,  9846,  10284, 10704, 11107, 10355, 10772, 11172, 11556, 11925, 11238, 11619, 11985, 12336, 12672, 12044,
    12393, 12727, 13048, 13356, 10496, 10908, 11302, 11681, 12044, 11366, 11743, 12103, 12449, 12781, 12162, 12506,
    12835, 13152, 13455, 12889, 13203, 13505, 13794, 14071, 13554, 13841, 14116, 14381, 14634, 12278, 12617, 12942,
    13254, 13554, 12995, 13305, 13602, 13888, 14161, 13651, 13934, 14206, 14466, 14716, 14250, 14509, 14757, 14995,
    15224, 14797, 15034, 15261, 15479, 15688, 13746, 14026, 14294, 14551, 14797, 14337, 14593, 14838, 15073, 15298,
    14877, 15111, 15335, 15549, 15755, 15371, 15584, 15789, 15985, 16173, 15822, 16017, 16204, 16384, 16556, 14956,
    15186, 15407, 15619, 15822, 15443, 15653, 15855, 16049, 16235, 15888, 16080, 16265, 16442, 16611, 16295, 16470,
    16639, 16801, 16956, 16666, 16827, 16981, 17129, 17271, 15953, 16143, 16325, 16499, 16666, 16354, 16527, 16694,
    16853, 17006, 16721, 16879, 17031, 17177, 17317, 17056, 17201, 17339, 17473, 17601, 17362, 17494, 17621, 17743,
    17860, 16774, 16930, 17080, 17224, 17362, 17105, 17248, 17384, 17516, 17642, 17407, 17537, 17662, 17783, 17898,
    17683, 17802, 17917, 18026, 18132, 17935, 18044, 18149, 18249, 18345, 17451, 17580, 17703, 17822, 17935, 17723,
    17841, 17954, 18062, 18166, 17972, 18080, 18183, 18282, 18377, 18199, 18298, 18392, 18482, 18569, 18407, 18497,
    18583, 18666, 18745, 18008, 18114, 18216, 18314, 18407, 18233, 18330, 18423, 18512, 18597, 18438, 18526, 18611,
    18693, 18771, 18625, 18706, 18784, 18858, 18930, 18796, 18870, 18941, 19010, 19075, 18468, 18555, 18639, 18719,
    18796, 18653, 18732, 18809, 18882, 18953, 18821, 18894, 18964, 19032, 19096, 18976, 19043, 19107, 19168, 19227,
    19117, 19178, 19236, 19293, 19346};

// The linear mix: each channel's volume times the same step (a single channel at 15 as loud as the curve's).
constexpr int kLinearStep = 640;

}  // namespace

void Pokey::reset() {
  audf_.fill(0);
  audc_.fill(0);
  audctl_ = 0;
  skctl_ = 0;
  irqen_ = 0;
  irqst_ = 0;
  kbcode_ = 0xFF;
  serin_ = 0xFF;
  serout_ = 0;
  skstat_ = 0xFF;
  counter_.fill(0);
  stimer_delay_ = 0;
  tt_delay_ = 0;
  borrow_.fill(0);
  ff_.fill(0);
  hp_ = {1, 1};
  fired_.fill(false);
  t15_ = 114;
  t64_ = 28;
  pulse15_ = pulse64_ = false;
  p4_ = p5_ = p9_ = p17_ = 0;
  serout_pending_ = false;
  tx_busy_ = false;
  tx_shift_ = 0;
  tx_bits_ = 0;
  tx_byte_ = 0;
  tx_level_ = true;
  out_clock_ = false;
  two_tone_ff_ = false;
  sent_ready_ = false;
  sent_byte_ = 0;
  rx_busy_ = false;
  rx_half_ = 0;
  rx_shift_ = 0;
  in_clock_ = false;
  shift_latch_ = control_latch_ = break_latch_ = false;
  kb_counter_ = kb_compare_ = kb_state_ = 0;
  pot_.fill(0);
  allpot_ = 0;
  pot_count_ = 0;
  pot_scanning_ = false;
  // (the outputs start at 0, as last_level_)
}

bool Pokey::poly5_bit(int ch) const {
  return polys().p5[(p5_ + 31 - static_cast<std::uint32_t>(ch)) % 31] != 0;
}

bool Pokey::noise_bit(int ch) const {
  const auto& t = polys();
  const auto c = static_cast<std::uint32_t>(ch);
  if ((audc_[static_cast<std::size_t>(ch)] & 0x40) != 0) {
    return t.p4[(p4_ + 15 - c) % 15] != 0;
  }
  if ((audctl_ & 0x80) != 0) {
    return t.p9[(p9_ + 511 - c) % 511] != 0;
  }
  return t.p17[(p17_ + 131071 - c) % 131071] != 0;
}

void Pokey::reload(int ch) {
  const auto i = static_cast<std::size_t>(ch);
  int v = audf_seen_[i];
  if (fast(ch)) {
    v += 3;  // (linked, the high channel's borrow adds three cycles more: the 16-bit period's N+7)
  }
  counter_[i] = v;
}

void Pokey::audio_clock(int ch) {
  const auto i = static_cast<std::size_t>(ch);
  const std::uint8_t c = audc_[i];
  if ((c & 0x80) == 0 && !poly5_bit(ch)) {
    return;  // the 5-bit counter drops this pulse
  }
  if ((c & 0x20) != 0) {
    ff_[i] ^= 1;
  } else {
    ff_[i] = noise_bit(ch) ? 1 : 0;
  }
}

bool Pokey::serial_out() const {
  if ((skctl_ & 0x08) != 0) {
    return two_tone_ff_;
  }
  return (skctl_ & 0x80) != 0 ? false : tx_level_;
}

void Pokey::serial_out_clock() {
  out_clock_ = !out_clock_;
  if (!out_clock_) {
    return;  // the shifter moves on the clock's rising edge
  }
  if (tx_busy_) {
    if (--tx_bits_ == 0) {
      sent_byte_ = tx_byte_;
      sent_ready_ = true;
      tx_busy_ = false;
      tx_level_ = true;
    } else {
      tx_shift_ = static_cast<std::uint16_t>(tx_shift_ >> 1);
      tx_level_ = (tx_shift_ & 1) != 0;
    }
  }
  if (!tx_busy_ && serout_pending_) {
    tx_byte_ = serout_;
    tx_shift_ = static_cast<std::uint16_t>((serout_ << 1) | 0x200);
    tx_bits_ = 10;
    tx_level_ = false;  // the start bit
    tx_busy_ = true;
    serout_pending_ = false;
    assert_irq(0x10);
  }
}

void Pokey::serial_in_clock() {
  const bool async = (skctl_ & 0x10) != 0;
  if (!async) {
    // synchronous: the input shifter samples on the clock's falling edges
    in_clock_ = !in_clock_;
    if (in_clock_) {
      return;
    }
    if (!rx_busy_) {
      if (!serial_in_) {
        rx_busy_ = true;
        rx_half_ = 1;  // the start bit sampled
        rx_shift_ = 0;
      }
      return;
    }
    rx_half_ += 2;
  } else {
    if (!rx_busy_) {
      return;
    }
    ++rx_half_;
    if ((rx_half_ & 1) == 0) {
      return;  // sampling on every second timer 4 period, from the first
    }
  }
  const int bit = (rx_half_ - 1) / 2;  // 0 the start bit, 1-8 the data, 9 the stop bit
  if (bit >= 1 && bit <= 8) {
    if (serial_in_) {
      rx_shift_ = static_cast<std::uint16_t>(rx_shift_ | (1u << (bit - 1)));
    }
  } else if (bit >= 9) {
    serin_ = static_cast<std::uint8_t>(rx_shift_);
    if ((irqen_ & 0x20) != 0) {
      if ((irqst_ & 0x20) != 0) {
        skstat_ = static_cast<std::uint8_t>(skstat_ & ~0x20);  // overrun: the last byte wasn't acknowledged
      }
      irqst_ |= 0x20;
    }
    if (!serial_in_) {
      skstat_ = static_cast<std::uint8_t>(skstat_ & ~0x80);  // framing error
    }
    rx_busy_ = false;
    rx_shift_ = 0;
  }
}

void Pokey::keyboard_step() {
  if ((skctl_ & 0x02) == 0) {
    kb_state_ = 0;
    kb_counter_ = 0;
    return;
  }
  const std::uint8_t k = kb_counter_;
  if (k == 0x00) {
    control_latch_ = control_;
  } else if (k == 0x10) {
    shift_latch_ = shift_;
  } else if (k == 0x30) {
    if (break_ && !break_latch_) {
      assert_irq(0x80);
    }
    break_latch_ = break_;
  }
  const bool down = ((keys_ >> k) & 1) != 0;
  const bool match = (skctl_ & 0x01) == 0 || k == kb_compare_;
  switch (kb_state_) {
    case 0:
      if (down) {
        kb_compare_ = k;
        kb_state_ = 1;
      }
      break;
    case 1:
      if (match) {
        if (!down) {
          kb_state_ = 0;
        } else {
          kbcode_ = static_cast<std::uint8_t>(k | (shift_latch_ ? 0x40 : 0) | (control_latch_ ? 0x80 : 0));
          if ((irqen_ & 0x40) != 0 && (irqst_ & 0x40) != 0) {
            skstat_ = static_cast<std::uint8_t>(skstat_ & ~0x40);  // keyboard overrun
          }
          assert_irq(0x40);
          kb_state_ = 3;
        }
      } else if (down) {
        kb_state_ = 0;
      }
      break;
    case 3:
      if (match && !down) {
        kb_state_ = 2;
      }
      break;
    case 2:
      if (match) {
        kb_state_ = down ? 3 : 0;
      }
      break;
    default: kb_state_ = 0; break;
  }
  kb_counter_ = static_cast<std::uint8_t>((k + 1) & 63);
}

void Pokey::pot_step() {
  if (!pot_scanning_) {
    return;
  }
  ++pot_count_;
  for (std::size_t i = 0; i < 8; ++i) {
    const auto bit = static_cast<std::uint8_t>(1u << i);
    if ((allpot_ & bit) != 0) {
      pot_[i] = pot_count_;
      if (pot_count_ >= pot_target_[i]) {
        allpot_ = static_cast<std::uint8_t>(allpot_ & ~bit);
      }
    }
  }
  if (pot_count_ >= 228) {
    allpot_ = 0;
    pot_scanning_ = false;
  }
}

void Pokey::update_output(StereoSynth& out, std::uint32_t time) {
  int on = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    std::uint8_t bit = ff_[i];
    if (i < 2) {
      bit ^= hp_[i];
    }
    if ((audc_[i] & 0x10) != 0) {
      bit = 1;  // volume only
    }
    if (bit != 0 && !mute_[i]) {
      on += nonlinear_ ? kVolMix[audc_[i] & 15] : (audc_[i] & 15);
    }
  }
  const int level = nonlinear_ ? kMixNonlinear[static_cast<std::size_t>(on)] : on * kLinearStep;
  if (level != last_level_) {
    out.add_delta(time, level - last_level_, level - last_level_);
    last_level_ = level;
  }
}

void Pokey::tick(StereoSynth& out, std::uint32_t time) {
  // a timer's reload takes AUDF as it stood a cycle before its underflow (Acid800's timer timing: a write 23
  // cycles after STIMER misses the reload at 24; the CPU's write this cycle is already in audf_)
  audf_seen_ = audf_prev_;
  audf_prev_ = audf_;
  if (stimer_delay_ != 0 && --stimer_delay_ == 0) {
    // STIMER's reset, three cycles after the write: a timer that would underflow now doesn't (Acid800's STIMER
    // preemption). At 1.79 MHz the first period runs a cycle longer (IRQST at STIMER+8 with AUDF1=0: the HRM's
    // figure 8)
    borrow_.fill(0);
    for (int ch = 0; ch < 4; ++ch) {
      reload(ch);
      if (fast(ch)) {
        counter_[static_cast<std::size_t>(ch)] += 1;
      }
      ff_[static_cast<std::size_t>(ch)] = 1;
    }
    update_output(out, time);
  }
  if (poly_hold_) {
    poly_hold_ = false;  // (the counters start a cycle after the write that ends initialization mode)
  } else if (!init_mode() || init_age_ <= 10) {
    // (entering initialization mode, the noise counters shift on as ones fill RANDOM from the left)
    if (init_mode()) {
      ++init_age_;
    }
    if (++p4_ == 15) {
      p4_ = 0;
    }
    if (++p5_ == 31) {
      p5_ = 0;
    }
    if (++p9_ == 511) {
      p9_ = 0;
    }
    if (++p17_ == 131071) {
      p17_ = 0;
    }
  }
  if (!init_mode()) {
    pulse15_ = --t15_ == 0;
    if (pulse15_) {
      t15_ = 114;
    }
    pulse64_ = --t64_ == 0;
    if (pulse64_) {
      t64_ = 28;
    }
  } else {
    pulse15_ = pulse64_ = false;
  }

  // an asynchronous receive starts with the start bit's leading edge: timers 3 and 4 run from here
  if ((skctl_ & 0x10) != 0 && !rx_busy_ && !serial_in_) {
    rx_busy_ = true;
    rx_half_ = 0;
    rx_shift_ = 0;
    reload(2);
    reload(3);
  }

  const bool slow = (audctl_ & 0x01) != 0 ? pulse15_ : pulse64_;
  bool any = false;
  for (int ch = 0; ch < 4; ch += 2) {
    const auto i = static_cast<std::size_t>(ch);
    fired_[i] = false;
    if (held_by_async(ch)) {
      reload(ch);  // (held in reset until a start bit: Acid800's async receive test)
      continue;
    }
    if (!(fast(ch) || slow)) {
      continue;
    }
    if (ch == 0 && tt_delay_ == 1) {
      continue;  // (two-tone mode's reset under way: timer 1 due a cycle after the resync fires, two after not)
    }
    if (counter_[i] == 0) {
      fired_[i] = true;
      any = true;
      if (linked_low(ch)) {
        counter_[i] = 255;
      } else {
        reload(ch);
      }
    } else {
      --counter_[i];
    }
  }
  for (int ch = 1; ch < 4; ch += 2) {
    const auto i = static_cast<std::size_t>(ch);
    fired_[i] = false;
    if (held_by_async(ch)) {
      reload(ch);
      borrow_[i] = 0;
      continue;
    }
    if (linked_high(ch)) {
      // The high channel's borrow comes three cycles after the low channel's underflow at 1.79 MHz (Altirra's
      // timing; Acid800's timer timing: IRQST bit 2 three cycles after bit 1), reloading both
      if (borrow_[i] != 0 && --borrow_[i] == 0) {
        fired_[i] = true;
        any = true;
        reload(ch);
        reload(ch - 1);
      }
      if (!fired_[i - 1]) {
        continue;
      }
      if (counter_[i] != 0) {
        --counter_[i];
      } else if (fast(ch - 1)) {
        borrow_[i] = 3;
      } else {
        fired_[i] = true;
        any = true;
        reload(ch);
        reload(ch - 1);
      }
      continue;
    }
    if (!slow) {
      continue;
    }
    if (counter_[i] == 0) {
      fired_[i] = true;
      any = true;
      reload(ch);
      if (linked_high(ch)) {
        reload(ch - 1);
      }
    } else {
      --counter_[i];
    }
  }

  if (pulse15_) {
    keyboard_step();
    if ((skctl_ & 0x04) == 0) {
      pot_step();
    }
  }
  if ((skctl_ & 0x04) != 0 && !init_mode()) {
    pot_step();
  }

  if (tt_delay_ != 0 && --tt_delay_ == 0) {
    reload(0);
    reload(1);
  }
  if (!any) {
    return;
  }
  // timer IRQs: channels 1, 2 and 4
  if (fired_[0]) {
    assert_irq(0x01);
  }
  if (fired_[1]) {
    assert_irq(0x02);
  }
  if (fired_[3]) {
    assert_irq(0x04);
  }
  for (int ch = 0; ch < 4; ++ch) {
    if (fired_[static_cast<std::size_t>(ch)]) {
      audio_clock(ch);
    }
  }
  // the high-pass flip-flops take channel 1's and 2's outputs as channels 3 and 4 fire
  if (fired_[2] && (audctl_ & 0x04) != 0) {
    hp_[0] = ff_[0];
  }
  if (fired_[3] && (audctl_ & 0x02) != 0) {
    hp_[1] = ff_[1];
  }
  // the serial port's clocks
  const int mode = (skctl_ >> 4) & 7;
  const int out_ch = (mode >= 2 && mode <= 5) ? 3 : (mode >= 6) ? 1 : -1;
  if (out_ch >= 0 && fired_[static_cast<std::size_t>(out_ch)]) {
    serial_out_clock();
  }
  if (mode != 0 && mode != 4 && fired_[3]) {
    serial_in_clock();
  }
  // two-tone mode: timer 1 toggles the tone for a 1 bit, timer 2 always; either resynchronises both
  if ((skctl_ & 0x08) != 0) {
    const bool mark = (skctl_ & 0x80) == 0 && tx_level_;
    if ((fired_[0] && mark) || fired_[1]) {
      two_tone_ff_ = !two_tone_ff_;
      // (the timers' reset comes two cycles on, with AUDF as it is then: Acid800's timer timing, 16c then 30c
      // with AUDF1=8, and AUDF1 written at 16c still counting)
      tt_delay_ = 2;
    }
  }
  update_output(out, time);
}

std::uint8_t Pokey::peek(int reg) const {
  switch (reg & 15) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
      return pot_[static_cast<std::size_t>(reg & 7)];
    case 0x08: return allpot_;
    case 0x09: return kbcode_;
    case 0x0A: {
      std::uint8_t force = 0;
      if (init_mode()) {
        if (init_age_ > 10) {
          return 0xFF;
        }
        force = static_cast<std::uint8_t>(0xFFE00u >> init_age_);
      }
      const auto& t = polys();
      std::uint8_t v = 0;
      if ((audctl_ & 0x80) != 0) {
        for (int i = 7; i >= 0; --i) {
          v = static_cast<std::uint8_t>((v << 1) | t.p9[p9_ + static_cast<std::uint32_t>(i)]);
        }
      } else {
        for (int i = 7; i >= 0; --i) {
          v = static_cast<std::uint8_t>((v << 1) | t.p17[p17_ + static_cast<std::uint32_t>(i)]);
        }
      }
      return static_cast<std::uint8_t>(~v | force);
    }
    case 0x0D: return serin_;
    case 0x0E: return static_cast<std::uint8_t>(~(irqst_ | (tx_busy_ ? 0 : 0x08)));
    case 0x0F:
      return static_cast<std::uint8_t>((skstat_ & 0xE0) | (serial_in_ ? 0x10 : 0) | (shift_latch_ ? 0 : 0x08) |
                                       (kb_state_ >= 2 ? 0 : 0x04) | (rx_busy_ ? 0 : 0x02) | 0x01);
    default: return 0xFF;
  }
}

std::uint8_t Pokey::read(int reg) { return peek(reg); }

void Pokey::write(int reg, std::uint8_t value, StereoSynth& out, std::uint32_t time) {
  switch (reg & 15) {
    case 0x00: case 0x02: case 0x04: case 0x06:
      audf_[static_cast<std::size_t>((reg & 7) >> 1)] = value;
      break;
    case 0x01: case 0x03: case 0x05: case 0x07:
      audc_[static_cast<std::size_t>((reg & 7) >> 1)] = value;
      update_output(out, time);
      break;
    case 0x08:
      audctl_ = value;
      if ((value & 0x04) == 0) {
        hp_[0] = 1;
      }
      if ((value & 0x02) == 0) {
        hp_[1] = 1;
      }
      update_output(out, time);
      break;
    case 0x09:  // STIMER: every timer reloads, the outputs set, three cycles on (Altirra's timing)
      stimer_delay_ = 4;  // (counted down from this cycle's own tick)
      break;
    case 0x0A:  // SKRES
      skstat_ |= 0xE0;
      break;
    case 0x0B:  // POTGO
      pot_count_ = 0;
      pot_.fill(0);
      allpot_ = 0xFF;
      pot_scanning_ = true;
      break;
    case 0x0D:
      serout_ = value;
      serout_pending_ = true;
      break;
    case 0x0E:
      irqen_ = value;
      irqst_ &= value;
      break;
    case 0x0F: {
      const bool was_init = init_mode();
      skctl_ = value;
      if (init_mode()) {
        if (!was_init) {
          init_age_ = 0;  // (the counters run on a few cycles: RANDOM's shift-out)
        }
        t15_ = 114;
        t64_ = 28;
        rx_busy_ = false;
        tx_busy_ = false;
        serout_pending_ = false;
        kb_state_ = 0;
        kb_counter_ = 0;
      } else if (was_init) {
        p4_ = p5_ = p9_ = p17_ = 0;
        // the clocks start partway through their cycles (their polynomial counters' reset states)
        t15_ = 84;
        t64_ = 25;
        poly_hold_ = true;
      }
      if ((value & 0x70) == 0) {
        out_clock_ = false;
        in_clock_ = false;
      }
      if ((value & 0x08) == 0) {
        two_tone_ff_ = false;
      }
      break;
    }
    default: break;
  }
}

void Pokey::sync_state(emu::StateArchive& ar) {
  ar.section("Pokey", 1, [&] {
    ar.sync_array("audf", std::span(audf_));
    ar.sync_array("audc", std::span(audc_));
    ar.sync("audctl", audctl_);
    ar.sync("skctl", skctl_);
    ar.sync("irqen", irqen_);
    ar.sync("irqst", irqst_);
    ar.sync("kbcode", kbcode_);
    ar.sync("serin", serin_);
    ar.sync("serout", serout_);
    ar.sync("skstat", skstat_);
    ar.sync_array("counter", std::span(counter_));
    ar.sync_array("borrow", std::span(borrow_));
    ar.sync_array("audf_seen", std::span(audf_seen_));
    ar.sync_array("audf_prev", std::span(audf_prev_));
    ar.sync("stimer_delay", stimer_delay_);
    ar.sync("tt_delay", tt_delay_);
    ar.sync_array("ff", std::span(ff_));
    ar.sync_array("hp", std::span(hp_));
    ar.sync("t15", t15_);
    ar.sync("t64", t64_);
    ar.sync("level", last_level_);
    ar.sync("p4", p4_);
    ar.sync("p5", p5_);
    ar.sync("p9", p9_);
    ar.sync("p17", p17_);
    ar.sync("serout_pending", serout_pending_);
    ar.sync("tx_busy", tx_busy_);
    ar.sync("tx_shift", tx_shift_);
    ar.sync("tx_bits", tx_bits_);
    ar.sync("tx_byte", tx_byte_);
    ar.sync("tx_level", tx_level_);
    ar.sync("out_clock", out_clock_);
    ar.sync("two_tone", two_tone_ff_);
    ar.sync("sent_ready", sent_ready_);
    ar.sync("sent_byte", sent_byte_);
    ar.sync("serial_in", serial_in_);
    ar.sync("rx_busy", rx_busy_);
    ar.sync("rx_half", rx_half_);
    ar.sync("rx_shift", rx_shift_);
    ar.sync("in_clock", in_clock_);
    ar.sync("keys", keys_);
    ar.sync("shift", shift_);
    ar.sync("control", control_);
    ar.sync("break", break_);
    ar.sync("shift_latch", shift_latch_);
    ar.sync("control_latch", control_latch_);
    ar.sync("break_latch", break_latch_);
    ar.sync("kb_counter", kb_counter_);
    ar.sync("kb_compare", kb_compare_);
    ar.sync("kb_state", kb_state_);
    ar.sync_array("pot", std::span(pot_));
    ar.sync_array("pot_target", std::span(pot_target_));
    ar.sync("allpot", allpot_);
    ar.sync("pot_count", pot_count_);
    ar.sync("pot_scanning", pot_scanning_);
    ar.sync("poly_hold", poly_hold_);
    ar.sync("init_age", init_age_);
  });
}

}  // namespace vitrine::devices
