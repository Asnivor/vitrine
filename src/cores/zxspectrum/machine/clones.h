// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2013 Cesar Hernandez Bano
// Derived from: ZEsarUX @ f5066dbb53 operaciones.c, ula.c, cores/core_spectrum.c, machines/didaktikgama.c
//               (github.com/chernandezba/zesarux)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/io/ppi8255/ppi8255.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::zx {

// A 48K Spectrum made by someone else: its memory map and its ports, which are the 48K's (docs/zxspectrum.md, "The
// 48K clones"). The TK90X and TK95 are this and their own ULA's timing (Ula); the others change more.
class Clone48 : public SpectrumBase {
public:
  explicit Clone48(const MachineConfig& config) : SpectrumBase(config) {}

  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] bool is_contended(std::uint16_t addr) const override { return (addr & 0xC000) == 0x4000; }
  [[nodiscard]] bool contended_bank_paged() const override { return false; }
  [[nodiscard]] bool is_in_48k_mode() const override { return true; }
  void rebuild_memory_map() override;
  void hard_reset() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;

protected:
  // The RAM bank the CPU sees in a 16K page (1 to 3).
  [[nodiscard]] std::size_t bank_at(int page) const {
    return page == 1 ? 0 : upper_banks_at + static_cast<std::size_t>(page) - 2;
  }
};

// Investronica's Inves Spectrum+ (Spain, 1986), made round a gate array of its own that copies the ULA only roughly.
class InvesSpectrum final : public Clone48 {
public:
  explicit InvesSpectrum(const MachineConfig& config) : Clone48(config) {}

  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  void rebuild_memory_map() override;
  void hard_reset() override;
  void soft_reset() override;
  void on_interrupt() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;

  // The 16K of RAM under the ROM, which can be written but not read.
  static constexpr std::size_t kHiddenBank = 3;

private:
  void fill_ram();
  [[nodiscard]] std::uint8_t& ram_at(std::uint16_t addr);
};

// Didaktik Skalica's Gama (Czechoslovakia, 1987): a 48K with Sinclair's own ULA, a second 32K for &8000-&FFFF, and an
// 8255 that chooses between the two and has the joystick and printer on its other pins.
class DidaktikGama final : public Clone48 {
public:
  explicit DidaktikGama(const MachineConfig& config) : Clone48(config), ppi_(*this) {}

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

  static constexpr std::size_t kFirstUpperBank = 1;
  static constexpr std::size_t kSecondUpperBank = 3;

private:
  void reset_ppi();
  void page_upper_banks();

  devices::Ppi8255<DidaktikGama> ppi_;
};

[[nodiscard]] std::unique_ptr<SpectrumBase> make_clone_machine(const MachineConfig& config);

} // namespace vitrine::cores::zx
