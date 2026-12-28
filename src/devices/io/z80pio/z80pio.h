// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/z80pio.cpp, z80pio.h (Curt Coder)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>

namespace vitrine::devices {

// The Zilog Z8420 Z80 PIO: two 8-bit ports (A and B) with the four modes (output, input, bidirectional on A,
// bit control), the ready/strobe handshake and Z80 daisy-chain interrupts. Written from Zilog's Z80 PIO product
// specification; ported from MAME's z80pio (BSD-3-Clause, Curt Coder), whose register and handshake behaviour was
// followed line for line. See README.md.
//
// The machine wires the ports with callbacks: the input callbacks are read when a port's data register is read
// (or, in bit-control mode, when the port is written and the interrupt logic looks at the pins); the output ones
// fire whenever the port drives new data; the ready callbacks drive ARDY/BRDY. The interrupt request goes to
// int_callback (the /INT line) and the Z80 daisy chain uses request()/ieo()/acknowledge()/reti().
class Z80Pio {
public:
  Z80Pio() {
    port_[0].device = this;
    port_[0].index_ = 0;
    port_[1].device = this;
    port_[1].index_ = 1;
    reset();
  }

  // ---- the machine's wiring ----
  std::function<void(bool)> int_callback;        // /INT
  std::function<std::uint8_t()> in_pa, in_pb;    // the pins read
  std::function<void(std::uint8_t)> out_pa, out_pb;  // the data driven
  std::function<void(bool)> out_ardy, out_brdy;  // the ready lines
  // Whether a strobe in output mode asks for an interrupt even when the last one has not been answered with new data.
  // Zilog's manual has the strobe's rising edge do so whatever READY says, and the Z 9001 counts on it: it times its
  // tape by strobes alone (its OS at &FFBD). Off keeps what MAME does, which the other machines were checked with.
  bool strobes_without_ready = false;

  void reset();

  // Register access. `read`/`write`: C/D in address bit 1, B/A in bit 0 (the Zilog order). `read_alt`/`write_alt`:
  // C/D in bit 0, B/A in bit 1 (the Einstein's wiring).
  std::uint8_t read(int offset) { return (offset & 2) ? control_read() : data_read(offset & 1); }
  void write(int offset, std::uint8_t value) {
    if (offset & 2) {
      control_write(offset & 1, value);
    } else {
      data_write(offset & 1, value);
    }
  }
  std::uint8_t read_alt(int offset) { return (offset & 1) ? control_read() : data_read((offset >> 1) & 1); }
  void write_alt(int offset, std::uint8_t value) {
    if (offset & 1) {
      control_write((offset >> 1) & 1, value);
    } else {
      data_write((offset >> 1) & 1, value);
    }
  }

  [[nodiscard]] std::uint8_t control_read() const {
    return static_cast<std::uint8_t>((port_[0].icw & 0xC0) | (port_[1].icw >> 4));
  }

  // Port B's pins driven by something outside the chip (the Super-80's keyboard): in bit-control mode the
  // interrupt's match logic sees them, as MAME's z80pio_device::port_b_write does.
  void port_b_write(std::uint8_t data) { port_[1].write(data); }
  // The same for port A (the TRS-80 Model II's disk controller interrupts through it).
  // Port A's likewise (the ABC 80's keyboard).
  void port_a_write(std::uint8_t data) { port_[0].write(data); }

  // The strobe pins (the Centronics ACK on port A, the user port on B).
  void strobe_a(bool state) { port_[0].strobe(state); }
  void strobe_b(bool state) { port_[1].strobe(state); }
  [[nodiscard]] bool rdy_a() const { return port_[0].rdy; }
  [[nodiscard]] bool rdy_b() const { return port_[1].rdy; }

  // The port pins as the chip sees them now, without a data-register read's handshake (for tools and tests).
  [[nodiscard]] std::uint8_t port_a() const { return port_[0].ior; }
  [[nodiscard]] std::uint8_t port_b() const { return port_[1].ior; }
  [[nodiscard]] std::uint8_t output_a() const { return port_[0].output; }
  [[nodiscard]] std::uint8_t output_b() const { return port_[1].output; }
  [[nodiscard]] int mode_a() const { return port_[0].mode; }
  [[nodiscard]] int mode_b() const { return port_[1].mode; }

  // ---- the daisy chain ----
  [[nodiscard]] bool interrupt_request() const;
  [[nodiscard]] bool ieo(bool iei) const;
  std::uint8_t acknowledge();
  void reti();
  [[nodiscard]] std::uint8_t vector_peek() const;
  [[nodiscard]] bool in_service() const;

  void sync_state(emu::StateArchive& ar);

private:
  enum Mode { kOutput = 0, kInput = 1, kBidirectional = 2, kBitControl = 3 };
  enum Next { kAny = 0, kIor = 1, kMask = 2 };

  struct Port {
    Z80Pio* device = nullptr;
    int index_ = 0;
    int mode = kInput;
    int next = kAny;
    bool ie = false;        // interrupt enabled
    bool ip = false;        // interrupt pending
    bool ius = false;       // interrupt under service
    std::uint8_t icw = 0;   // interrupt control word
    std::uint8_t vector = 0;
    std::uint8_t mask = 0xFF;
    bool match = false;
    std::uint8_t input = 0;
    std::uint8_t output = 0;
    std::uint8_t ior = 0;
    bool rdy = false;
    bool stb = false;

    void reset();
    [[nodiscard]] std::uint8_t read();
    void write(std::uint8_t data);
    void set_mode(int m);
    void set_rdy(bool state);
    void strobe(bool state);
    std::uint8_t data_read();
    void data_write(std::uint8_t data);
    void control_write(std::uint8_t data);
  };

  static std::size_t index(int port) { return static_cast<std::size_t>(port & 1); }
  void check_interrupts();
  void set_mode(int port, int mode) { port_[index(port)].set_mode(mode); }
  std::uint8_t data_read(int port) { return port_[index(port)].data_read(); }
  void data_write(int port, std::uint8_t value) { port_[index(port)].data_write(value); }
  void control_write(int port, std::uint8_t value) { port_[index(port)].control_write(value); }

  std::array<Port, 2> port_{};
};

} // namespace vitrine::devices
