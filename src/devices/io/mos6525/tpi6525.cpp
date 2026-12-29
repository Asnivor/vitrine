// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Peter Trauner
// Derived from: MAME @ db241df3f0 src/devices/machine/6525tpi.cpp (the 6525 TPI)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/mos6525/tpi6525.h"

namespace vitrine::devices {

namespace {

bool bit(std::uint8_t value, int n) { return ((value >> n) & 1) != 0; }

constexpr std::uint8_t kInterruptMode = 0x01;  // MC: port C is the handshake/interrupt port
constexpr std::uint8_t kPrioritized = 0x02;    // AIR returns and clears only the highest pending source
constexpr std::uint8_t kInterrupt3Rising = 0x04;
constexpr std::uint8_t kInterrupt4Rising = 0x08;
constexpr std::uint8_t kCaManualOut = 0x20;
constexpr std::uint8_t kCaManualLevel = 0x10;
constexpr std::uint8_t kCbManualOut = 0x80;
constexpr std::uint8_t kCbManualLevel = 0x40;
constexpr int kIrqBit = 5;  // AIR bit 5: the IRQ output's latch

} // namespace

void Tpi6525::reset() {
  port_a_ = ddr_a_ = in_a_ = 0;
  port_b_ = ddr_b_ = in_b_ = 0;
  port_c_ = ddr_c_ = in_c_ = 0;
  in_a_ = in_b_ = in_c_ = 0xFF;
  cr_ = 0;
  air_ = 0;
  irq_latch_ = 0;
  ca_ = cb_ = true;
}

void Tpi6525::set_interrupt() {
  if (!bit(irq_latch_, kIrqBit) && air_ != 0) {
    irq_latch_ |= static_cast<std::uint8_t>(1 << kIrqBit);
    if (out_irq) {
      out_irq(true);
    }
  }
}

void Tpi6525::clear_interrupt() {
  if (bit(irq_latch_, kIrqBit) && air_ == 0) {
    irq_latch_ &= static_cast<std::uint8_t>(~(1 << kIrqBit));
    if (out_irq) {
      out_irq(false);
    }
  }
}

void Tpi6525::update_manual_outputs() {
  if ((cr_ & kInterruptMode) == 0) {
    return;
  }
  if ((cr_ & kCaManualOut) != 0) {
    const bool level = (cr_ & kCaManualLevel) != 0;
    ca_ = level;
    if (out_ca) {
      out_ca(level);
    }
  }
  if ((cr_ & kCbManualOut) != 0) {
    const bool level = (cr_ & kCbManualLevel) != 0;
    cb_ = level;
    if (out_cb) {
      out_cb(level);
    }
  }
}

void Tpi6525::portc_line_w(int line, bool state) {
  bool active = false;
  switch (line) {
  case 0:
  case 1:
  case 2:
    active = !state && bit(in_c_, line);
    break;
  case 3:
    active = (cr_ & kInterrupt3Rising) != 0 ? (state && !bit(in_c_, line)) : (!state && bit(in_c_, line));
    break;
  case 4:
    active = (cr_ & kInterrupt4Rising) != 0 ? (state && !bit(in_c_, line)) : (!state && bit(in_c_, line));
    break;
  default:
    break;
  }
  if (state) {
    in_c_ |= static_cast<std::uint8_t>(1 << line);
  } else {
    in_c_ &= static_cast<std::uint8_t>(~(1 << line));
  }
  if ((cr_ & kInterruptMode) != 0 && active) {
    irq_latch_ |= static_cast<std::uint8_t>(1 << line);
    // The pin's DDRC bit enables its interrupt in interrupt mode.
    if (!bit(air_, line) && bit(ddr_c_, line)) {
      air_ |= static_cast<std::uint8_t>(1 << line);
      set_interrupt();
    }
  }
}

std::uint8_t Tpi6525::read(int offset) {
  std::uint8_t data = 0xFF;
  switch (offset & 7) {
  case 0: {
    data = in_a_;
    if (in_pa) {
      data &= in_pa();
    }
    data = static_cast<std::uint8_t>((data & ~ddr_a_) | (ddr_a_ & port_a_));
    break;
  }
  case 1: {
    data = in_b_;
    if (in_pb) {
      data &= in_pb();
    }
    data = static_cast<std::uint8_t>((data & ~ddr_b_) | (ddr_b_ & port_b_));
    break;
  }
  case 2:
    if ((cr_ & kInterruptMode) != 0) {
      data = irq_latch_;
    } else {
      data = in_c_;
      if (in_pc) {
        data &= in_pc();
      }
      data = static_cast<std::uint8_t>((data & ~ddr_c_) | (ddr_c_ & port_c_));
    }
    break;
  case 3: data = ddr_a_; break;
  case 4: data = ddr_b_; break;
  case 5: data = ddr_c_; break;
  case 6: data = cr_; break;
  case 7: {
    if ((cr_ & kPrioritized) != 0) {
      for (int i = 4; i >= 0; --i) {
        if (bit(air_, i)) {
          data = static_cast<std::uint8_t>(1 << i);
          break;
        }
      }
    } else {
      data = air_;
    }
    if ((cr_ & kPrioritized) != 0) {
      const std::uint8_t ack = air_ != 0 ? data : 0;
      air_ &= static_cast<std::uint8_t>(~ack);
      irq_latch_ &= static_cast<std::uint8_t>(~ack);
    } else {
      irq_latch_ &= static_cast<std::uint8_t>(~air_);
      air_ = 0;
    }
    clear_interrupt();
    if ((cr_ & kPrioritized) == 0) {
      air_ = static_cast<std::uint8_t>(irq_latch_ & ddr_c_ & 0x1F);
      set_interrupt();
    }
    break;
  }
  default: break;
  }
  return data;
}

std::uint8_t Tpi6525::peek(int offset) const {
  switch (offset & 7) {
  case 0: {
    std::uint8_t data = in_a_;
    if (in_pa) {
      data &= in_pa();
    }
    return static_cast<std::uint8_t>((data & ~ddr_a_) | (ddr_a_ & port_a_));
  }
  case 1: {
    std::uint8_t data = in_b_;
    if (in_pb) {
      data &= in_pb();
    }
    return static_cast<std::uint8_t>((data & ~ddr_b_) | (ddr_b_ & port_b_));
  }
  case 2:
    if ((cr_ & kInterruptMode) != 0) {
      return irq_latch_;
    }
    return static_cast<std::uint8_t>(((in_pc ? static_cast<std::uint8_t>(in_c_ & in_pc()) : in_c_) & ~ddr_c_) |
                                     (ddr_c_ & port_c_));
  case 3: return ddr_a_;
  case 4: return ddr_b_;
  case 5: return ddr_c_;
  case 6: return cr_;
  case 7:
    if ((cr_ & kPrioritized) != 0) {
      for (int i = 4; i >= 0; --i) {
        if (bit(air_, i)) {
          return static_cast<std::uint8_t>(1 << i);
        }
      }
      return 0;
    }
    return air_;
  default: return 0xFF;
  }
}

void Tpi6525::write(int offset, std::uint8_t value) {
  switch (offset & 7) {
  case 0:
    port_a_ = value;
    if (out_pa) {
      out_pa(driven_pa());
    }
    break;
  case 1:
    port_b_ = value;
    if (out_pb) {
      out_pb(driven_pb());
    }
    break;
  case 2:
    port_c_ = value;
    if ((cr_ & kInterruptMode) == 0) {
      if (out_pc) {
        out_pc(driven_pc());
      }
    } else {
      // In interrupt mode a 0 bit clears the corresponding latched interrupt event.
      for (int i = 0; i <= 4; ++i) {
        if (!bit(value, i)) {
          irq_latch_ &= static_cast<std::uint8_t>(~(1 << i));
        }
      }
    }
    break;
  case 3:
    ddr_a_ = value;
    if (out_pa) {
      out_pa(driven_pa());
    }
    break;
  case 4:
    ddr_b_ = value;
    if (out_pb) {
      out_pb(driven_pb());
    }
    break;
  case 5:
    ddr_c_ = value;
    if ((cr_ & kInterruptMode) == 0) {
      if (out_pc) {
        out_pc(driven_pc());
      }
    } else if ((cr_ & kPrioritized) == 0) {
      air_ |= static_cast<std::uint8_t>(irq_latch_ & ddr_c_ & 0x1F);
      set_interrupt();
    }
    break;
  case 6:
    cr_ = value;
    update_manual_outputs();
    break;
  case 7:
    break;  // AIR is read-only
  default:
    break;
  }
}

void Tpi6525::set_pb_line(int line, bool state) {
  if (state) {
    in_b_ |= static_cast<std::uint8_t>(1 << line);
  } else {
    in_b_ &= static_cast<std::uint8_t>(~(1 << line));
  }
}

void Tpi6525::set_pc_line(int line, bool state) {
  if (line >= 0 && line <= 4) {
    portc_line_w(line, state);
  } else if (line >= 0 && line <= 7) {
    if (state) {
      in_c_ |= static_cast<std::uint8_t>(1 << line);
    } else {
      in_c_ &= static_cast<std::uint8_t>(~(1 << line));
    }
  }
}

void Tpi6525::sync_state(emu::StateArchive& ar) {
  ar.section("Tpi6525", 1, [&] {
    ar.sync("PortA", port_a_);
    ar.sync("DdrA", ddr_a_);
    ar.sync("InA", in_a_);
    ar.sync("PortB", port_b_);
    ar.sync("DdrB", ddr_b_);
    ar.sync("InB", in_b_);
    ar.sync("PortC", port_c_);
    ar.sync("DdrC", ddr_c_);
    ar.sync("InC", in_c_);
    ar.sync("Cr", cr_);
    ar.sync("Air", air_);
    ar.sync("IrqLatch", irq_latch_);
    ar.sync("Ca", ca_);
    ar.sync("Cb", cb_);
  });
}

} // namespace vitrine::devices
