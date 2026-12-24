// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/machine/clones.h"
#include "devices/io/ppi8255/ppi8255.h"

#include <cstdint>

namespace vitrine::cores::zx {

// Didaktik Skalica's Didaktik M (Czechoslovakia, 1990): a 48K round Angstrem's T34VG1 gate array instead of a ULA, with
// a 4 MHz Z80 (docs/zxspectrum.md, "The Didaktik M"). The gate array holds the CPU at every access to memory, the ROM's
// too, until its own slot in each four T-states comes round.
class DidaktikM : public Clone48 {
public:
  explicit DidaktikM(const MachineConfig& config) : Clone48(config) {}

  [[nodiscard]] bool is_contended(std::uint16_t) const override { return true; }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
};

// The Didaktik Kompakt (1991): the Didaktik M's board and a Didaktik 80's 3.5-inch drive and controller in one case,
// with the Gama's 8255 on its printer port.
class DidaktikKompakt final : public DidaktikM {
public:
  explicit DidaktikKompakt(const MachineConfig& config) : DidaktikM(config), ppi_(*this) {}

  void reset_line() override;
  void hard_reset() override;
  void soft_reset() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_model_state(emu::StateArchive& ar) override;

  // devices::Ppi8255's listener
  void ppi_port_a_output(int) {}
  [[nodiscard]] int ppi_port_a_input();
  [[nodiscard]] int ppi_port_b_input() { return 0; }
  void ppi_port_c_output(int, bool, bool) {}
  [[nodiscard]] int ppi_port_c_pins() { return 0; }

private:
  devices::Ppi8255<DidaktikKompakt> ppi_;
};

} // namespace vitrine::cores::zx
