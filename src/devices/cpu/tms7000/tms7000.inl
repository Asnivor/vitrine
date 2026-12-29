// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:hap, Tim Lindner
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms7000/tms7000.cpp, tms7000op.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The TMS7000 family, on the machine's bus (tms7000.h).

namespace vitrine::devices {

template <class Link>
inline int Tms7000<Link>::power_on() {
  for (auto& byte : ram_) {
    byte = 0;
  }
  pc_ = 0;
  sp_ = 0;
  sr_ = 0;
  op_ = 0;
  idle_state_ = false;
  interrupt_entry_ = false;
  cycles_ = 0;
  total_cycles_ = 0;
  irq_state_[0] = false;
  irq_state_[1] = false;
  hold_irq_[0] = false;
  hold_irq_[1] = false;
  io_control_[0] = 0;
  io_control_[1] = 0;
  for (int timer = 0; timer < 2; ++timer) {
    timer_data_[timer] = 0;
    timer_control_[timer] = 0;
    timer_decrementer_[timer] = 0;
    timer_prescaler_[timer] = 0;
    timer_capture_latch_[timer] = 0;
    timer_next_[timer] = kNever;
  }
  timer_clock_ = 0;
  for (int port = 0; port < 4; ++port) {
    port_latch_[port] = 0;
    port_ddr_[port] = 0;
  }
  port_ddr_[1] = 0xff; // port B is write-only: its DDR is fixed at outputs
  return reset();
}

template <class Link>
inline int Tms7000<Link>::reset() {
  if (idle_state_) {
    pc_++;
    idle_state_ = false;
  }
  // While /RESET is asserted the ports and direction registers are cleared (the MAME model).
  write_p(0x04, 0xff); // port A
  write_p(0x06, 0xff); // port B
  write_p(0x05, 0x00); // DDR A (ignored where port A has no DDR)
  write_p(0x09, 0x00); // DDR C
  write_p(0x0b, 0x00); // DDR D
  write_p(0x08, 0xff); // port C
  write_p(0x0a, 0xff); // port D
  sr_ = 0;
  write_p(0x00, 0x00); // IOCNT0
  if (has_timer2()) {
    write_p(0x10, 0x00); // IOCNT1
  }
  sp_ = 0xff;
  op_ = 0xff;
  cycles_ = 0;
  // TRAP to the reset vector: the opcode is $FF, which is TRAP 23 at $FFFE; 17 cycles total.
  trap(0xfe);
  cycles_ += 3;
  const int cost = cycles_;
  timer_clock_ += cost;
  total_cycles_ += static_cast<std::uint64_t>(cost);
  run_timers_to(timer_clock_);
  cycles_ = 0;
  return cost;
}

template <class Link>
inline int Tms7000<Link>::step() {
  if (interrupt_ready()) {
    cycles_ = 0;
    do_interrupt();
    const int cost = cycles_;
    finish_step();
    cycles_ = 0;
    return cost;
  }
  cycles_ = 0;
  link_.instruction_start(pc_, sp_, interrupt_entry_);
  interrupt_entry_ = false;
  op_ = read_program_byte(pc_++);
  execute_one(op_);
  const int cost = cycles_;
  finish_step();
  cycles_ = 0;
  return cost;
}

template <class Link>
inline void Tms7000<Link>::finish_step() {
  timer_clock_ += cycles_;
  total_cycles_ += static_cast<std::uint64_t>(cycles_);
  run_timers_to(timer_clock_);
}

template <class Link>
inline bool Tms7000<Link>::is_peripheral(std::uint16_t address) const {
  if (address >= 0x0100 && address <= 0x010b) {
    return true;
  }
  if (has_timer2() && address >= 0x0110 && address <= 0x0117) {
    return true;
  }
  return false;
}

template <class Link>
inline std::uint8_t Tms7000<Link>::read_program_byte(std::uint16_t address) {
  if (address < 0x0100) {
    return address < ram_size() ? ram_[address] : 0;
  }
  if (is_peripheral(address)) {
    return read_peripheral(static_cast<std::uint16_t>(address - 0x0100));
  }
  return link_.read(address);
}

template <class Link>
inline std::uint8_t Tms7000<Link>::read_mem8(std::uint16_t address) {
  return read_data8(address);
}

template <class Link>
inline void Tms7000<Link>::write_mem8(std::uint16_t address, std::uint8_t data) {
  write_data8(address, data);
}

template <class Link>
inline std::uint8_t Tms7000<Link>::read_data8(std::uint16_t address) {
  if (address < 0x0100) {
    if (address < ram_size()) {
      link_.data_access(address, false);
      return ram_[address];
    }
    return 0;
  }
  if (is_peripheral(address)) {
    return read_peripheral(static_cast<std::uint16_t>(address - 0x0100));
  }
  link_.data_access(address, false);
  return link_.read(address);
}

template <class Link>
inline void Tms7000<Link>::write_data8(std::uint16_t address, std::uint8_t data) {
  if (address < 0x0100) {
    if (address < ram_size()) {
      link_.data_access(address, true);
      ram_[address] = data;
    }
    return;
  }
  if (is_peripheral(address)) {
    write_peripheral(static_cast<std::uint16_t>(address - 0x0100), data);
    return;
  }
  link_.data_access(address, true);
  link_.write(address, data);
}

template <class Link>
inline std::uint8_t Tms7000<Link>::read_p(std::uint8_t address) {
  return read_data8(static_cast<std::uint16_t>(0x0100 + address));
}

template <class Link>
inline void Tms7000<Link>::write_p(std::uint8_t address, std::uint8_t data) {
  write_data8(static_cast<std::uint16_t>(0x0100 + address), data);
}

template <class Link>
inline std::uint8_t Tms7000<Link>::pull8() {
  const std::uint8_t value = read_data8(sp_);
  sp_ = static_cast<std::uint8_t>(sp_ - 1);
  return value;
}

template <class Link>
inline void Tms7000<Link>::push8(std::uint8_t data) {
  sp_ = static_cast<std::uint8_t>(sp_ + 1);
  write_data8(sp_, data);
}

template <class Link>
inline std::uint16_t Tms7000<Link>::pull16() {
  const std::uint8_t low = pull8();
  const std::uint8_t high = pull8();
  return static_cast<std::uint16_t>((high << 8) | low);
}

template <class Link>
inline void Tms7000<Link>::push16(std::uint16_t data) {
  push8(static_cast<std::uint8_t>(data >> 8));
  push8(static_cast<std::uint8_t>(data));
}

// ---- interrupts ----

template <class Link>
inline bool Tms7000<Link>::interrupt_ready() const {
  if ((sr_ & kSrInterrupt) == 0) {
    return false;
  }
  for (int irqline = 0; irqline < 5; ++irqline) {
    const int shift = (irqline > 2) ? irqline * 2 - 6 : irqline * 2;
    if (((io_control_[irqline > 2 ? 1 : 0] >> shift) & 3) == 3) {
      return true;
    }
  }
  return false;
}

template <class Link>
inline void Tms7000<Link>::set_input_line(Tms7000Line line, bool asserted) {
  const int extline = static_cast<int>(line);
  if (extline != 0 && extline != 1) {
    return;
  }
  const bool irqstate = asserted;
  if (irq_state_[extline] == irqstate) {
    return;
  }
  irq_state_[extline] = irqstate;
  flag_ext_interrupt(extline);
  if (irqstate) {
    // INT3 latches timer 1's decrementer for the capture register.
    if (extline == 1) {
      timer_capture_latch_[0] = static_cast<std::uint16_t>(timer_decrementer_[0]);
    }
  }
}

template <class Link>
inline void Tms7000<Link>::pulse_input_line(Tms7000Line line) {
  const int extline = static_cast<int>(line);
  if (extline != 0 && extline != 1) {
    return;
  }
  hold_irq_[extline] = true;
  if (!irq_state_[extline]) {
    irq_state_[extline] = true;
    flag_ext_interrupt(extline);
  }
}

template <class Link>
inline void Tms7000<Link>::flag_ext_interrupt(int line) {
  if (line != 0 && line != 1) {
    return;
  }
  const std::uint8_t mask = static_cast<std::uint8_t>(0x02 << (line * 4));
  if (irq_state_[line]) {
    io_control_[0] |= mask;
  } else {
    io_control_[0] &= static_cast<std::uint8_t>(~mask);
  }
}

template <class Link>
inline void Tms7000<Link>::do_interrupt() {
  int irqline = 0;
  for (; irqline < 5; ++irqline) {
    const int shift = (irqline > 2) ? irqline * 2 - 6 : irqline * 2;
    if (((io_control_[irqline > 2 ? 1 : 0] >> shift) & 3) == 3) {
      break;
    }
  }
  if (irqline >= 5) {
    return;
  }
  const int shift = (irqline > 2) ? irqline * 2 - 6 : irqline * 2;
  io_control_[irqline > 2 ? 1 : 0] &= static_cast<std::uint8_t>(~(0x02 << shift));
  if (irqline == 0 || irqline == 2) {
    const int extline = irqline / 2;
    if (hold_irq_[extline]) {
      hold_irq_[extline] = false;
      irq_state_[extline] = false;
    }
    flag_ext_interrupt(extline);
  }
  if (idle_state_) {
    cycles_ += 17;
    pc_++;
    idle_state_ = false;
  } else {
    cycles_ += 19;
  }
  push8(sr_);
  push16(pc_);
  sr_ = 0;
  pc_ = read_mem16(static_cast<std::uint16_t>(0xfffc - irqline * 2));
  interrupt_entry_ = true;
}

// ---- timers ----

template <class Link>
inline void Tms7000<Link>::timer_run(int timer, std::int64_t at) {
  timer_prescaler_[timer] = timer_control_[timer] & 0x1f;
  if ((timer_control_[timer] & 0xe0) == 0x80) {
    const int period = 16 * (timer_prescaler_[timer] + 1) / divider_;
    timer_next_[timer] = at + period;
  } else {
    timer_next_[timer] = kNever;
  }
}

template <class Link>
inline void Tms7000<Link>::timer_reload(int timer, std::int64_t at) {
  timer_next_[timer] = kNever;
  if ((timer_control_[timer] & 0x80) != 0) {
    timer_decrementer_[timer] = timer_data_[timer];
    timer_run(timer, at);
  }
}

template <class Link>
inline void Tms7000<Link>::timer_tick_pre(int timer, std::int64_t at) {
  if (--timer_prescaler_[timer] < 0) {
    timer_prescaler_[timer] = timer_control_[timer] & 0x1f;
    timer_tick_low(timer, at);
  }
}

template <class Link>
inline void Tms7000<Link>::timer_tick_low(int timer, std::int64_t at) {
  if (--timer_decrementer_[timer] < 0) {
    timer_reload(timer, at);
    io_control_[timer] |= 0x08; // INT2 flag (timer 1) or INT5 flag (timer 2)
    if (timer == 0 && (timer_control_[1] & 0xa0) == 0xa0) {
      timer_tick_pre(1, at);
    }
  }
}

template <class Link>
inline void Tms7000<Link>::run_timers_to(std::int64_t target) {
  const int count = has_timer2() ? 2 : 1;
  for (;;) {
    int timer = -1;
    std::int64_t best = kNever;
    for (int i = 0; i < count; ++i) {
      if (timer_next_[i] < best) {
        best = timer_next_[i];
        timer = i;
      }
    }
    if (timer < 0 || best > target) {
      break;
    }
    timer_next_[timer] = kNever;
    timer_tick_low(timer, best);
    timer_run(timer, best);
  }
}

// ---- peripheral file ----

template <class Link>
inline std::uint8_t Tms7000<Link>::read_peripheral(std::uint16_t offset) {
  switch (offset) {
  case 0x00:
  case 0x10:
    return io_control_[offset >> 4];
  case 0x02:
  case 0x12:
    return static_cast<std::uint8_t>(timer_decrementer_[offset >> 4]);
  case 0x03:
    return static_cast<std::uint8_t>(timer_capture_latch_[0]);
  case 0x04:
  case 0x06:
  case 0x08:
  case 0x0a: {
    const int port = offset / 2 - 2;
    const std::uint8_t input = link_.port_in(port);
    return static_cast<std::uint8_t>((input & static_cast<std::uint8_t>(~port_ddr_[port])) |
                                     (port_latch_[port] & port_ddr_[port]));
  }
  case 0x05:
  case 0x09:
  case 0x0b:
    return port_ddr_[offset / 2 - 2];
  default:
    return 0;
  }
}

template <class Link>
inline void Tms7000<Link>::write_peripheral(std::uint16_t offset, std::uint8_t data) {
  switch (offset) {
  case 0x00: // IOCNT0: INT1/2/3 enables (d0,d2,d4), flags write-1-to-clear (d1,d3,d5)
    io_control_[0] = static_cast<std::uint8_t>((io_control_[0] & static_cast<std::uint8_t>(~data & 0x2a)) |
                                               (data & 0xd5));
    if ((data & 0x02) != 0) {
      flag_ext_interrupt(0);
    }
    if ((data & 0x20) != 0) {
      flag_ext_interrupt(1);
    }
    break;
  case 0x10: // IOCNT1: INT4/5 enables (d0,d2), flags write-1-to-clear (d1,d3)
    io_control_[1] = static_cast<std::uint8_t>((io_control_[1] & static_cast<std::uint8_t>(~data & 0x0a)) |
                                               (data & 0x05));
    break;
  case 0x02:
  case 0x12:
    timer_data_[offset >> 4] = data;
    break;
  case 0x03:
  case 0x13: {
    const int timer = offset >> 4;
    if (timer == 0) {
      data &= static_cast<std::uint8_t>(~0x20);
    }
    timer_control_[timer] = data;
    timer_reload(timer, timer_clock_);
    break;
  }
  case 0x04:
  case 0x06:
  case 0x08:
  case 0x0a: {
    const int port = offset / 2 - 2;
    if (port == 0 && !has_port_a_ddr()) {
      break;
    }
    link_.port_out(port, static_cast<std::uint8_t>(data & port_ddr_[port]));
    port_latch_[port] = data;
    break;
  }
  case 0x05:
  case 0x09:
  case 0x0b: {
    const int port = offset / 2 - 2;
    if (port == 0 && !has_port_a_ddr()) {
      break;
    }
    port_ddr_[port] = data;
    break;
  }
  default:
    break;
  }
}

// ---- execute ----

template <class Link>
inline void Tms7000<Link>::execute_one(std::uint8_t op) {
  if (tms7000_detail::has_lvdp(variant_) && op == 0xd7) {
    lvdp();
    return;
  }
  switch (op) {
  case 0x00: nop(); break;
  case 0x01: idle(); break;
  case 0x05: eint(); break;
  case 0x06: dint(); break;
  case 0x07: setc(); break;
  case 0x08: pop_st(); break;
  case 0x09: stsp(); break;
  case 0x0a: rets(); break;
  case 0x0b: reti(); break;
  case 0x0d: ldsp(); break;
  case 0x0e: push_st(); break;

  case 0x12: am_r2a(&Tms7000::op_mov); break;
  case 0x13: am_r2a(&Tms7000::op_and); break;
  case 0x14: am_r2a(&Tms7000::op_or); break;
  case 0x15: am_r2a(&Tms7000::op_xor); break;
  case 0x16: am_r2a(&Tms7000::op_btjo); break;
  case 0x17: am_r2a(&Tms7000::op_btjz); break;
  case 0x18: am_r2a(&Tms7000::op_add); break;
  case 0x19: am_r2a(&Tms7000::op_adc); break;
  case 0x1a: am_r2a(&Tms7000::op_sub); break;
  case 0x1b: am_r2a(&Tms7000::op_sbb); break;
  case 0x1c: am_r2a(&Tms7000::op_mpy); break;
  case 0x1d: am_r2a(&Tms7000::op_cmp); break;
  case 0x1e: am_r2a(&Tms7000::op_dac); break;
  case 0x1f: am_r2a(&Tms7000::op_dsb); break;

  case 0x22: am_i2a(&Tms7000::op_mov); break;
  case 0x23: am_i2a(&Tms7000::op_and); break;
  case 0x24: am_i2a(&Tms7000::op_or); break;
  case 0x25: am_i2a(&Tms7000::op_xor); break;
  case 0x26: am_i2a(&Tms7000::op_btjo); break;
  case 0x27: am_i2a(&Tms7000::op_btjz); break;
  case 0x28: am_i2a(&Tms7000::op_add); break;
  case 0x29: am_i2a(&Tms7000::op_adc); break;
  case 0x2a: am_i2a(&Tms7000::op_sub); break;
  case 0x2b: am_i2a(&Tms7000::op_sbb); break;
  case 0x2c: am_i2a(&Tms7000::op_mpy); break;
  case 0x2d: am_i2a(&Tms7000::op_cmp); break;
  case 0x2e: am_i2a(&Tms7000::op_dac); break;
  case 0x2f: am_i2a(&Tms7000::op_dsb); break;

  case 0x32: am_r2b(&Tms7000::op_mov); break;
  case 0x33: am_r2b(&Tms7000::op_and); break;
  case 0x34: am_r2b(&Tms7000::op_or); break;
  case 0x35: am_r2b(&Tms7000::op_xor); break;
  case 0x36: am_r2b(&Tms7000::op_btjo); break;
  case 0x37: am_r2b(&Tms7000::op_btjz); break;
  case 0x38: am_r2b(&Tms7000::op_add); break;
  case 0x39: am_r2b(&Tms7000::op_adc); break;
  case 0x3a: am_r2b(&Tms7000::op_sub); break;
  case 0x3b: am_r2b(&Tms7000::op_sbb); break;
  case 0x3c: am_r2b(&Tms7000::op_mpy); break;
  case 0x3d: am_r2b(&Tms7000::op_cmp); break;
  case 0x3e: am_r2b(&Tms7000::op_dac); break;
  case 0x3f: am_r2b(&Tms7000::op_dsb); break;

  case 0x42: am_r2r(&Tms7000::op_mov); break;
  case 0x43: am_r2r(&Tms7000::op_and); break;
  case 0x44: am_r2r(&Tms7000::op_or); break;
  case 0x45: am_r2r(&Tms7000::op_xor); break;
  case 0x46: am_r2r(&Tms7000::op_btjo); break;
  case 0x47: am_r2r(&Tms7000::op_btjz); break;
  case 0x48: am_r2r(&Tms7000::op_add); break;
  case 0x49: am_r2r(&Tms7000::op_adc); break;
  case 0x4a: am_r2r(&Tms7000::op_sub); break;
  case 0x4b: am_r2r(&Tms7000::op_sbb); break;
  case 0x4c: am_r2r(&Tms7000::op_mpy); break;
  case 0x4d: am_r2r(&Tms7000::op_cmp); break;
  case 0x4e: am_r2r(&Tms7000::op_dac); break;
  case 0x4f: am_r2r(&Tms7000::op_dsb); break;

  case 0x52: am_i2b(&Tms7000::op_mov); break;
  case 0x53: am_i2b(&Tms7000::op_and); break;
  case 0x54: am_i2b(&Tms7000::op_or); break;
  case 0x55: am_i2b(&Tms7000::op_xor); break;
  case 0x56: am_i2b(&Tms7000::op_btjo); break;
  case 0x57: am_i2b(&Tms7000::op_btjz); break;
  case 0x58: am_i2b(&Tms7000::op_add); break;
  case 0x59: am_i2b(&Tms7000::op_adc); break;
  case 0x5a: am_i2b(&Tms7000::op_sub); break;
  case 0x5b: am_i2b(&Tms7000::op_sbb); break;
  case 0x5c: am_i2b(&Tms7000::op_mpy); break;
  case 0x5d: am_i2b(&Tms7000::op_cmp); break;
  case 0x5e: am_i2b(&Tms7000::op_dac); break;
  case 0x5f: am_i2b(&Tms7000::op_dsb); break;

  case 0x62: am_b2a(&Tms7000::op_mov); break;
  case 0x63: am_b2a(&Tms7000::op_and); break;
  case 0x64: am_b2a(&Tms7000::op_or); break;
  case 0x65: am_b2a(&Tms7000::op_xor); break;
  case 0x66: am_b2a(&Tms7000::op_btjo); break;
  case 0x67: am_b2a(&Tms7000::op_btjz); break;
  case 0x68: am_b2a(&Tms7000::op_add); break;
  case 0x69: am_b2a(&Tms7000::op_adc); break;
  case 0x6a: am_b2a(&Tms7000::op_sub); break;
  case 0x6b: am_b2a(&Tms7000::op_sbb); break;
  case 0x6c: am_b2a(&Tms7000::op_mpy); break;
  case 0x6d: am_b2a(&Tms7000::op_cmp); break;
  case 0x6e: am_b2a(&Tms7000::op_dac); break;
  case 0x6f: am_b2a(&Tms7000::op_dsb); break;

  case 0x72: am_i2r(&Tms7000::op_mov); break;
  case 0x73: am_i2r(&Tms7000::op_and); break;
  case 0x74: am_i2r(&Tms7000::op_or); break;
  case 0x75: am_i2r(&Tms7000::op_xor); break;
  case 0x76: am_i2r(&Tms7000::op_btjo); break;
  case 0x77: am_i2r(&Tms7000::op_btjz); break;
  case 0x78: am_i2r(&Tms7000::op_add); break;
  case 0x79: am_i2r(&Tms7000::op_adc); break;
  case 0x7a: am_i2r(&Tms7000::op_sub); break;
  case 0x7b: am_i2r(&Tms7000::op_sbb); break;
  case 0x7c: am_i2r(&Tms7000::op_mpy); break;
  case 0x7d: am_i2r(&Tms7000::op_cmp); break;
  case 0x7e: am_i2r(&Tms7000::op_dac); break;
  case 0x7f: am_i2r(&Tms7000::op_dsb); break;

  case 0x80: am_p2a(&Tms7000::op_mov); break;
  case 0x82: am_a2p(&Tms7000::op_mov); break;
  case 0x83: am_a2p(&Tms7000::op_and); break;
  case 0x84: am_a2p(&Tms7000::op_or); break;
  case 0x85: am_a2p(&Tms7000::op_xor); break;
  case 0x86: am_a2p(&Tms7000::op_btjo); break;
  case 0x87: am_a2p(&Tms7000::op_btjz); break;
  case 0x88: movd_dir(); break;
  case 0x8a: lda_dir(); break;
  case 0x8b: sta_dir(); break;
  case 0x8c: br_dir(); break;
  case 0x8d: cmpa_dir(); break;
  case 0x8e: call_dir(); break;

  case 0x91: am_p2b(&Tms7000::op_mov); break;
  case 0x92: am_b2p(&Tms7000::op_mov); break;
  case 0x93: am_b2p(&Tms7000::op_and); break;
  case 0x94: am_b2p(&Tms7000::op_or); break;
  case 0x95: am_b2p(&Tms7000::op_xor); break;
  case 0x96: am_b2p(&Tms7000::op_btjo); break;
  case 0x97: am_b2p(&Tms7000::op_btjz); break;
  case 0x98: movd_ind(); break;
  case 0x9a: lda_ind(); break;
  case 0x9b: sta_ind(); break;
  case 0x9c: br_ind(); break;
  case 0x9d: cmpa_ind(); break;
  case 0x9e: call_ind(); break;

  case 0xa2: am_i2p(&Tms7000::op_mov); break;
  case 0xa3: am_i2p(&Tms7000::op_and); break;
  case 0xa4: am_i2p(&Tms7000::op_or); break;
  case 0xa5: am_i2p(&Tms7000::op_xor); break;
  case 0xa6: am_i2p(&Tms7000::op_btjo); break;
  case 0xa7: am_i2p(&Tms7000::op_btjz); break;
  case 0xa8: movd_inx(); break;
  case 0xaa: lda_inx(); break;
  case 0xab: sta_inx(); break;
  case 0xac: br_inx(); break;
  case 0xad: cmpa_inx(); break;
  case 0xae: call_inx(); break;

  case 0xb0: am_a2a(&Tms7000::op_mov); break; // CLRC / TSTA
  case 0xb1: am_b2a(&Tms7000::op_mov); break; // undocumented
  case 0xb2: am_a(&Tms7000::op_dec); break;
  case 0xb3: am_a(&Tms7000::op_inc); break;
  case 0xb4: am_a(&Tms7000::op_inv); break;
  case 0xb5: am_a(&Tms7000::op_clr); break;
  case 0xb6: am_a(&Tms7000::op_xchb); break;
  case 0xb7: am_a(&Tms7000::op_swap); break;
  case 0xb8: push_a(); break;
  case 0xb9: pop_a(); break;
  case 0xba: am_a(&Tms7000::op_djnz); break;
  case 0xbb: decd_a(); break;
  case 0xbc: am_a(&Tms7000::op_rr); break;
  case 0xbd: am_a(&Tms7000::op_rrc); break;
  case 0xbe: am_a(&Tms7000::op_rl); break;
  case 0xbf: am_a(&Tms7000::op_rlc); break;

  case 0xc0: am_a2b(&Tms7000::op_mov); break;
  case 0xc1: am_b2b(&Tms7000::op_mov); break; // TSTB
  case 0xc2: am_b(&Tms7000::op_dec); break;
  case 0xc3: am_b(&Tms7000::op_inc); break;
  case 0xc4: am_b(&Tms7000::op_inv); break;
  case 0xc5: am_b(&Tms7000::op_clr); break;
  case 0xc6: am_b(&Tms7000::op_xchb); break;
  case 0xc7: am_b(&Tms7000::op_swap); break;
  case 0xc8: push_b(); break;
  case 0xc9: pop_b(); break;
  case 0xca: am_b(&Tms7000::op_djnz); break;
  case 0xcb: decd_b(); break;
  case 0xcc: am_b(&Tms7000::op_rr); break;
  case 0xcd: am_b(&Tms7000::op_rrc); break;
  case 0xce: am_b(&Tms7000::op_rl); break;
  case 0xcf: am_b(&Tms7000::op_rlc); break;

  case 0xd0: am_a2r(&Tms7000::op_mov); break;
  case 0xd1: am_b2r(&Tms7000::op_mov); break;
  case 0xd2: am_r(&Tms7000::op_dec); break;
  case 0xd3: am_r(&Tms7000::op_inc); break;
  case 0xd4: am_r(&Tms7000::op_inv); break;
  case 0xd5: am_r(&Tms7000::op_clr); break;
  case 0xd6: am_r(&Tms7000::op_xchb); break;
  case 0xd7: am_r(&Tms7000::op_swap); break;
  case 0xd8: push_r(); break;
  case 0xd9: pop_r(); break;
  case 0xda: am_r(&Tms7000::op_djnz); break;
  case 0xdb: decd_r(); break;
  case 0xdc: am_r(&Tms7000::op_rr); break;
  case 0xdd: am_r(&Tms7000::op_rrc); break;
  case 0xde: am_r(&Tms7000::op_rl); break;
  case 0xdf: am_r(&Tms7000::op_rlc); break;

  case 0xe0: jmp(true); break;
  case 0xe1: jmp((sr_ & kSrNegative) != 0); break; // JN / JLT
  case 0xe2: jmp((sr_ & kSrZero) != 0); break; // JZ / JEQ
  case 0xe3: jmp((sr_ & kSrCarry) != 0); break; // JC / JHS
  case 0xe4: jmp((sr_ & (kSrZero | kSrNegative)) == 0); break; // JP / JGT
  case 0xe5: jmp((sr_ & kSrNegative) == 0); break; // JPZ / JGE
  case 0xe6: jmp((sr_ & kSrZero) == 0); break; // JNZ / JNE
  case 0xe7: jmp((sr_ & kSrCarry) == 0); break; // JNC / JL

  case 0xe8: case 0xe9: case 0xea: case 0xeb: case 0xec: case 0xed: case 0xee: case 0xef:
  case 0xf0: case 0xf1: case 0xf2: case 0xf3: case 0xf4: case 0xf5: case 0xf6: case 0xf7:
  case 0xf8: case 0xf9: case 0xfa: case 0xfb: case 0xfc: case 0xfd: case 0xfe: case 0xff:
    trap(static_cast<std::uint8_t>(op << 1));
    break;

  default: illegal(); break;
  }
}

// ---- addressing modes ----

template <class Link>
inline int Tms7000<Link>::apply_r8(OpFunc op, std::uint8_t address, std::uint8_t param1,
                                            std::uint8_t param2) {
  const int result = (this->*op)(param1, param2);
  if (result > kWriteNoResult) {
    write_r8(address, static_cast<std::uint8_t>(result));
  }
  return result;
}

template <class Link>
inline int Tms7000<Link>::apply_p(OpFunc op, std::uint8_t address, std::uint8_t param1,
                                           std::uint8_t param2) {
  const int result = (this->*op)(param1, param2);
  if (result > kWriteNoResult) {
    write_p(address, static_cast<std::uint8_t>(result));
  }
  return result;
}

template <class Link>
inline void Tms7000<Link>::am_a(OpFunc op) {
  cycles_ += 5;
  const std::uint8_t value = read_r8(0);
  apply_r8(op, 0, value, 0);
}

template <class Link>
inline void Tms7000<Link>::am_b(OpFunc op) {
  cycles_ += 5;
  const std::uint8_t value = read_r8(1);
  apply_r8(op, 1, value, 0);
}

template <class Link>
inline void Tms7000<Link>::am_r(OpFunc op) {
  cycles_ += 7;
  const std::uint8_t r = imm8();
  const std::uint8_t value = read_r8(r);
  apply_r8(op, r, value, 0);
}

template <class Link>
inline void Tms7000<Link>::am_a2a(OpFunc op) {
  cycles_ += 6;
  const std::uint8_t param1 = read_r8(0);
  const std::uint8_t param2 = read_r8(0);
  apply_r8(op, 0, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_a2b(OpFunc op) {
  cycles_ += 6;
  const std::uint8_t param1 = read_r8(1);
  const std::uint8_t param2 = read_r8(0);
  apply_r8(op, 1, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_a2p(OpFunc op) {
  cycles_ += 10;
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_p(r);
  const std::uint8_t param2 = read_r8(0);
  apply_p(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_a2r(OpFunc op) {
  cycles_ += 8;
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_r8(r);
  const std::uint8_t param2 = read_r8(0);
  apply_r8(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_b2a(OpFunc op) {
  cycles_ += 5;
  const std::uint8_t param1 = read_r8(0);
  const std::uint8_t param2 = read_r8(1);
  apply_r8(op, 0, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_b2b(OpFunc op) {
  cycles_ += 6;
  const std::uint8_t param1 = read_r8(1);
  const std::uint8_t param2 = read_r8(1);
  apply_r8(op, 1, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_b2r(OpFunc op) {
  cycles_ += 7;
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_r8(r);
  const std::uint8_t param2 = read_r8(1);
  apply_r8(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_b2p(OpFunc op) {
  cycles_ += 9;
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_p(r);
  const std::uint8_t param2 = read_r8(1);
  apply_p(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_r2a(OpFunc op) {
  cycles_ += 8;
  const std::uint8_t param1 = read_r8(0);
  const std::uint8_t param2 = read_r8(imm8());
  apply_r8(op, 0, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_r2b(OpFunc op) {
  cycles_ += 8;
  const std::uint8_t param1 = read_r8(1);
  const std::uint8_t param2 = read_r8(imm8());
  apply_r8(op, 1, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_r2r(OpFunc op) {
  cycles_ += 10;
  const std::uint8_t param2 = read_r8(imm8());
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_r8(r);
  apply_r8(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_i2a(OpFunc op) {
  cycles_ += 7;
  const std::uint8_t param1 = read_r8(0);
  const std::uint8_t param2 = imm8();
  apply_r8(op, 0, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_i2b(OpFunc op) {
  cycles_ += 7;
  const std::uint8_t param1 = read_r8(1);
  const std::uint8_t param2 = imm8();
  apply_r8(op, 1, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_i2r(OpFunc op) {
  cycles_ += 9;
  const std::uint8_t param2 = imm8();
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_r8(r);
  apply_r8(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_i2p(OpFunc op) {
  cycles_ += 11;
  const std::uint8_t param2 = imm8();
  const std::uint8_t r = imm8();
  const std::uint8_t param1 = read_p(r);
  apply_p(op, r, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_p2a(OpFunc op) {
  cycles_ += 9;
  const std::uint8_t param1 = read_r8(0);
  const std::uint8_t param2 = read_p(imm8());
  apply_r8(op, 0, param1, param2);
}

template <class Link>
inline void Tms7000<Link>::am_p2b(OpFunc op) {
  cycles_ += 8;
  const std::uint8_t param1 = read_r8(1);
  const std::uint8_t param2 = read_p(imm8());
  apply_r8(op, 1, param1, param2);
}

// ---- common opcodes ----

template <class Link>
inline int Tms7000<Link>::op_clr(std::uint8_t, std::uint8_t) {
  const std::uint8_t t = 0;
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_dec(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 - 1);
  set_nz(t);
  set_carry(~t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_inc(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 + 1);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_inv(std::uint8_t param1, std::uint8_t) {
  const std::uint8_t t = static_cast<std::uint8_t>(~param1);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_rl(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>((param1 << 1) | (param1 >> 7));
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_rlc(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>((param1 << 1) | carry());
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_rr(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>((param1 >> 1) | (param1 << 8) | ((param1 << 7) & 0x80));
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_rrc(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>((param1 >> 1) | (param1 << 8) | (carry() << 7));
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_swap(std::uint8_t param1, std::uint8_t) {
  cycles_ += 3;
  const std::uint16_t t = static_cast<std::uint16_t>((param1 >> 4) | (param1 << 4));
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_xchb(std::uint8_t param1, std::uint8_t) {
  cycles_ += 1;
  const std::uint8_t t = read_r8(1);
  set_cnz(t);
  write_r8(1, param1);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_adc(std::uint8_t param1, std::uint8_t param2) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 + param2 + carry());
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_add(std::uint8_t param1, std::uint8_t param2) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 + param2);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_and(std::uint8_t param1, std::uint8_t param2) {
  const std::uint8_t t = static_cast<std::uint8_t>(param1 & param2);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_cmp(std::uint8_t param1, std::uint8_t param2) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 - param2);
  set_nz(t);
  set_carry(~t);
  return kWriteNoResult;
}

template <class Link>
inline int Tms7000<Link>::op_mpy(std::uint8_t param1, std::uint8_t param2) {
  cycles_ += 39;
  const std::uint16_t t = static_cast<std::uint16_t>(param1 * param2);
  set_cnz(t >> 8);
  write_mem16(0, t); // always writes the product to A-B (registers 0-1)
  return kWriteNoResult;
}

template <class Link>
inline int Tms7000<Link>::op_mov(std::uint8_t, std::uint8_t param2) {
  const std::uint8_t t = param2;
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_or(std::uint8_t param1, std::uint8_t param2) {
  const std::uint8_t t = static_cast<std::uint8_t>(param1 | param2);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_sbb(std::uint8_t param1, std::uint8_t param2) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 - param2 - (carry() == 0 ? 1 : 0));
  set_nz(t);
  set_carry(~t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_sub(std::uint8_t param1, std::uint8_t param2) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 - param2);
  set_nz(t);
  set_carry(~t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_xor(std::uint8_t param1, std::uint8_t param2) {
  const std::uint8_t t = static_cast<std::uint8_t>(param1 ^ param2);
  set_cnz(t);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_dac(std::uint8_t param1, std::uint8_t param2) {
  static constexpr std::uint8_t kLutBcdOut[6] = {0x00, 0x06, 0x00, 0x66, 0x60, 0x66};
  cycles_ += 2;
  const int c = carry();
  const std::uint8_t h1 = static_cast<std::uint8_t>((param1 >> 4) & 0x0f);
  const std::uint8_t l1 = static_cast<std::uint8_t>(param1 & 0x0f);
  const std::uint8_t h2 = static_cast<std::uint8_t>((param2 >> 4) & 0x0f);
  const std::uint8_t l2 = static_cast<std::uint8_t>(param2 & 0x0f);
  std::uint8_t d = static_cast<std::uint8_t>((l1 + l2 + c) < 10 ? 0 : 1);
  if ((h1 + h2) == 9) {
    d |= 2;
  } else if ((h1 + h2) > 9) {
    d |= 4;
  }
  const std::uint8_t t = static_cast<std::uint8_t>(param1 + param2 + c + kLutBcdOut[d]);
  set_cnz(t);
  if (d > 2) {
    sr_ |= kSrCarry;
  }
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_dsb(std::uint8_t param1, std::uint8_t param2) {
  static constexpr std::uint8_t kLutBcdOut[6] = {0x00, 0x06, 0x00, 0x66, 0x60, 0x66};
  cycles_ += 2;
  const int c = (carry() == 0) ? 1 : 0;
  const std::uint8_t h1 = static_cast<std::uint8_t>((param1 >> 4) & 0x0f);
  const std::uint8_t l1 = static_cast<std::uint8_t>(param1 & 0x0f);
  const std::uint8_t h2 = static_cast<std::uint8_t>((param2 >> 4) & 0x0f);
  const std::uint8_t l2 = static_cast<std::uint8_t>(param2 & 0x0f);
  std::uint8_t d = static_cast<std::uint8_t>((l1 - c) >= l2 ? 0 : 1);
  if (h1 == h2) {
    d |= 2;
  } else if (h1 < h2) {
    d |= 4;
  }
  const std::uint8_t t = static_cast<std::uint8_t>(param1 - param2 - c - kLutBcdOut[d]);
  set_cnz(t);
  if (d <= 2) {
    sr_ |= kSrCarry;
  }
  return t;
}

// ---- branches ----

template <class Link>
inline void Tms7000<Link>::shortbranch(bool check) {
  cycles_ += 2;
  const auto delta = static_cast<std::int8_t>(imm8());
  if (check) {
    pc_ = static_cast<std::uint16_t>(pc_ + delta);
    cycles_ += 2;
  }
}

template <class Link>
inline void Tms7000<Link>::jmp(bool check) {
  cycles_ += 3;
  shortbranch(check);
}

template <class Link>
inline int Tms7000<Link>::op_djnz(std::uint8_t param1, std::uint8_t) {
  const std::uint16_t t = static_cast<std::uint16_t>(param1 - 1);
  shortbranch(t != 0);
  return t;
}

template <class Link>
inline int Tms7000<Link>::op_btjo(std::uint8_t param1, std::uint8_t param2) {
  const std::uint8_t t = static_cast<std::uint8_t>(param1 & param2);
  set_cnz(t);
  shortbranch(t != 0);
  return kWriteNoResult;
}

template <class Link>
inline int Tms7000<Link>::op_btjz(std::uint8_t param1, std::uint8_t param2) {
  const std::uint8_t t = static_cast<std::uint8_t>(~param1 & param2);
  set_cnz(t);
  shortbranch(t != 0);
  return kWriteNoResult;
}

// ---- memory and stack opcodes ----

template <class Link>
inline void Tms7000<Link>::decd_a() {
  cycles_ += 9;
  const std::uint32_t t = static_cast<std::uint32_t>(read_r16(0)) - 1;
  write_r16(0, static_cast<std::uint16_t>(t));
  set_nz(t >> 8);
  set_carry(~(t >> 8));
}

template <class Link>
inline void Tms7000<Link>::decd_b() {
  cycles_ += 9;
  const std::uint32_t t = static_cast<std::uint32_t>(read_r16(1)) - 1;
  write_r16(1, static_cast<std::uint16_t>(t));
  set_nz(t >> 8);
  set_carry(~(t >> 8));
}

template <class Link>
inline void Tms7000<Link>::decd_r() {
  cycles_ += 11;
  const std::uint8_t r = imm8();
  const std::uint32_t t = static_cast<std::uint32_t>(read_r16(r)) - 1;
  write_r16(r, static_cast<std::uint16_t>(t));
  set_nz(t >> 8);
  set_carry(~(t >> 8));
}

template <class Link>
inline void Tms7000<Link>::cmpa_dir() {
  cycles_ += 12;
  const std::uint16_t address = imm16();
  const std::uint16_t t = static_cast<std::uint16_t>(read_r8(0) - read_mem8(address));
  set_nz(t);
  set_carry(~t);
}

template <class Link>
inline void Tms7000<Link>::cmpa_inx() {
  cycles_ += 14;
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  const std::uint16_t t =
      static_cast<std::uint16_t>(read_r8(0) - read_mem8(static_cast<std::uint16_t>(address + offset)));
  set_nz(t);
  set_carry(~t);
}

template <class Link>
inline void Tms7000<Link>::cmpa_ind() {
  cycles_ += 11;
  const std::uint16_t pointer = read_r16(imm8());
  const std::uint16_t t = static_cast<std::uint16_t>(read_r8(0) - read_mem8(pointer));
  set_nz(t);
  set_carry(~t);
}

template <class Link>
inline void Tms7000<Link>::lda_dir() {
  cycles_ += 11;
  const std::uint8_t t = read_mem8(imm16());
  write_r8(0, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::lda_inx() {
  cycles_ += 13;
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  const std::uint8_t t = read_mem8(static_cast<std::uint16_t>(address + offset));
  write_r8(0, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::lda_ind() {
  cycles_ += 10;
  const std::uint16_t pointer = read_r16(imm8());
  const std::uint8_t t = read_mem8(pointer);
  write_r8(0, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::sta_dir() {
  cycles_ += 11;
  const std::uint8_t t = read_r8(0);
  write_mem8(imm16(), t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::sta_inx() {
  cycles_ += 13;
  const std::uint8_t t = read_r8(0);
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  write_mem8(static_cast<std::uint16_t>(address + offset), t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::sta_ind() {
  cycles_ += 10;
  const std::uint8_t t = read_r8(0);
  const std::uint16_t pointer = read_r16(imm8());
  write_mem8(pointer, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::movd_dir() {
  cycles_ += 15;
  const std::uint16_t t = imm16();
  write_r16(imm8(), t);
  set_cnz(t >> 8);
}

template <class Link>
inline void Tms7000<Link>::movd_inx() {
  cycles_ += 17;
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  const std::uint16_t t = static_cast<std::uint16_t>(address + offset);
  write_r16(imm8(), t);
  set_cnz(t >> 8);
}

template <class Link>
inline void Tms7000<Link>::movd_ind() {
  cycles_ += 14;
  const std::uint16_t t = read_r16(imm8());
  write_r16(imm8(), t);
  set_cnz(t >> 8);
}

template <class Link>
inline void Tms7000<Link>::br_dir() {
  cycles_ += 10;
  pc_ = imm16();
}

template <class Link>
inline void Tms7000<Link>::br_inx() {
  cycles_ += 12;
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  pc_ = static_cast<std::uint16_t>(address + offset);
}

template <class Link>
inline void Tms7000<Link>::br_ind() {
  cycles_ += 9;
  pc_ = read_r16(imm8());
}

template <class Link>
inline void Tms7000<Link>::call_dir() {
  cycles_ += 14;
  const std::uint16_t t = imm16();
  push16(pc_);
  pc_ = t;
}

template <class Link>
inline void Tms7000<Link>::call_inx() {
  cycles_ += 16;
  const std::uint16_t address = imm16();
  const std::uint8_t offset = read_r8(1);
  const std::uint16_t t = static_cast<std::uint16_t>(address + offset);
  push16(pc_);
  pc_ = t;
}

template <class Link>
inline void Tms7000<Link>::call_ind() {
  cycles_ += 13;
  const std::uint16_t t = read_r16(imm8());
  push16(pc_);
  pc_ = t;
}

template <class Link>
inline void Tms7000<Link>::trap(std::uint8_t address) {
  cycles_ += 14;
  push16(pc_);
  pc_ = read_mem16(static_cast<std::uint16_t>(0xff00 | address));
}

template <class Link>
inline void Tms7000<Link>::reti() {
  cycles_ += 9;
  pc_ = pull16();
  sr_ = static_cast<std::uint8_t>(pull8() & 0xf0);
}

template <class Link>
inline void Tms7000<Link>::rets() {
  cycles_ += 7;
  pc_ = pull16();
}

template <class Link>
inline void Tms7000<Link>::pop_a() {
  cycles_ += 6;
  const std::uint8_t t = pull8();
  write_r8(0, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::pop_b() {
  cycles_ += 6;
  const std::uint8_t t = pull8();
  write_r8(1, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::pop_r() {
  cycles_ += 8;
  const std::uint8_t r = imm8();
  const std::uint8_t t = pull8();
  write_r8(r, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::pop_st() {
  cycles_ += 6;
  sr_ = static_cast<std::uint8_t>(pull8() & 0xf0);
}

template <class Link>
inline void Tms7000<Link>::push_a() {
  cycles_ += 6;
  const std::uint8_t t = read_r8(0);
  push8(t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::push_b() {
  cycles_ += 6;
  const std::uint8_t t = read_r8(1);
  push8(t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::push_r() {
  cycles_ += 8;
  const std::uint8_t t = read_r8(imm8());
  push8(t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::push_st() {
  cycles_ += 6;
  push8(sr_);
}

// ---- other opcodes ----

template <class Link>
inline void Tms7000<Link>::nop() {
  cycles_ += 5;
}

template <class Link>
inline void Tms7000<Link>::idle() {
  cycles_ += 6;
  pc_--;
  idle_state_ = true;
}

template <class Link>
inline void Tms7000<Link>::dint() {
  cycles_ += 5;
  sr_ &= static_cast<std::uint8_t>(~(kSrCarry | kSrNegative | kSrZero | kSrInterrupt));
}

template <class Link>
inline void Tms7000<Link>::eint() {
  cycles_ += 5;
  sr_ |= (kSrCarry | kSrNegative | kSrZero | kSrInterrupt);
}

template <class Link>
inline void Tms7000<Link>::ldsp() {
  cycles_ += 5;
  sp_ = read_r8(1);
}

template <class Link>
inline void Tms7000<Link>::stsp() {
  cycles_ += 6;
  write_r8(1, sp_);
}

template <class Link>
inline void Tms7000<Link>::setc() {
  cycles_ += 5;
  sr_ = static_cast<std::uint8_t>((sr_ & static_cast<std::uint8_t>(~kSrNegative)) | kSrCarry | kSrZero);
}

template <class Link>
inline void Tms7000<Link>::lvdp() {
  // On the Exelvision versions (TMS7020EXL and TMS7040), opcode D7 (SWAP R) became LVDP: it
  // reads the TMS3556 through P40 then P36.
  cycles_ += 10;
  (void)imm8();
  (void)read_p(0x28);
  const std::uint8_t t = read_p(0x24);
  write_r8(0, t);
  set_cnz(t);
}

template <class Link>
inline void Tms7000<Link>::illegal() {
  cycles_ += 5;
}

template <class Link>
inline void Tms7000<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("tms7000", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("pc", pc_);
    archive.sync("sp", sp_);
    archive.sync("sr", sr_);
    archive.sync("op", op_);
    archive.sync("idle_state", idle_state_);
    archive.sync("interrupt_entry", interrupt_entry_);
    archive.sync("total_cycles", total_cycles_);
    archive.sync_array("irq_state", std::span(irq_state_));
    archive.sync_array("hold_irq", std::span(hold_irq_));
    archive.sync_array("io_control", std::span(io_control_));
    archive.sync_array("timer_data", std::span(timer_data_));
    archive.sync_array("timer_control", std::span(timer_control_));
    archive.sync_array("timer_decrementer", std::span(timer_decrementer_));
    archive.sync_array("timer_prescaler", std::span(timer_prescaler_));
    archive.sync_array("timer_capture_latch", std::span(timer_capture_latch_));
    archive.sync_array("timer_next", std::span(timer_next_));
    archive.sync("timer_clock", timer_clock_);
    archive.sync_array("port_latch", std::span(port_latch_));
    archive.sync_array("port_ddr", std::span(port_ddr_));
  });
}

} // namespace vitrine::devices
