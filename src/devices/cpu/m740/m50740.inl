// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont, Olivier Galibert
// Derived from: MAME src/devices/cpu/m6502/m5074x.cpp, m5074x.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Host>
void M50740<Host>::reset() {
  latches_.fill(0);
  directions_.fill(0);
  interrupt_control_ = 0;
  timer_control_ = 0;
  prescaler12_ = {};
  timer1_ = {};
  timer2_ = {};
  prescaler_x_ = {};
  timer_x_ = {};
  divider_ = 0;
  update_interrupts();
  cpu_.reset();
  for (int port = 0; port < 4; ++port) {
    send_port(port);
  }
}

template <class Host>
void M50740<Host>::set_int1(bool asserted) {
  interrupt_control_ =
      static_cast<std::uint8_t>(asserted ? (interrupt_control_ | kIntRequest) : (interrupt_control_ & ~kIntRequest));
  update_interrupts();
}

template <class Host>
void M50740<Host>::update_interrupts() {
  const auto pending = [](std::uint8_t control, std::uint8_t bits) { return (control & bits) == bits; };
  std::uint16_t vector = 0;
  if (pending(interrupt_control_, kCntrRequest | kCntrEnable)) {
    vector = kCntrVector;
  } else if (pending(timer_control_, kTimerXRequest | kTimerXEnable)) {
    vector = kTimerXVector;
  } else if (pending(interrupt_control_, kTimer1Request | kTimer1Enable)) {
    vector = kTimer1Vector;
  } else if (pending(interrupt_control_, kTimer2Request | kTimer2Enable)) {
    vector = kTimer2Vector;
  } else if (pending(interrupt_control_, kIntRequest | kIntEnable)) {
    vector = kIntVector;
  }
  cpu_.set_interrupt(vector);
}

template <class Host>
void M50740<Host>::cycle() {
  host_.mcu_cycle();
  divider_ = static_cast<std::uint8_t>((divider_ + 1) & 3);
  if (divider_ != 0) {
    return;
  }
  bool changed = false;
  if (prescaler12_.step()) {
    if (timer1_.step()) {
      interrupt_control_ |= kTimer1Request;
      changed = true;
    }
    if (timer2_.step()) {
      interrupt_control_ |= kTimer2Request;
      changed = true;
    }
  }
  // Timer X only as a plain timer: its pulse-output, event-counter and pulse-width modes need the CNTR pin, which no
  // machine here connects.
  if ((timer_control_ & kTimerXStop) == 0 && prescaler_x_.step() && timer_x_.step()) {
    timer_control_ |= kTimerXRequest;
    changed = true;
  }
  if (changed) {
    update_interrupts();
  }
}

template <class Host>
std::uint8_t M50740<Host>::read_port(int port) {
  const auto index = static_cast<std::size_t>(port);
  const std::uint8_t outside = host_.mcu_port_in(port);
  return static_cast<std::uint8_t>((outside & ~directions_[index]) | (latches_[index] & directions_[index]));
}

template <class Host>
void M50740<Host>::send_port(int port) {
  const auto index = static_cast<std::size_t>(port);
  const std::uint8_t direction = directions_[index];
  host_.mcu_port_out(port, static_cast<std::uint8_t>((latches_[index] & direction) | (pull_ups_[index] & ~direction)),
                     direction);
}

template <class Host>
void M50740<Host>::write_port(int port, std::uint8_t value) {
  latches_[static_cast<std::size_t>(port)] = value;
  send_port(port);
}

template <class Host>
void M50740<Host>::write_direction(int port, std::uint8_t value) {
  directions_[static_cast<std::size_t>(port)] = value;
  send_port(port);
}

template <class Host>
std::uint8_t M50740<Host>::read(std::uint16_t address) {
  cycle();
  address &= 0x1FFF;
  if (address < ram_.size()) {
    return ram_[address];
  }
  if (address >= 0x1000) {
    const std::size_t start = 0x2000 - rom_.size();
    return address >= start ? rom_[address - start] : 0xFF;
  }
  switch (address) {
  case 0xE0:
    return read_port(0);
  case 0xE1:
    return directions_[0];
  case 0xE2:
    return read_port(1);
  case 0xE3:
    return directions_[1];
  case 0xE4:
    return read_port(2);
  case 0xE5:
    return directions_[2];
  case 0xE8:
    return read_port(3);
  case 0xE9:
    return directions_[3];
  case 0xF9:
    return prescaler12_.value;
  case 0xFA:
    return timer1_.value;
  case 0xFB:
    return timer2_.value;
  case 0xFC:
    return prescaler_x_.value;
  case 0xFD:
    return timer_x_.value;
  case 0xFE:
    return interrupt_control_;
  case 0xFF:
    return timer_control_;
  default:
    return 0xFF;
  }
}

template <class Host>
void M50740<Host>::write(std::uint16_t address, std::uint8_t value) {
  cycle();
  address &= 0x1FFF;
  if (address < ram_.size()) {
    ram_[address] = value;
    return;
  }
  // A write to a counter sets its latch and its count together.
  const auto load = [value](Counter& counter) { counter.latch = counter.value = value; };
  switch (address) {
  case 0xE0:
    write_port(0, value);
    break;
  case 0xE1:
    write_direction(0, value);
    break;
  case 0xE2:
    write_port(1, value);
    break;
  case 0xE3:
    write_direction(1, value);
    break;
  case 0xE4:
    write_port(2, value);
    break;
  case 0xE5:
    write_direction(2, value);
    break;
  case 0xE8:
    write_port(3, value);
    break;
  case 0xE9:
    write_direction(3, value);
    break;
  case 0xF9:
    load(prescaler12_);
    break;
  case 0xFA:
    load(timer1_);
    break;
  case 0xFB:
    load(timer2_);
    break;
  case 0xFC:
    load(prescaler_x_);
    break;
  case 0xFD:
    load(timer_x_);
    break;
  case 0xFE: {
    // The program can clear a request but not make one.
    constexpr std::uint8_t kRequests = kCntrRequest | kTimer1Request | kTimer2Request | kIntRequest;
    interrupt_control_ = static_cast<std::uint8_t>(value & (interrupt_control_ | ~kRequests));
    update_interrupts();
    break;
  }
  case 0xFF:
    timer_control_ = static_cast<std::uint8_t>(value & (timer_control_ | ~kTimerXRequest));
    update_interrupts();
    break;
  default:
    break;
  }
}

template <class Host>
void M50740<Host>::sync_state(emu::StateArchive& archive) {
  archive.section("M50740", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync_array("Ram", std::span(ram_));
    archive.sync_array("Latches", std::span(latches_));
    archive.sync_array("Directions", std::span(directions_));
    archive.sync("InterruptControl", interrupt_control_);
    archive.sync("TimerControl", timer_control_);
    archive.sync("Divider", divider_);
    for (Counter* counter : {&prescaler12_, &timer1_, &timer2_, &prescaler_x_, &timer_x_}) {
      archive.sync("Latch", counter->latch);
      archive.sync("Value", counter->value);
    }
  });
}

} // namespace vitrine::devices
