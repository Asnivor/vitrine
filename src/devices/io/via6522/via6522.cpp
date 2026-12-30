// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/6522.cpp, GPL-3.0
//               and, for the shift register's shifting (opt-in): VICE (github.com/VICE-Team/svn-mirror),
//               vice/src/core/viacore.c, GPL-2.0-or-later

#include "devices/io/via6522/via6522.h"

namespace vitrine::devices {

std::uint8_t Via6522::read_irb() const {
  std::uint8_t value = b.or_ & b.ddr;
  value |= ((acr_ & 0x02) != 0 ? b.p_latch : b.p) & static_cast<std::uint8_t>(~b.ddr);
  // with T1 driving PB7, IRB reads its output
  if ((acr_ & 0x80) != 0) {
    value = static_cast<std::uint8_t>((value & 0x7F) | t1_pb7_);
  }
  return value;
}

std::uint8_t Via6522::read(int reg) {
  switch (reg & 15) {
  case 0: {  // IRB
    const std::uint8_t value = read_irb();
    ifr &= static_cast<std::uint8_t>(~kCb1);
    if ((((pcr_ >> 5) & 7) & 5) != 1) {  // not one of the independent interrupt input modes
      ifr &= static_cast<std::uint8_t>(~kCb2);
    }
    return value;
  }
  case 1: {  // IRA, with handshaking
    ifr &= static_cast<std::uint8_t>(~kCa1);
    const int ca2 = (pcr_ >> 1) & 7;
    if ((ca2 & 5) != 1) {
      // not in the independent modes, as port B and the datasheet (and beebjit); b2's port A has this
      // condition the other way round
      ifr &= static_cast<std::uint8_t>(~kCa2);
    }
    if (ca2 == kOutHandshake) {
      a.c2 = 0;
    } else if (ca2 == kOutPulse) {
      a.c2 = 0;
      a.pulse = 2;
    }
    return read_ira();
  }
  case 2: return b.ddr;
  case 3: return a.ddr;
  case 4:  // T1C-L
    if (!t1_timeout_) {
      ifr &= static_cast<std::uint8_t>(~kT1);
    }
    return static_cast<std::uint8_t>(t1_);
  case 5: return static_cast<std::uint8_t>(t1_ >> 8);
  case 6: return t1ll_;
  case 7: return t1lh_;
  case 8:  // T2C-L
    if (!t2_timeout_) {
      ifr &= static_cast<std::uint8_t>(~kT2);
    }
    return static_cast<std::uint8_t>(t2_);
  case 9: return static_cast<std::uint8_t>(t2_ >> 8);
  case 10:
    if (shift_register_) {
      ifr &= static_cast<std::uint8_t>(~kSr);
      setup_shifting();
    }
    return sr_;
  case 11: return acr_;
  case 12: return pcr_;
  case 13: return peek(13);
  case 14: return static_cast<std::uint8_t>(ier | 0x80);
  default: return read_ira();  // IRA without handshaking
  }
}

std::uint8_t Via6522::peek(int reg) const {
  switch (reg & 15) {
  case 0: return read_irb();
  case 1:
  case 15: return read_ira();
  case 2: return b.ddr;
  case 3: return a.ddr;
  case 4: return static_cast<std::uint8_t>(t1_);
  case 5: return static_cast<std::uint8_t>(t1_ >> 8);
  case 6: return t1ll_;
  case 7: return t1lh_;
  case 8: return static_cast<std::uint8_t>(t2_);
  case 9: return static_cast<std::uint8_t>(t2_ >> 8);
  case 10: return sr_;
  case 11: return acr_;
  case 12: return pcr_;
  case 13: return static_cast<std::uint8_t>((ifr & 0x7F) | ((ier & ifr & 0x7F) != 0 ? 0x80 : 0));
  default: return static_cast<std::uint8_t>(ier | 0x80);
  }
}

void Via6522::write(int reg, std::uint8_t value) {
  switch (reg & 15) {
  case 0: {  // ORB
    b.or_ = value;
    ifr &= static_cast<std::uint8_t>(~kCb1);
    const int cb2 = (pcr_ >> 5) & 7;
    if ((cb2 & 5) != 1) {
      ifr &= static_cast<std::uint8_t>(~kCb2);
    }
    if (cb2 == kOutHandshake) {
      b.c2 = 0;
    } else if (cb2 == kOutPulse) {
      b.c2 = 0;
      b.pulse = 2;
    }
    break;
  }
  case 1: {  // ORA, with handshaking
    ifr &= static_cast<std::uint8_t>(~kCa1);
    const int ca2 = (pcr_ >> 1) & 7;
    if ((ca2 & 5) != 1) {
      ifr &= static_cast<std::uint8_t>(~kCa2);
    }
    if (ca2 == kOutHandshake) {
      a.c2 = 0;
    } else if (ca2 == kOutPulse) {
      a.c2 = 0;
      a.pulse = 2;
    }
    a.or_ = value;
    break;
  }
  case 2: b.ddr = value; break;
  case 3: a.ddr = value; break;
  case 4:
  case 6: t1ll_ = value; break;
  case 5:  // T1C-H: load and start
    if (!t1_timeout_) {
      ifr &= static_cast<std::uint8_t>(~kT1);
    }
    t1lh_ = value;
    t1_pending_ = true;
    t1_reload_ = true;
    t1_pb7_ = 0;
    break;
  case 7:  // T1L-H: clears the flag too (b2's V.TIMERS; Skirmish needs it)
    if (!t1_timeout_) {
      ifr &= static_cast<std::uint8_t>(~kT1);
    }
    t1lh_ = value;
    break;
  case 8: t2ll_ = value; break;
  case 9:
    if (!t2_timeout_) {
      ifr &= static_cast<std::uint8_t>(~kT2);
    }
    t2lh_ = value;
    t2_pending_ = true;
    t2_reload_ = true;
    break;
  case 10:
    sr_ = value;
    if (shift_register_) {
      ifr &= static_cast<std::uint8_t>(~kSr);
      setup_shifting();
    }
    break;
  case 11:
    if (pb7_on_acr_ && (value & 0x80) != 0 && (acr_ & 0x80) == 0) {
      t1_pb7_ = 0x80;  // T1's output comes onto PB7 high
    }
    acr_ = value;
    if (t1_timeout_ && (acr_ & 0x40) == 0) {
      t1_pending_ = false;
    }
    break;
  case 12: pcr_ = value; break;
  case 13: ifr &= static_cast<std::uint8_t>(~value); break;
  case 14:
    if ((value & 0x80) != 0) {
      ier |= value;
    } else {
      ier &= static_cast<std::uint8_t>(~value);
    }
    ier &= 0x7F;
    break;
  default: a.or_ = value; break;  // ORA without handshaking
  }
}

int Via6522::quiet_cycles() const {
  const auto still = [](const Port& port) {
    return port.c1 != 0 && port.old_c1 != 0 && port.c2 == port.old_c2 && port.pulse == 0;
  };
  constexpr int kCountPulses = 0x20;
  if (t1_reload_ || t1_timeout_ || t2_reload_ || t2_timeout_ || shift_register_ || (acr_ & kCountPulses) != 0 ||
      !still(a) || !still(b)) {
    return 0;
  }
  return t1_ < t2_ ? t1_ : t2_;
}

int Via6522::held_cycles() const {
  constexpr int kCountPulses = 0x20;
  constexpr int kDrivesCx2 = 8;
  const auto still = [](const Port& port, int control) {
    return port.pulse == 0 && ((control & kDrivesCx2) == 0 || port.c2 == port.old_c2);
  };
  if (t1_reload_ || t1_timeout_ || t2_reload_ || t2_timeout_ || (acr_ & kCountPulses) != 0 || !still(a, pcr_) ||
      !still(b, pcr_ >> 4)) {
    return 0;
  }
  if (shift_register_) {
    // off, or waiting for CB1: the other modes shift by themselves
    const int mode = (acr_ >> 2) & 7;
    const bool waits = mode == 0 || mode == 3 || mode == 7;
    if (!waits || sr_t2_shift_ || t2_reload_low_) {
      return 0;
    }
  }
  return t1_ < t2_ ? t1_ : t2_;
}

bool Via6522::phi2_leading() {
  if (t1_timeout_) {
    t1_pending_ = (acr_ & 0x40) != 0;
    ifr |= kT1;
    t1_pb7_ ^= 0x80;
  }
  if (t2_timeout_) {
    t2_pending_ = false;
    ifr |= kT2;
  }
  if ((acr_ & 0x20) != 0) {
    t2_count_ = ((old_pb_ & 0x40) & ~(b.p & 0x40)) != 0;
    old_pb_ = b.p;
  } else {
    t2_count_ = true;
  }
  return irq();
}

bool Via6522::phi2_trailing() {
  if (shift_register_ && external_shift_clock_ && b.c1 != b.old_c1) {
    shift_on_cb1(b.c1 == 0, b.c1 != 0, b.c2 != 0);
  }
  tick_control(a, (acr_ & 0x01) != 0, pcr_, kCa2);
  tick_control(b, (acr_ & 0x02) != 0, pcr_ >> 4, kCb2);
  if (shift_register_) {
    // the shift a cycle after T2's low byte reloaded (the T2 modes)
    if (sr_t2_shift_) {
      sr_t2_shift_ = false;
      shift();
    }
    // the phi2 modes: a half-bit every cycle
    const int mode = (acr_ >> 2) & 7;
    if (mode == 2 || mode == 6) {
      if (sr_phi2_delay_ > 0) {
        --sr_phi2_delay_;
      } else {
        shift();
      }
    }
    if ((acr_ & 0x10) != 0 && ((acr_ & 0x1C) != 0x1C || external_shift_clock_)) {
      b.c2 = sr_cb2_;  // shifting out: CB2 is the register's
    }
  }

  t1_timeout_ = false;
  if (t1_reload_) {
    t1_ = static_cast<std::uint16_t>(t1ll_ | (t1lh_ << 8));
    t1_reload_ = false;
  } else {
    --t1_;
    t1_reload_ = t1_ == 0xFFFF;
    t1_timeout_ = t1_pending_ && t1_reload_;
  }

  t2_timeout_ = false;
  if (t2_reload_) {
    t2_ = static_cast<std::uint16_t>(t2ll_ | (t2lh_ << 8));
    t2_reload_ = false;
  } else if (shift_register_ && t2_reload_low_) {
    // the T2 shift modes: the low byte reloads from the latch a cycle after it ran out (a period of the latch + 2),
    // and the shift register shifts the cycle after that
    t2_reload_low_ = false;
    t2_ = static_cast<std::uint16_t>((t2_ & 0xFF00) | t2ll_);
    const int mode = (acr_ >> 2) & 7;
    sr_t2_shift_ = mode == 1 || mode == 4 || mode == 5;
  } else if (t2_count_) {
    if (shift_register_ && t2_eight_bit() && (t2_ & 0xFF) == 0 && (acr_ & 0x20) == 0) {
      t2_reload_low_ = true;
    }
    --t2_;
    // (in the shift register's T2 modes the high byte counts the low byte's runs, and the interrupt comes as the
    // counter reaches 0000, a cycle before it would show FFFF: VICE's viavarious via20 and via21)
    t2_timeout_ = t2_pending_ && t2_ == (shift_register_ && t2_eight_bit() ? 0x0000 : 0xFFFF);
  }
  return irq();
}

// After VICE's viacore.c (setup_shifting): a read or write of SR starts a byte (the free-running mode carries on).
void Via6522::setup_shifting() {
  switch ((acr_ >> 2) & 7) {
    case 1: case 3: case 5: case 7:
      if (sr_state_ == 16 || (external_shift_clock_ && (acr_ & 0x0C) == 0x0C)) {
        sr_state_ = 0;  // (under CB1 an access always starts the count of eight again)
      }
      break;
    case 2: case 6:
      if (sr_state_ == 16) {
        sr_state_ = 0;
        sr_phi2_delay_ = 1;
      }
      break;
    case 4:
      sr_state_ &= 0x0F;
      break;
    default:
      break;
  }
}

// A shift clock's half (VICE's do_shiftregister): on an even half CB1 falls and, shifting out, the top bit goes out
// on CB2 and round to the bottom; on an odd half CB1 rises and, shifting in, CB2 comes in at the bottom. After 16
// halves the SR flag is set (the free-running mode starts again instead).
void Via6522::shift() {
  if (sr_state_ >= 16) {
    return;
  }
  const bool out = (acr_ & 0x10) != 0;
  if ((sr_state_ & 1) == 0) {
    if (out) {
      const auto bit = static_cast<std::uint8_t>(sr_ >> 7);
      sr_ = static_cast<std::uint8_t>((sr_ << 1) | bit);
      sr_cb2_ = bit;
    }
  } else if (!out) {
    sr_ = static_cast<std::uint8_t>((sr_ << 1) | (b.c2 != 0 ? 1 : 0));
  }
  if (++sr_state_ == 16) {
    if ((acr_ & 0x1C) == 0x10) {
      sr_state_ = 0;
    } else {
      ifr |= kSr;
    }
  }
}

// Modes 011 and 111: CB1 is the clock (Rockwell's R6522 data sheet, "Shift in/out under control of external clock").
// The counter only says when eight have gone by: the register keeps shifting.
// It counts whole clocks, so the interrupt comes as CB1 rises for the eighth time, whichever way the bits go.
void Via6522::shift_on_cb1(bool falling, bool rising, bool cb2) {
  const int mode = (acr_ >> 2) & 7;
  if (mode == 7 && falling) {
    const auto bit = static_cast<std::uint8_t>(sr_ >> 7);
    sr_ = static_cast<std::uint8_t>((sr_ << 1) | bit);
    sr_cb2_ = bit;
  } else if (mode == 3 && rising) {
    sr_ = static_cast<std::uint8_t>((sr_ << 1) | (cb2 ? 1 : 0));
  }
  if (!rising || (mode != 3 && mode != 7)) {
    return;
  }
  if (sr_state_ >= 16) {
    sr_state_ = 0;
  }
  sr_state_ = static_cast<std::uint8_t>(sr_state_ + 2);
  if (sr_state_ == 16) {
    ifr |= kSr;
  }
}

void Via6522::tick_control(Port& port, bool latching, int pcr_bits, std::uint8_t cx2_mask) {
  // Cx1: the active edge (PCR bit 0: rising) sets its flag and latches the port
  bool active_edge = false;
  {
    const std::uint8_t old_c1 = port.old_c1;
    port.old_c1 = port.c1;
    const int code = (port.c1 | (old_c1 << 1) | (pcr_bits << 2)) & 7;
    if (code == 2 || code == 5) {
      active_edge = true;
      ifr |= static_cast<std::uint8_t>(cx2_mask << 1);
      if (latching) {
        port.p_latch = port.p;
      }
    }
  }
  // Cx2
  {
    const std::uint8_t old_c2 = port.old_c2;
    port.old_c2 = port.c2;
    switch ((pcr_bits >> 1) & 7) {
    case kInIndNeg:
    case kInNeg:
      if (old_c2 != 0 && port.c2 == 0) {
        ifr |= cx2_mask;
      }
      port.c2 = 1;
      break;
    case kInIndPos:
    case kInPos:
      if (old_c2 == 0 && port.c2 != 0) {
        ifr |= cx2_mask;
      }
      port.c2 = 1;
      break;
    case kOutPulse:
      if (port.pulse > 0) {
        --port.pulse;
        if (port.pulse == 0) {
          port.c2 = 1;
        }
      }
      break;
    case kOutHigh: port.c2 = 1; break;
    case kOutLow: port.c2 = 0; break;
    case kOutHandshake:
      if (edge_handshake_ ? active_edge : port.c1 == 0) {
        port.c2 = 1;  // data taken: not data ready
      }
      break;
    default: break;
    }
  }
  // Cx1 is always an input, pulled high until the machine says otherwise
  port.c1 = 1;
  port.p = static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
}

void Via6522::sync_state(emu::StateArchive& ar) {
  ar.section("Via6522", 2, [&] {
    for (Port* port : {&a, &b}) {
      ar.sync("or", port->or_);
      ar.sync("ddr", port->ddr);
      ar.sync("p", port->p);
      ar.sync("p_latch", port->p_latch);
      ar.sync("c1", port->c1);
      ar.sync("old_c1", port->old_c1);
      ar.sync("c2", port->c2);
      ar.sync("old_c2", port->old_c2);
      ar.sync("pulse", port->pulse);
    }
    ar.sync("ifr", ifr);
    ar.sync("ier", ier);
    ar.sync("t1ll", t1ll_);
    ar.sync("t1lh", t1lh_);
    ar.sync("t2ll", t2ll_);
    ar.sync("t2lh", t2lh_);
    ar.sync("sr", sr_);
    ar.sync("acr", acr_);
    ar.sync("pcr", pcr_);
    ar.sync("t1", t1_);
    ar.sync("t2", t2_);
    ar.sync("t1_reload", t1_reload_);
    ar.sync("t1_pending", t1_pending_);
    ar.sync("t1_timeout", t1_timeout_);
    ar.sync("t2_reload", t2_reload_);
    ar.sync("t2_pending", t2_pending_);
    ar.sync("t2_timeout", t2_timeout_);
    ar.sync("t2_count", t2_count_);
    ar.sync("t1_pb7", t1_pb7_);
    ar.sync("old_pb", old_pb_);
    if (ar.section_version() >= 2) {
      ar.sync("sr_state", sr_state_);
      ar.sync("sr_phi2_delay", sr_phi2_delay_);
      ar.sync("t2_reload_low", t2_reload_low_);
      ar.sync("sr_t2_shift", sr_t2_shift_);
      ar.sync("sr_cb2", sr_cb2_);
    }
  });
}

} // namespace vitrine::devices
