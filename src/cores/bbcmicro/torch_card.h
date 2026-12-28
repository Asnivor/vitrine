// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/bus/bbc/tube/tube_zep100.cpp (the Torch Z80 Communicator)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/io/via6522/via6522.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::bbc {

// Torch's Z80 Communicator (the ZEP100): a Z80 at 4 MHz with 64K of RAM and an 8K ROM (CCCP) in the Tube socket. It has
// no Tube ULA: a 6522 VIA on the host's side at &FEE0-&FEEF is wired to an 8255 on the Z80's, a byte's port each way with
// the two chips' handshake lines crossed. The Z80 has the ROM in the place of all the RAM's reads until it reads a port
// with A2 set; writes always reach the RAM. An access at &FEF0-&FEFF resets the Z80 (the host's ROM, MCP, reads there).
class TorchCard {
public:
  explicit TorchCard(std::vector<std::uint8_t> rom);
  TorchCard(const TorchCard&) = delete;
  TorchCard& operator=(const TorchCard&) = delete;

  void power_on();
  // The host's reset line: the VIA, the 8255 and the Z80; the RAM keeps what it has.
  void reset();

  // The host's accesses, by A0-A4.
  std::uint8_t host_read(int address);
  void host_write(int address, std::uint8_t value);
  // One of the host's 2 MHz cycles, after its access.
  void tick();
  [[nodiscard]] bool irq() const { return via_.irq(); }

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Bus {
    TorchCard* card;
    std::uint8_t FetchMemory(std::uint16_t a) { return card->read(a); }
    std::uint8_t ReadMemory(std::uint16_t a) { return card->read(a); }
    void WriteMemory(std::uint16_t a, std::uint8_t v) { card->ram_[a] = v; }
    std::uint8_t ReadHardware(std::uint16_t port) { return card->port_read(port); }
    void WriteHardware(std::uint16_t port, std::uint8_t v) { card->port_write(port, v); }
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  // The 8255 as this board uses it: port A strobed output to the VIA's port A, port B strobed input from its port B
  // (mode 1), port C their handshakes. The shared Ppi8255 has modes 0 and 2 only.
  struct Handshake {
    std::uint8_t control = 0x9B; // as after a reset: every port an input
    std::uint8_t port_a = 0;     // the byte for the host
    std::uint8_t port_b = 0;     // the byte from the host
    std::uint8_t port_c = 0;     // PC4 and PC5 as written, the two plain lines
    bool a_full = false;         // /OBF low: the host hasn't taken port A's byte
    bool b_full = false;         // IBF: the Z80 hasn't taken port B's
    bool a_interrupts = false, b_interrupts = false; // INTE A and B: seen in the status alone, as neither is wired
    [[nodiscard]] bool a_strobed() const { return (control & 0x70) == 0x20; }
    [[nodiscard]] bool b_strobed() const { return (control & 0x06) == 0x06; }
  };

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const { return rom_in_ ? rom_[a & (rom_.size() - 1)] : ram_[a]; }
  std::uint8_t port_read(std::uint16_t port);
  void port_write(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;
  void reset_z80();
  void drive_via();

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(0x10000, 0xFF);
  devices::Z80<Bus> cpu_{Bus{this}};
  devices::Via6522 via_;
  Handshake ppi_;
  bool rom_in_ = true;
  bool ca2_ = false, cb2_ = false; // the VIA's outputs as last seen
};

} // namespace vitrine::cores::bbc
