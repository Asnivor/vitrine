// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/rom/gpio/rtc.cc, changed for Vitrine (README.md)

#include <nba/rom/gpio/rtc.hh>
#include <nba/log.hh>

#include "hw/irq/irq.hh"

namespace nba {

RTC::RTC(core::IRQ& irq) : irq(irq) {
  chip.power_on();
  Reset();
}

void RTC::Reset() {
  current_bit = 0;
  current_byte = 0;
  data = 0;
  bytes = 0;
  port.sck = 0;
  port.sio = 0;
  port.cs  = 0;
  state = State::Complete;
}

auto RTC::Read() -> int {
  return (port.sio & port.cs) << static_cast<int>(Port::SIO);
}

void RTC::Write(int value) {
  int old_sck = port.sck;
  int old_cs  = port.cs;

  if(GetPortDirection(static_cast<int>(Port::CS)) == PortDirection::Out) {
    port.cs = (value >> static_cast<int>(Port::CS)) & 1;
  } else {
    ATOM_ERROR("RTC: CS port should be set to 'output' but configured as 'input'.");;
  }

  if(GetPortDirection(static_cast<int>(Port::SCK)) == PortDirection::Out) {
    port.sck = (value >> static_cast<int>(Port::SCK)) & 1;
  } else {
    ATOM_ERROR("RTC: SCK port should be set to 'output' but configured as 'input'.");
  }

  if(GetPortDirection(static_cast<int>(Port::SIO)) == PortDirection::Out) {
    port.sio = (value >> static_cast<int>(Port::SIO)) & 1;
  }

  if(port.cs) {
    // on CS transition from 0 to 1:
    if(!old_cs) {
      state = State::Command;
      current_bit  = 0;
      current_byte = 0;
      return;
    }

    // on SCK transition from 0 to 1:
    if(!old_sck && port.sck) {
      switch(state) {
        case State::Command: {
          ReceiveCommandSIO();
          break;
        }
        case State::Receiving: {
          ReceiveBufferSIO();
          break;
        }
        case State::Sending: {
          TransmitBufferSIO();
          break;
        }
        default: {
          break; // (Vitrine) a game may clock it on
        }
      }
    }
  }
}

bool RTC::ReadSIO() {
  data &= ~(1 << current_bit);
  data |= port.sio << current_bit;

  if(++current_bit == 8) {
    current_bit = 0;
    return true;
  }

  return false;
}

void RTC::ReceiveCommandSIO() {
  bool completed = ReadSIO();

  if(!completed) {
    return;
  }

  // Check whether the command should be interpreted MSB-first or LSB-first.
  if((data >> 4) == 6) {
    data = (data << 4) | (data >> 4);
    data = ((data & 0x33) << 2) | ((data & 0xCC) >> 2);
    data = ((data & 0x55) << 1) | ((data & 0xAA) >> 1);
  } else if((data & 15) != 6) {
    ATOM_ERROR("RTC: received command in unknown format, data=0x{0:X}", data);
    return;
  }

  // (Vitrine) From here on the chip has it, whose commands are the other way round: 0110, the command and R/W.
  const bool read = data & 0x80;
  const unsigned command = ((data >> 6) & 1) | ((data >> 4) & 2) | ((data >> 2) & 4);

  current_bit  = 0;
  current_byte = 0;
  chip.begin((command << 1) | (read ? 1 : 0));
  bytes = (int)vitrine::devices::S3511::length((command << 1) | (read ? 1 : 0));

  if(command == 6) { // the line, by hand
    irq.Raise(core::IRQ::Source::ROM);
  }

  state = bytes == 0 ? State::Complete : read ? State::Sending : State::Receiving;
}

void RTC::ReceiveBufferSIO() {
  if(current_byte < bytes && ReadSIO()) {
    chip.write_byte(data);

    if(++current_byte == bytes) {
      state = State::Complete;
    }
  }
}

void RTC::TransmitBufferSIO() {
  if(current_bit == 0) {
    data = chip.read_byte();
  }

  port.sio = data & 1;
  data >>= 1;

  if(++current_bit == 8) {
    current_bit = 0;
    if(++current_byte == bytes) {
      state = State::Complete;
    }
  }
}

void RTC::Clock(int clocks) {
  for(int i = 0; i < clocks; i++) {
    chip.clock();

    if(chip.interrupt() && !interrupt) {
      irq.Raise(core::IRQ::Source::ROM);
    }
    interrupt = chip.interrupt();
  }
}

} // namespace nba
