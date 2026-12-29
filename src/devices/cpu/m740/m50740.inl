// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/cpu/m6502/m5074x.cpp, m5074x.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Host, class Part>
void M50740<Host, Part>::reset() {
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
  converter_control_ = 0;
  converting_ = 0;
  pulse_width_ = false;
  update_interrupts();
  cpu_.reset();
  for (int port = 0; port < Part::kPorts; ++port) {
    send_port(port);
  }
}

template <class Host, class Part>
void M50740<Host, Part>::set_int1(bool asserted) {
  interrupt_control_ =
      static_cast<std::uint8_t>(asserted ? (interrupt_control_ | kIntRequest) : (interrupt_control_ & ~kIntRequest));
  update_interrupts();
}

template <class Host, class Part>
void M50740<Host, Part>::update_interrupts() {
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

template <class Host, class Part>
void M50740<Host, Part>::cycle() {
  host_.mcu_cycle();
  if constexpr (Part::kAnalogue) {
    if (converting_ != 0 && --converting_ == 0 && (converter_control_ & kConverterInterrupt) != 0) {
      interrupt_control_ |= kTimer1Request;
      update_interrupts();
    }
  }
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

template <class Host, class Part>
std::uint8_t M50740<Host, Part>::read_port(int port) {
  const auto index = static_cast<std::size_t>(port);
  const std::uint8_t outside = host_.mcu_port_in(port);
  return static_cast<std::uint8_t>((outside & ~directions_[index]) | (latches_[index] & directions_[index]));
}

template <class Host, class Part>
void M50740<Host, Part>::send_port(int port) {
  const auto index = static_cast<std::size_t>(port);
  const std::uint8_t direction = directions_[index];
  host_.mcu_port_out(port, static_cast<std::uint8_t>((latches_[index] & direction) | (pull_ups_[index] & ~direction)),
                     direction);
}

template <class Host, class Part>
void M50740<Host, Part>::write_port(int port, std::uint8_t value) {
  latches_[static_cast<std::size_t>(port)] = value;
  send_port(port);
}

template <class Host, class Part>
void M50740<Host, Part>::write_direction(int port, std::uint8_t value) {
  directions_[static_cast<std::size_t>(port)] = value;
  send_port(port);
}

template <class Host, class Part>
std::uint8_t M50740<Host, Part>::read(std::uint16_t address) {
  cycle();
  address &= Part::kAddresses;
  if (address < ram_.size()) {
    return ram_[address];
  }
  if (address >= Part::kRomArea) {
    const std::size_t start = std::size_t{Part::kAddresses} + 1 - rom_.size();
    return address >= start ? rom_[address - start] : 0xFF;
  }
  if (const int reg = address - 0xE0; reg >= 0 && is_port(reg)) {
    return (reg & 1) != 0 ? directions_[static_cast<std::size_t>(port_of(reg))] : read_port(port_of(reg));
  }
  if constexpr (Part::kAnalogue) {
    switch (address) {
    case 0xEE:
      return host_.mcu_input_pins();
    case 0xEF:
      interrupt_control_ &= static_cast<std::uint8_t>(~kTimer1Request);
      update_interrupts();
      return host_.mcu_analogue(converter_control_ & 3);
    case 0xF3:
      return converter_control_;
    case 0xF5:
      return pulse_width_ ? 1 : 0;
    default:
      break;
    }
  }
  switch (address) {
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

template <class Host, class Part>
void M50740<Host, Part>::write(std::uint16_t address, std::uint8_t value) {
  cycle();
  address &= Part::kAddresses;
  if (address < ram_.size()) {
    ram_[address] = value;
    return;
  }
  if (const int reg = address - 0xE0; reg >= 0 && is_port(reg)) {
    if ((reg & 1) != 0) {
      write_direction(port_of(reg), value);
    } else {
      write_port(port_of(reg), value);
    }
    return;
  }
  if constexpr (Part::kAnalogue) {
    switch (address) {
    case 0xF2:
      converting_ = kConversion;
      return;
    case 0xF3:
      converter_control_ = value & 0x0F;
      return;
    case 0xF5:
      pulse_width_ = (value & 1) != 0;
      return;
    default:
      break;
    }
  }
  // A write to a counter sets its latch and its count together.
  const auto load = [value](Counter& counter) { counter.latch = counter.value = value; };
  switch (address) {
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

template <class Host, class Part>
void M50740<Host, Part>::sync_state(emu::StateArchive& archive) {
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
    if constexpr (Part::kAnalogue) {
      archive.sync("ConverterControl", converter_control_);
      archive.sync("Converting", converting_);
      archive.sync("PulseWidth", pulse_width_);
    }
  });
}

} // namespace vitrine::devices
