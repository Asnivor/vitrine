// SPDX-License-Identifier: GPL-3.0-or-later AND GPL-2.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64) @ 27231db3ee,
//   VCCore/Components/CIA/CIA.cpp, CIARegs.cpp, TOD.cpp, GPL-3.0-or-later (dual-licensed with MPL-2.0;
//   taken under the GPL)
// Derived from: VICE (github.com/VICE-Team/svn-mirror) @ 24875d3bab,
//               vice/src/core/ciacore.c (the serial shift register:
//   ciacore_intsdr, strange_extra_sdr_flags, the SDR store), GPL-2.0-or-later, Copyright (C) the VICE team

#include "devices/io/cia6526/cia6526.h"

namespace vitrine::devices {


void Cia6526::reset() {
  counter_a_ = counter_b_ = 0xFFFF;
  latch_a_ = latch_b_ = 0xFFFF;
  delay_ = feed_ = 0;
  cra_ = crb_ = 0;
  icr_ = icr_ack_ = imr_ = 0;
  pb67_timer_mode_ = pb67_timer_out_ = pb67_toggle_ = 0;
  pra_ = prb_ = ddra_ = ddrb_ = 0;
  sdr_ = 0;
  sdr_delay_ = SdrAllCnt;
  shifter_ = 0;
  sr_bits_ = 0;
  sdr_valid_ = sdr_force_finish_ = false;
  cnt_out_ = cnt_in_ = sp_out_ = true;
  serial_input_bits_ = serial_input_byte_ = 0;
  int_ = true;
  pc_pulse_ = false;
  tod_ = Tod{};
  alarm_ = Tod{};
  alarm_.hour = 0;
  latched_ = tod_;
  tod_stopped_ = true;
  tod_frozen_ = false;
  tod_matching_ = false;
  tod_divider_ = 0;
}

void Cia6526::trigger_timer_irq(std::uint64_t& delay) const {
  if (model_ == Model::Mos6526) {
    delay |= SetInt0 | SetIcr0;
  } else {
    // the 8521: an underflow in the cycle of an ICR read raises INT a cycle later
    delay |= (delay & ReadIcr0) != 0 ? SetInt0 : SetInt1;
    delay |= (delay & ReadIcr0) != 0 ? SetIcr0 : SetIcr1;
  }
}

// ---- the serial shift register (VICE's ciacore_intsdr) ----

bool Cia6526::sdr_cycle() {
  std::uint32_t feed = 0;
  if ((sdr_delay_ & SdrSet0) != 0) {
    if (sr_bits_ == 0) {
      sr_bits_ = 16;
      shifter_ = static_cast<std::uint16_t>(sdr_ << 1);
    } else if (sr_bits_ == 1) {
      shifter_ = static_cast<std::uint16_t>(shifter_ | sdr_);
      sr_bits_ = 17;
    } else {
      sdr_valid_ = true;
    }
  }
  if ((sdr_delay_ & SdrToggleCnt0) != 0) {
    if (sr_bits_ != 0 && ((--sr_bits_) & 1) != 0) {
      cnt_out_ = false;
      sp_out_ = (shifter_ & 0x100) != 0;
      if (sr_bits_ == 1) {
        feed |= SdrIrq2;  // the flag two cycles after the last bit
        if (sdr_valid_) {
          shifter_ = static_cast<std::uint16_t>(shifter_ | sdr_);
          sdr_valid_ = false;
          sr_bits_ = 17;
        }
      }
    } else {
      shifter_ = static_cast<std::uint16_t>(shifter_ << 1);
      cnt_out_ = true;
    }
  }
  const bool flag = (sdr_delay_ & SdrIrq0) != 0;
  sdr_delay_ |= feed;
  sdr_delay_ <<= 1;
  sdr_delay_ &= ~SdrClear;
  if (cnt_out_) {
    sdr_delay_ |= SdrCnt0;
  }
  return flag;
}

void Cia6526::serial_input(bool cnt, bool sp) {
  if (!(cra_ & 0x40) && cnt && !cnt_in_) {
    serial_input_byte_ = static_cast<std::uint8_t>((serial_input_byte_ << 1) | (sp ? 1 : 0));
    if (++serial_input_bits_ == 8) {
      sdr_ = serial_input_byte_;
      serial_input_bits_ = 0;
      sdr_irq(delay_);
    }
  }
  cnt_in_ = cnt;
}

void Cia6526::sdr_irq(std::uint64_t& delay) {
  icr_ |= 0x08;
  if ((imr_ & 0x08) != 0) {
    trigger_timer_irq(delay);
  }
}

// CRA's serial direction changing (VICE's strange_extra_sdr_flags, from bug 1219's measurements): a byte part
// shifted can still raise the flag, and an output that ends mid-bit finishes it when the direction comes back.
void Cia6526::sdr_direction_change(std::uint8_t cra) {
  serial_input_bits_ = 0;
  sp_out_ = true;
  bool scheduled = false;
  if ((sr_bits_ > 1 && sr_bits_ < 15) || (sr_bits_ == 15 && (sdr_delay_ & SdrCnt2) == 0)) {
    sdr_delay_ |= SdrIrq2;
    scheduled = true;
  }
  if ((cra & 0x40) == 0) {
    // output to input
    const std::uint32_t wanted = SdrCnt1 | SdrCnt2;
    bool force = (sdr_delay_ & wanted) != wanted;
    if (!force && sr_bits_ != 2 && (sdr_delay_ & SdrToggleCnt2) == 0 && (sdr_delay_ & SdrToggleCnt1) == 0 &&
        (sdr_delay_ & SdrToggleCnt0) != 0) {
      force = true;
    }
    sdr_force_finish_ = force;
  } else {
    // input to output
    if (!cnt_out_ && sr_bits_ != 0) {
      shifter_ = static_cast<std::uint16_t>(shifter_ << 1);
    }
    if (sdr_force_finish_) {
      sdr_delay_ |= SdrIrq2;
      scheduled = true;
      sdr_force_finish_ = false;
    }
  }
  sr_bits_ = 0;
  sdr_valid_ = false;
  sdr_delay_ &= ~(SdrToggleCnt2 | SdrToggleCnt1 | SdrToggleCnt0 | SdrToggleCntM1 | SdrNoggleCnt2 | SdrNoggleCnt1 |
                  SdrNoggleCnt0 | SdrNoggleCntM1);
  cnt_out_ = true;
  if (scheduled && sdr_cycle()) {
    sdr_irq(delay_);
  }
}

void Cia6526::tick() {
  std::uint64_t delay = delay_;

  // ---- timer A: (1) count, (2) underflow, (3) one-shot stop, (4) reload ----
  if ((delay & CountA3) != 0) {
    --counter_a_;
  }
  const bool timer_a_out = counter_a_ == 0 && (delay & CountA2) != 0;
  if (timer_a_out) {
    icr_ack_ &= static_cast<std::uint8_t>(~0x01);
    if (((delay | feed_) & OneShotA0) != 0) {
      cra_ &= static_cast<std::uint8_t>(~0x01);
      delay &= ~(CountA2 | CountA1 | CountA0);
      feed_ &= ~CountA0;
    }
    // timer B counting A's underflows (with CNT, which the C64 holds high)
    if ((crb_ & 0x61) == 0x41 || (crb_ & 0x61) == 0x61) {
      delay |= CountB1;
    }
    delay |= LoadA1;
  }
  if ((delay & LoadA1) != 0) {
    counter_a_ = latch_a_;
    delay &= ~CountA2;
  }

  // ---- timer B ----
  if ((delay & CountB3) != 0) {
    --counter_b_;
  }
  const bool timer_b_out = counter_b_ == 0 && (delay & CountB2) != 0;
  if (timer_b_out) {
    icr_ack_ &= static_cast<std::uint8_t>(~0x02);
    if (((delay | feed_) & OneShotB0) != 0) {
      crb_ &= static_cast<std::uint8_t>(~0x01);
      delay &= ~(CountB2 | CountB1 | CountB0);
      feed_ &= ~CountB0;
    }
    delay |= LoadB1;
  }
  if ((delay & LoadB1) != 0) {
    counter_b_ = latch_b_;
    delay &= ~CountB2;
  }

  // ---- the serial register (output mode): timer A's underflow toggles CNT about 1.5 cycles on ----
  if (timer_a_out && (cra_ & 0x40) != 0 && (sr_bits_ != 0 || sdr_valid_)) {
    // (pulses too close together, an underflow in the cycle before: it can't be seen as a transition)
    // (VICE's TOGGLE_CNT1 at its underflow clock, checking TOGGLE_CNT0: a stage earlier here, where timer A's
    // underflow is seen a cycle sooner than VICE's, so the cycle before's event is at stage 1; found against
    // VICE's cia-sdr tests, and its cia-sdr-icr tests at timer A 0 and 1)
    sdr_delay_ |= (sdr_delay_ & (SdrToggleCnt1 | SdrNoggleCnt1)) != 0 ? SdrNoggleCnt2 : SdrToggleCnt2;
  }
  const bool sdr_flag = sdr_active() && sdr_cycle();

  // ---- underflows on PB6 and PB7: a one-cycle pulse, or a toggle ----
  if (timer_a_out) {
    pb67_toggle_ ^= 0x40;
    if ((cra_ & 0x02) != 0) {
      if ((cra_ & 0x04) == 0) {
        pb67_timer_out_ |= 0x40;
        delay |= PB6Low0;
        delay &= ~PB6Low1;
      } else {
        pb67_timer_out_ ^= 0x40;
      }
    }
  }
  if (timer_b_out) {
    pb67_toggle_ ^= 0x80;
    if ((crb_ & 0x02) != 0) {
      if ((crb_ & 0x04) == 0) {
        pb67_timer_out_ |= 0x80;
        delay |= PB7Low0;
        delay &= ~PB7Low1;
      } else {
        pb67_timer_out_ ^= 0x80;
      }
    }
  }
  if ((delay & PB6Low1) != 0) {
    pb67_timer_out_ &= static_cast<std::uint8_t>(~0x40);
  }
  if ((delay & PB7Low1) != 0) {
    pb67_timer_out_ &= static_cast<std::uint8_t>(~0x80);
  }

  // ---- the interrupt logic ----
  if (timer_a_out) {
    icr_ |= 0x01;
  }
  if (timer_b_out) {
    // the 6526's timer B bug: an underflow in the cycle the ICR is read doesn't show in bit 1
    if (!((delay & ReadIcr0) != 0 && model_ == Model::Mos6526)) {
      icr_ |= 0x02;
    }
  }
  if ((timer_a_out && (imr_ & 0x01) != 0) || (timer_b_out && (imr_ & 0x02) != 0)) {
    trigger_timer_irq(delay);
  }
  if ((delay & TodInt0) != 0) {
    icr_ |= 0x04;
    if ((imr_ & 0x04) != 0) {
      delay |= SetInt0 | SetIcr0;
    }
  }
  if (sdr_flag) {
    sdr_irq(delay);
  }
  if ((delay & FlagInt0) != 0) {
    icr_ |= 0x10;
    if ((imr_ & 0x10) != 0) {
      delay |= SetInt0 | SetIcr0;
    }
  }
  if ((delay & (ClearIcr1 | AckIcr1 | SetIcr1 | SetInt1 | ClearInt0)) != 0) {
    if ((delay & ClearIcr1) != 0) {
      icr_ &= 0x7F;
    }
    if ((delay & AckIcr1) != 0) {
      icr_ &= static_cast<std::uint8_t>(~icr_ack_);
    }
    if ((delay & SetIcr1) != 0) {
      icr_ |= 0x80;
    }
    if ((delay & SetInt1) != 0) {
      int_ = false;
    }
    if ((delay & ClearInt0) != 0) {
      int_ = true;
    }
  }

  delay_ = ((delay << 1) & DelayMask) | feed_;
}

std::uint8_t Cia6526::port_b_driven() const {
  auto v = static_cast<std::uint8_t>(prb_ | ~ddrb_);
  if ((pb67_timer_mode_ & 0x40) != 0) {
    v = static_cast<std::uint8_t>((v & ~0x40) | (pb67_timer_out_ & 0x40));
  }
  if ((pb67_timer_mode_ & 0x80) != 0) {
    v = static_cast<std::uint8_t>((v & ~0x80) | (pb67_timer_out_ & 0x80));
  }
  return v;
}

std::uint8_t Cia6526::port_a() const { return static_cast<std::uint8_t>(port_a_driven() & ext_a_); }
std::uint8_t Cia6526::port_b() const { return static_cast<std::uint8_t>(port_b_driven() & ext_b_); }

void Cia6526::flag_falling_edge() { delay_ |= FlagInt0; }

std::uint8_t Cia6526::read(int reg) {
  switch (reg & 0x0F) {
    case 0x01:
      pc_pulse_ = true;
      return port_b();
    case 0x08: {
      const std::uint8_t v = tod_frozen_ ? latched_.tenth : tod_.tenth;
      tod_frozen_ = false;
      return v;
    }
    case 0x0B:
      if (!tod_frozen_) {
        latched_ = tod_;
        tod_frozen_ = true;
      }
      return latched_.hour;
    case 0x0D: {
      // the 8521 shows bit 7 at once when an interrupt is on its way
      if ((delay_ & SetInt1) != 0 && (icr_ & 0x1F) != 0 && model_ == Model::Mos8521) {
        icr_ |= 0x80;
      }
      const std::uint8_t result = icr_;
      if (!int_) {
        delay_ |= ClearInt0;
      }
      // a read drops the interrupts on their way
      delay_ &= ~(SetInt0 | SetInt1);
      if (model_ == Model::Mos8521) {
        delay_ |= ClearIcr0 | AckIcr0;
        icr_ack_ = icr_;
      } else {
        delay_ |= ClearIcr0;
        icr_ &= 0x80;
      }
      delay_ |= ReadIcr0;
      return result;
    }
    default:
      return peek(reg);
  }
}

std::uint8_t Cia6526::peek(int reg) const {
  switch (reg & 0x0F) {
    case 0x00:
      return port_a();
    case 0x01:
      return port_b();
    case 0x02:
      return ddra_;
    case 0x03:
      return ddrb_;
    case 0x04:
      return static_cast<std::uint8_t>(counter_a_);
    case 0x05:
      return static_cast<std::uint8_t>(counter_a_ >> 8);
    case 0x06:
      return static_cast<std::uint8_t>(counter_b_);
    case 0x07:
      return static_cast<std::uint8_t>(counter_b_ >> 8);
    case 0x08:
      return tod_frozen_ ? latched_.tenth : tod_.tenth;
    case 0x09:
      return tod_frozen_ ? latched_.sec : tod_.sec;
    case 0x0A:
      return tod_frozen_ ? latched_.min : tod_.min;
    case 0x0B:
      return tod_frozen_ ? latched_.hour : tod_.hour;
    case 0x0C:
      return sdr_;
    case 0x0D:
      return icr_;
    case 0x0E:
      return static_cast<std::uint8_t>(cra_ & ~0x10);
    default:
      return static_cast<std::uint8_t>(crb_ & ~0x10);
  }
}

void Cia6526::write(int reg, std::uint8_t value) {
  switch (reg & 0x0F) {
    case 0x00:
      pra_ = value;
      return;
    case 0x01:
      prb_ = value;
      pc_pulse_ = true;
      return;
    case 0x02:
      ddra_ = value;
      return;
    case 0x03:
      ddrb_ = value;
      return;
    case 0x04:
      latch_a_ = static_cast<std::uint16_t>((latch_a_ & 0xFF00) | value);
      if ((delay_ & LoadA2) != 0) {
        counter_a_ = static_cast<std::uint16_t>((counter_a_ & 0xFF00) | value);
      }
      return;
    case 0x05:
      latch_a_ = static_cast<std::uint16_t>((latch_a_ & 0x00FF) | value << 8);
      if ((delay_ & LoadA2) != 0) {
        counter_a_ = static_cast<std::uint16_t>((counter_a_ & 0x00FF) | value << 8);
      }
      // a stopped timer loads its latch
      if ((cra_ & 0x01) == 0) {
        delay_ |= LoadA0;
      }
      return;
    case 0x06:
      latch_b_ = static_cast<std::uint16_t>((latch_b_ & 0xFF00) | value);
      if ((delay_ & LoadB2) != 0) {
        counter_b_ = static_cast<std::uint16_t>((counter_b_ & 0xFF00) | value);
      }
      return;
    case 0x07:
      latch_b_ = static_cast<std::uint16_t>((latch_b_ & 0x00FF) | value << 8);
      if ((delay_ & LoadB2) != 0) {
        counter_b_ = static_cast<std::uint16_t>((counter_b_ & 0x00FF) | value << 8);
      }
      if ((crb_ & 0x01) == 0) {
        delay_ |= LoadB0;
      }
      return;
    case 0x08:
      if ((crb_ & 0x80) != 0) {
        alarm_.tenth = value & 0x0F;
      } else {
        tod_.tenth = value & 0x0F;
        // writing the tenths starts the clock
        if (tod_stopped_) {
          tod_stopped_ = false;
          tod_divider_ = 0;
        }
      }
      tod_check_alarm();
      return;
    case 0x09:
      if ((crb_ & 0x80) != 0) {
        alarm_.sec = value & 0x7F;
      } else {
        tod_.sec = value & 0x7F;
      }
      tod_check_alarm();
      return;
    case 0x0A:
      if ((crb_ & 0x80) != 0) {
        alarm_.min = value & 0x7F;
      } else {
        tod_.min = value & 0x7F;
      }
      tod_check_alarm();
      return;
    case 0x0B:
      value &= 0x9F;
      if ((crb_ & 0x80) != 0) {
        alarm_.hour = value;
      } else {
        // writing 12 flips AM and PM (the chip's own quirk); writing the hours stops the clock
        if ((value & 0x1F) == 0x12) {
          value ^= 0x80;
        }
        tod_.hour = value;
        tod_stopped_ = true;
      }
      tod_check_alarm();
      return;
    case 0x0C:
      sdr_ = value;
      if ((cra_ & 0x40) != 0) {
        // taken into the shifter two cycles on (the line runs for this cycle too, as VICE's alarm does)
        sdr_delay_ |= SdrSet1;
        if (sdr_cycle()) {
          sdr_irq(delay_);
        }
      }
      return;
    case 0x0D:
      if ((value & 0x80) != 0) {
        imr_ |= value & 0x1F;
      } else {
        imr_ &= static_cast<std::uint8_t>(~(value & 0x1F));
      }
      // an enabled source already flagged raises INT a cycle on
      if ((imr_ & icr_ & 0x1F) != 0 && int_) {
        if (model_ == Model::Mos8521) {
          if ((delay_ & ReadIcr1) == 0) {
            delay_ |= SetInt1 | SetIcr1;
          }
        } else {
          delay_ |= SetInt0 | SetIcr0;
        }
      } else if ((delay_ & ClearIcr2) != 0) {
        // a write in the cycle after an ICR read drops the interrupt on its way (Hoxs64's finding,
        // VICE's dd0dtest)
        if (model_ == Model::Mos6526) {
          delay_ &= ~(SetInt1 | SetIcr1);
        }
      }
      return;
    case 0x0E:
      if ((value & 0x01) != 0) {
        delay_ |= CountA1 | CountA0;
        feed_ |= CountA0;
        if ((cra_ & 0x01) == 0) {
          pb67_toggle_ |= 0x40;  // the toggle goes high on a start
        }
      } else {
        delay_ &= ~(CountA1 | CountA0);
        feed_ &= ~CountA0;
      }
      if ((value & 0x02) != 0) {
        pb67_timer_mode_ |= 0x40;
        if ((value & 0x04) == 0) {
          // (VirtualC64 tests PB7's pulse here; PB6's own is meant)
          if ((delay_ & PB6Low1) == 0) {
            pb67_timer_out_ &= static_cast<std::uint8_t>(~0x40);
          } else {
            pb67_timer_out_ |= 0x40;
          }
        } else {
          pb67_timer_out_ = static_cast<std::uint8_t>((pb67_timer_out_ & ~0x40) | (pb67_toggle_ & 0x40));
        }
      } else {
        pb67_timer_mode_ &= static_cast<std::uint8_t>(~0x40);
      }
      if ((value & 0x08) != 0) {
        feed_ |= OneShotA0;
      } else {
        feed_ &= ~OneShotA0;
      }
      if ((value & 0x10) != 0) {
        delay_ |= LoadA0;
      }
      // counting CNT's edges: the C64 never pulses CNT, so the timer stands
      if ((value & 0x20) != 0) {
        delay_ &= ~(CountA1 | CountA0);
        feed_ &= ~CountA0;
      }
      if (((value ^ cra_) & 0x40) != 0) {
        // the serial direction changes: the shift register stops (with VICE's extra flags)
        sdr_direction_change(value);
      }
      cra_ = value;
      return;
    default:
      if ((value & 0x01) != 0) {
        delay_ |= CountB1 | CountB0;
        feed_ |= CountB0;
        if ((crb_ & 0x01) == 0) {
          pb67_toggle_ |= 0x80;
        }
      } else {
        delay_ &= ~(CountB1 | CountB0);
        feed_ &= ~CountB0;
      }
      if ((value & 0x02) != 0) {
        pb67_timer_mode_ |= 0x80;
        if ((value & 0x04) == 0) {
          if ((delay_ & PB7Low1) == 0) {
            pb67_timer_out_ &= static_cast<std::uint8_t>(~0x80);
          } else {
            pb67_timer_out_ |= 0x80;
          }
        } else {
          pb67_timer_out_ = static_cast<std::uint8_t>((pb67_timer_out_ & ~0x80) | (pb67_toggle_ & 0x80));
        }
      } else {
        pb67_timer_mode_ &= static_cast<std::uint8_t>(~0x80);
      }
      if ((value & 0x08) != 0) {
        feed_ |= OneShotB0;
      } else {
        feed_ &= ~OneShotB0;
      }
      if ((value & 0x10) != 0) {
        delay_ |= LoadB0;
      }
      // counting CNT, or timer A's underflows: not the Phi2 clock
      if ((value & 0x60) != 0) {
        delay_ &= ~(CountB1 | CountB0);
        feed_ &= ~CountB0;
      }
      crb_ = value;
      return;
  }
}

void Cia6526::tod_pulse() {
  // The divider to 10 Hz is a ring counter of six states (VICE's model of it, from hzsync6), compared only as the
  // line ticks: equal to 4 (50 Hz, CRA bit 7) or 5 (60 Hz), the tenths count on and it starts again; else it steps,
  // wrapping after 5. So 5 or 6 ticks a tenth, and a switch to 50 Hz with the counter already at 5 waits for it to
  // wrap round. A mismatched setting runs the clock fast or slow, as on the chip. It stands still while the clock
  // is stopped (restarting clears it).
  if (tod_stopped_) {
    return;
  }
  const std::uint8_t match = (cra_ & 0x80) != 0 ? 4 : 5;
  if (tod_divider_ == match) {
    tod_divider_ = 0;
    tod_increment();
  } else if (++tod_divider_ > 5) {
    tod_divider_ = 0;
  }
}

void Cia6526::tod_increment() {
  const auto inc_bcd = [](std::uint8_t x) {
    return (x & 0x0F) == 9 ? static_cast<std::uint8_t>((x & 0xF0) + 0x10)
                           : static_cast<std::uint8_t>((x & 0xF0) | ((x + 1) & 0x0F));
  };
  if (tod_.tenth != 0x09) {
    tod_.tenth = inc_bcd(tod_.tenth) & 0x0F;
  } else {
    tod_.tenth = 0;
    if (tod_.sec != 0x59) {
      tod_.sec = inc_bcd(tod_.sec) & 0x7F;
    } else {
      tod_.sec = 0;
      if (tod_.min != 0x59) {
        tod_.min = inc_bcd(tod_.min) & 0x7F;
      } else {
        tod_.min = 0;
        auto pm = static_cast<std::uint8_t>(tod_.hour & 0x80);
        auto hr = static_cast<std::uint8_t>(tod_.hour & 0x1F);
        if (hr == 0x11) {
          pm ^= 0x80;
        }
        if (hr == 0x12) {
          hr = 0x01;
        } else if (hr == 0x09) {
          hr = 0x10;
        } else {
          hr = static_cast<std::uint8_t>((hr & 0x10) | ((hr + 1) & 0x0F));
        }
        tod_.hour = static_cast<std::uint8_t>(pm | hr);
      }
    }
  }
  tod_check_alarm();
}

void Cia6526::tod_check_alarm() {
  const bool match = tod_.value() == alarm_.value();
  if (match && !tod_matching_) {
    delay_ |= TodInt0;
  }
  tod_matching_ = match;
}

void Cia6526::sync_state(emu::StateArchive& ar) {
  ar.section("Cia6526", 3, [&] {
    ar.sync("CounterA", counter_a_);
    ar.sync("CounterB", counter_b_);
    ar.sync("LatchA", latch_a_);
    ar.sync("LatchB", latch_b_);
    ar.sync("Delay", delay_);
    ar.sync("Feed", feed_);
    ar.sync("CRA", cra_);
    ar.sync("CRB", crb_);
    ar.sync("ICR", icr_);
    ar.sync("ICRAck", icr_ack_);
    ar.sync("IMR", imr_);
    ar.sync("PB67Mode", pb67_timer_mode_);
    ar.sync("PB67Out", pb67_timer_out_);
    ar.sync("PB67Toggle", pb67_toggle_);
    ar.sync("PRA", pra_);
    ar.sync("PRB", prb_);
    ar.sync("DDRA", ddra_);
    ar.sync("DDRB", ddrb_);
    ar.sync("ExtA", ext_a_);
    ar.sync("ExtB", ext_b_);
    ar.sync("SDR", sdr_);
    ar.sync("SdrDelay", sdr_delay_);
    ar.sync("Shifter", shifter_);
    ar.sync("SrBits", sr_bits_);
    ar.sync("SdrValid", sdr_valid_);
    ar.sync("SdrForceFinish", sdr_force_finish_);
    ar.sync("CntOut", cnt_out_);
    if (ar.section_version() >= 3) {
      ar.sync("CntIn", cnt_in_);
      ar.sync("SpOut", sp_out_);
      ar.sync("SerialInputBits", serial_input_bits_);
      ar.sync("SerialInputByte", serial_input_byte_);
    } else if (ar.is_reading()) {
      cnt_in_ = sp_out_ = true;
      serial_input_bits_ = serial_input_byte_ = 0;
    }
    ar.sync("INT", int_);
    ar.sync("PC", pc_pulse_);
    ar.sync("TodTenth", tod_.tenth);
    ar.sync("TodSec", tod_.sec);
    ar.sync("TodMin", tod_.min);
    ar.sync("TodHour", tod_.hour);
    ar.sync("AlarmTenth", alarm_.tenth);
    ar.sync("AlarmSec", alarm_.sec);
    ar.sync("AlarmMin", alarm_.min);
    ar.sync("AlarmHour", alarm_.hour);
    ar.sync("LatchTenth", latched_.tenth);
    ar.sync("LatchSec", latched_.sec);
    ar.sync("LatchMin", latched_.min);
    ar.sync("LatchHour", latched_.hour);
    ar.sync("TodStopped", tod_stopped_);
    ar.sync("TodFrozen", tod_frozen_);
    ar.sync("TodMatching", tod_matching_);
    ar.sync("TodDivider", tod_divider_);
  });
}

} // namespace vitrine::devices
