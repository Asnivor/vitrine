// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Mariusz Wojcieszek
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/elwro800.cpp (the memory manager, the ports, the keyboard's matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/clones.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/ppi8255/ppi8255.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::zx {

// Elwro's 800 Junior (Poland, 1986): a 48K in discrete logic with 64K of RAM, whose lowest 16K and a second place for
// the screen are for CP/J, its CP/M. Two PROMs decode the memory and the ports; their contents are what this follows
// (docs/zxspectrum.md, "The Elwro 800 Junior").
class Elwro800 final : public Clone48 {
public:
  explicit Elwro800(const MachineConfig& config) : Clone48(config), ppi_(*this) {}

  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t addr) override;
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  void rebuild_memory_map() override;
  void reset_line() override;
  void hard_reset() override;
  void soft_reset() override;
  void prepare_for_snapshot() override;
  void trap_trdos(std::uint16_t addr) override;
  void on_interrupt() override { ula_->end_interrupt(); } // (/INT is held until the Z80 takes it)
  void on_nmi() override {}
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_model_state(emu::StateArchive& ar) override;

  // devices::Ppi8255's listener: port A the joystick, port B the printer's data (in the 8255's mode 1), and port C the
  // printer's strobe and the handshake's lines.
  void ppi_port_a_output(int) {}
  void ppi_port_b_output(int value);
  [[nodiscard]] int ppi_port_a_input();
  [[nodiscard]] int ppi_port_b_input() { return 0; }
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  [[nodiscard]] int ppi_port_c_pins() { return printer_ready_ ? 1 : 0; } // PC0: port B's interrupt, "taken"

  // The RAM under the ROMs.
  static constexpr std::size_t kLowBank = 3;
  // The keys that the Spectrum hasn't: two more on each of its eight half-rows (bits 5 and 7), two rows of their own,
  // and four that are another key's double.
  static constexpr int kRows = 10;
  struct ExtraKey {
    std::string_view control;
    std::uint8_t row;
    std::uint8_t mask;
  };
  [[nodiscard]] static std::span<const ExtraKey> extra_keys();

protected:
  void start_extended_keys() override { extra_rows_.fill(0xFF); }
  void press_extended_key(const std::string& name) override;

private:
  void reset_logic();
  void write_ppi(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_keys(std::uint16_t port);
  [[nodiscard]] const std::uint8_t* low_rom(std::uint16_t addr) const; // null: RAM is there

  devices::Ppi8255<Elwro800> ppi_;
  devices::I8251 network_; // JUNET's, with nothing on the other end
  std::uint8_t memory_control_ = 0; // port &F7
  bool restart_vector_ = false;     // the fetch that comes is the NMI's, with RAM at 0
  bool printer_ready_ = false;
  bool printer_full_ = false; // a character waits for its strobe
  bool strobe_ = true;
  std::uint8_t printer_byte_ = 0;
  std::array<std::uint8_t, kRows> extra_rows_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
};

} // namespace vitrine::cores::zx
