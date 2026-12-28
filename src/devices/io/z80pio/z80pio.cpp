// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/z80pio.cpp, z80pio.h (Curt Coder)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80pio/z80pio.h"

namespace vitrine::devices {

namespace {
constexpr std::uint8_t kIcwEnableInt = 0x80;
constexpr std::uint8_t kIcwMaskFollows = 0x10;
} // namespace

void Z80Pio::reset() {
  port_[0].reset();
  port_[1].reset();
}

void Z80Pio::Port::reset() {
  mode = kInput; // mode 1
  icw &= ~kIcwEnableInt;
  ie = ip = ius = match = false;
  ior = 0;
  mask = 0xFF;
  output = 0;
  set_rdy(false);
}

void Z80Pio::Port::set_rdy(bool state) {
  if (rdy == state) {
    return;
  }
  rdy = state;
  if (index_ == 0) {
    if (device->out_ardy) {
      device->out_ardy(state);
    }
  } else if (device->out_brdy) {
    device->out_brdy(state);
  }
}

void Z80Pio::Port::set_mode(int m) {
  switch (m) {
  case kOutput:
    if (index_ == 0) {
      if (device->out_pa) {
        device->out_pa(output);
      }
    } else if (device->out_pb) {
      device->out_pb(output);
    }
    set_rdy(true);
    mode = m;
    break;
  case kInput:
    mode = m;
    break;
  case kBidirectional:
    if (index_ < 1) {
      mode = m; // only port A has it
    }
    break;
  case kBitControl:
    if (index_ == 0 || device->port_[0].mode != kBidirectional) {
      set_rdy(false);
    }
    ie = false;
    device->check_interrupts();
    match = false;
    next = kIor;
    mode = m;
    break;
  default:
    break;
  }
}

void Z80Pio::Port::strobe(bool state) {
  if (device->port_[0].mode == kBidirectional) {
    if (rdy) {
      if (stb && !state) { // falling edge
        if (index_ == 0) {
          if (device->out_pa) {
            device->out_pa(output);
          }
        } else if (device->in_pa) {
          device->port_[0].input = device->in_pa();
        }
      } else if (!stb && state) { // rising edge
        ip = true;
        device->check_interrupts();
        set_rdy(false);
      }
    }
  } else {
    switch (mode) {
    case kOutput:
      if ((rdy || device->strobes_without_ready) && !stb && state) {
        ip = true;
        device->check_interrupts();
        set_rdy(false);
      }
      break;
    case kInput:
      if (!state) {
        if (index_ == 0) {
          if (device->in_pa) {
            input = device->in_pa();
          }
        } else if (device->in_pb) {
          input = device->in_pb();
        }
      } else if (!stb && state) {
        ip = true;
        device->check_interrupts();
        set_rdy(false);
      }
      break;
    default:
      break;
    }
  }
  stb = state;
}

std::uint8_t Z80Pio::Port::read() {
  std::uint8_t data = 0xFF;
  switch (mode) {
  case kOutput:
    data = output;
    break;
  case kBidirectional:
    if (index_ == 0) {
      data = output;
    }
    break;
  case kBitControl:
    data = static_cast<std::uint8_t>(ior | (output & (ior ^ 0xFF)));
    break;
  default:
    break;
  }
  return data;
}

void Z80Pio::Port::write(std::uint8_t data) {
  if (mode != kBitControl) {
    return;
  }
  input = data;
  std::uint8_t v = static_cast<std::uint8_t>((input & ior) | (output & ~ior));
  const std::uint8_t m = static_cast<std::uint8_t>(~mask);
  bool matched = false;
  v = static_cast<std::uint8_t>(v & m);
  switch (icw & 0x60) {
  case 0x00: matched = v != m; break;    // OR
  case 0x20: matched = v != 0; break;    // AND
  case 0x40: matched = v == 0; break;    // OR with active low
  case 0x60: matched = v == m; break;    // AND with active low
  default: break;
  }
  if (!match && matched && !ius) {
    ip = true;
  }
  match = matched;
  device->check_interrupts();
}

std::uint8_t Z80Pio::Port::data_read() {
  std::uint8_t data = 0;
  switch (mode) {
  case kOutput:
    data = output;
    break;
  case kInput:
    if (!stb) {
      if (index_ == 0) {
        if (device->in_pa) {
          input = device->in_pa();
        }
      } else if (device->in_pb) {
        input = device->in_pb();
      }
    }
    data = input;
    set_rdy(false);
    set_rdy(true);
    break;
  case kBidirectional:
    data = input;
    device->port_[1].set_rdy(false);
    device->port_[1].set_rdy(true);
    break;
  case kBitControl:
    if (index_ == 0) {
      if (device->in_pa) {
        input = device->in_pa();
      }
    } else if (device->in_pb) {
      input = device->in_pb();
    }
    data = static_cast<std::uint8_t>((input & ior) | (output & (ior ^ 0xFF)));
    break;
  default:
    break;
  }
  return data;
}

void Z80Pio::Port::data_write(std::uint8_t data) {
  switch (mode) {
  case kOutput:
    set_rdy(false);
    output = data;
    if (index_ == 0) {
      if (device->out_pa) {
        device->out_pa(output);
      }
    } else if (device->out_pb) {
      device->out_pb(output);
    }
    set_rdy(true);
    break;
  case kInput:
    output = data;
    break;
  case kBidirectional:
    set_rdy(false);
    output = data;
    if (!stb) {
      if (index_ == 0) {
        if (device->out_pa) {
          device->out_pa(data);
        }
      } else if (device->out_pb) {
        device->out_pb(data);
      }
    }
    set_rdy(true);
    break;
  case kBitControl:
    output = data;
    if (index_ == 0) {
      if (device->out_pa) {
        device->out_pa(static_cast<std::uint8_t>(ior | (output & (ior ^ 0xFF))));
      }
    } else if (device->out_pb) {
      device->out_pb(static_cast<std::uint8_t>(ior | (output & (ior ^ 0xFF))));
    }
    break;
  default:
    break;
  }
}

void Z80Pio::Port::control_write(std::uint8_t data) {
  switch (next) {
  case kAny:
    if ((data & 1) == 0) {
      vector = data;
    } else {
      switch (data & 0x0F) {
      case 0x0F: // select operating mode
        set_mode(data >> 6);
        break;
      case 0x07: // set interrupt control word
        icw = data;
        if ((icw & kIcwMaskFollows) != 0) {
          ie = false;
          ip = false;
          device->check_interrupts();
          match = false;
          next = kMask;
        } else {
          ie = (icw & kIcwEnableInt) != 0;
          device->check_interrupts();
        }
        break;
      case 0x03: // set interrupt enable flip-flop
        icw = static_cast<std::uint8_t>((data & 0x80) | (icw & 0x7F));
        ie = (icw & kIcwEnableInt) != 0;
        device->check_interrupts();
        break;
      default:
        break;
      }
    }
    break;
  case kIor:
    ior = data;
    ie = (icw & kIcwEnableInt) != 0;
    device->check_interrupts();
    next = kAny;
    break;
  case kMask:
    mask = data;
    ie = (icw & kIcwEnableInt) != 0;
    device->check_interrupts();
    next = kAny;
    break;
  default:
    break;
  }
}

void Z80Pio::check_interrupts() {
  const bool ius = port_[0].ius || port_[1].ius;
  bool state = false;
  for (auto& p : port_) {
    if (!ius && p.ie && p.ip) {
      state = true;
    }
  }
  if (int_callback) {
    int_callback(state);
  }
}

bool Z80Pio::interrupt_request() const {
  for (const auto& p : port_) {
    if (p.ius) {
      return false;
    }
  }
  for (const auto& p : port_) {
    if (p.ie && p.ip) {
      return true;
    }
  }
  return false;
}

bool Z80Pio::ieo(bool iei) const {
  return iei && !port_[0].ius && !port_[1].ius;
}

std::uint8_t Z80Pio::acknowledge() {
  for (auto& p : port_) {
    if (p.ie && p.ip) {
      p.ip = false;
      p.ius = true;
      check_interrupts();
      return p.vector;
    }
  }
  return 0;
}

void Z80Pio::reti() {
  for (auto& p : port_) {
    if (p.ius) {
      p.ius = false;
      check_interrupts();
      return;
    }
  }
}

std::uint8_t Z80Pio::vector_peek() const {
  for (const auto& p : port_) {
    if (p.ip) {
      return p.vector;
    }
  }
  return 0;
}

bool Z80Pio::in_service() const { return port_[0].ius || port_[1].ius; }

void Z80Pio::sync_state(emu::StateArchive& ar) {
  ar.section("z80pio", 1, [&] {
    for (std::size_t i = 0; i < port_.size(); ++i) {
      auto& p = port_[i];
      ar.section(i == 0 ? "port_a" : "port_b", 1, [&] {
        ar.sync("mode", p.mode);
        ar.sync("next", p.next);
        ar.sync("ie", p.ie);
        ar.sync("ip", p.ip);
        ar.sync("ius", p.ius);
        ar.sync("icw", p.icw);
        ar.sync("vector", p.vector);
        ar.sync("mask", p.mask);
        ar.sync("match", p.match);
        ar.sync("input", p.input);
        ar.sync("output", p.output);
        ar.sync("ior", p.ior);
        ar.sync("rdy", p.rdy);
        ar.sync("stb", p.stb);
      });
    }
  });
}

} // namespace vitrine::devices
