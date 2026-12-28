// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, mc6850.c, GPL-3.0

#include "devices/io/mc6850/mc6850.h"

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kDivider64 = 0x02;
constexpr std::uint8_t kEightBits = 0x10;
constexpr std::uint8_t kTcbMask = 0x60;
constexpr std::uint8_t kRtsAndTie = 0x20;
constexpr std::uint8_t kNoRtsNoTie = 0x40;
constexpr std::uint8_t kRie = 0x80;

} // namespace

void Mc6850::power_on() {
  dcd_ = false;
  status_ = 0;
  reset();
}

void Mc6850::reset() {
  const bool cts = (status_ & kCts) != 0;
  receive_ = transmit_ = 0;
  state_ = kNeedStart;
  clear_receive_state();
  sr_overflow_ = false;
  status_ = kTdre;
  control_ = 0;
  // a reset can't change the lines: their status bits stay
  if (dcd_) {
    status_ |= kDcd;
  }
  if (cts) {
    status_ |= kCts;
  }
  update();
}

void Mc6850::clear_receive_state() {
  sr_ = 0;
  sr_count_ = 0;
  parity_ = false;
  divide_counter_ = 0;
  sr_parity_error_ = sr_framing_error_ = false;
}

void Mc6850::update() {
  bool fire = false;
  if ((control_ & kTcbMask) == kRtsAndTie) {
    fire = (status_ & kTdre) != 0 && (status_ & kCts) == 0;
  }
  if ((control_ & kRie) != 0) {
    fire = fire || (status_ & (kRdrf | kDcd | kOvrn)) != 0;
  }
  status_ = static_cast<std::uint8_t>((status_ & ~kIrq) | (fire ? kIrq : 0));
  std::uint8_t r = status_;
  if ((status_ & kCts) != 0) {
    r &= static_cast<std::uint8_t>(~kTdre);  // CTS high inhibits TDRE
  }
  if (dcd_) {
    r |= kDcd;  // unlatched, DCD follows the line
  }
  status_for_read_ = r;
}

void Mc6850::set_dcd(bool on) {
  if (on && !dcd_) {
    status_ |= kDcd;  // the rising edge is latched
  }
  dcd_ = on;
  update();
}

void Mc6850::set_cts(bool on) {
  status_ = static_cast<std::uint8_t>((status_ & ~kCts) | (on ? kCts : 0));
  update();
}

bool Mc6850::rts() const {
  if ((control_ & kTcbMask) == kNoRtsNoTie) {
    return false;
  }
  return (status_ & kRdrf) == 0;
}

bool Mc6850::deliver(std::uint8_t byte) {
  if ((status_ & kRdrf) != 0) {
    return false;
  }
  status_ = static_cast<std::uint8_t>((status_ | kRdrf) & ~(kFe | kPe));
  receive_ = byte;
  update();
  return true;
}

void Mc6850::receive_bit(bool bit) {
  if ((control_ & 0x03) == kDivider64) {
    // At /64 there are four looks at each bit. The start bit's fall sets the time: it counts once it has lasted for two
    // of them, and from there every fourth is well inside a bit (MC6850 data sheet, "Receive").
    if (state_ == kNeedStart) {
      divide_counter_ = bit ? 0 : divide_counter_ + 1;
      if (divide_counter_ < 2) {
        return;
      }
      divide_counter_ = 0;
    } else {
      divide_counter_ = (divide_counter_ + 1) & 3;
      if (divide_counter_ != 0) {
        return;
      }
    }
  }
  switch (state_) {
  case kNeedStart:
    if (!bit) {
      state_ = kNeedData;
    }
    break;
  case kNeedData:
    if (bit) {
      sr_ = static_cast<std::uint8_t>(sr_ | (1 << sr_count_));
      parity_ = !parity_;
    }
    ++sr_count_;
    if ((control_ & kEightBits) != 0) {
      if (sr_count_ == 8) {
        state_ = (control_ & 0x08) != 0 ? kNeedParity : kNeedStop;
      }
    } else if (sr_count_ == 7) {
      state_ = kNeedParity;
    }
    break;
  case kNeedParity:
    if (bit) {
      parity_ = !parity_;
    }
    if (parity_ != ((control_ & 0x04) != 0)) {
      sr_parity_error_ = true;
    }
    state_ = kNeedStop;
    break;
  default: {  // the stop bit
    if (!bit) {
      sr_framing_error_ = true;
    }
    const bool parity_error = sr_parity_error_, framing_error = sr_framing_error_;
    if (!deliver(sr_)) {
      sr_overflow_ = true;  // shown once the byte before it has been read
    } else {
      if (parity_error) {
        status_ |= kPe;
      }
      if (framing_error) {
        status_ |= kFe;
      }
    }
    clear_receive_state();
    update();
    state_ = kNeedStart;
    break;
  }
  }
}

std::uint8_t Mc6850::transmit() {
  status_ |= kTdre;
  update();
  return transmit_;
}

std::uint8_t Mc6850::read(int reg) {
  if ((reg & 1) == 0) {
    return status_for_read_;
  }
  status_ &= static_cast<std::uint8_t>(~(kDcd | kOvrn));
  if (sr_overflow_) {
    sr_overflow_ = false;
    status_ |= kOvrn;  // RDRF stays
  } else {
    status_ &= static_cast<std::uint8_t>(~kRdrf);
  }
  update();
  return receive_;
}

void Mc6850::write(int reg, std::uint8_t value) {
  if ((reg & 1) == 0) {
    if ((value & 0x03) == 0x03) {
      // master reset: clears the control register too (beebjit: the Frak tape needs it)
      reset();
    } else {
      control_ = value;
    }
  } else {
    transmit_ = value;
    status_ &= static_cast<std::uint8_t>(~kTdre);
  }
  update();
}

void Mc6850::sync_state(emu::StateArchive& ar) {
  ar.section("MC6850", 1, [&] {
    ar.sync("status_for_read", status_for_read_);
    ar.sync("status", status_);
    ar.sync("control", control_);
    ar.sync("receive", receive_);
    ar.sync("transmit", transmit_);
    ar.sync("state", state_);
    ar.sync("sr", sr_);
    ar.sync("sr_count", sr_count_);
    ar.sync("parity", parity_);
    ar.sync("divide_counter", divide_counter_);
    ar.sync("sr_parity_error", sr_parity_error_);
    ar.sync("sr_framing_error", sr_framing_error_);
    ar.sync("sr_overflow", sr_overflow_);
    ar.sync("dcd", dcd_);
  });
}

} // namespace vitrine::devices
