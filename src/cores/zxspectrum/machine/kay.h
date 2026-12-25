// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/machine/spectrum_base.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::zx {

// Nemo's KAY-1024 (St Petersburg, 1998): a Scorpion's idea with 1 MB, from its published circuit (docs/zxspectrum.md,
// "The KAY-1024"). &7FFD is a 128's, and its bit 7 the sixth bit of the page at &C000; &1FFD has two more, puts RAM at
// &0000 and chooses the upper half of the ROM, where TR-DOS and a menu are.
class Kay1024 final : public SpectrumBase {
public:
  explicit Kay1024(const MachineConfig& config);

  void init_rom(std::span<const std::uint8_t> image) override;
  void hard_reset() override;
  void soft_reset() override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  [[nodiscard]] bool contended_bank_paged() const override { return false; }
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  void trap_trdos(std::uint16_t addr) override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;

  static constexpr int kPages = 64;

private:
  [[nodiscard]] std::size_t rom_page() const;
  [[nodiscard]] int page_at_c000() const;
  [[nodiscard]] bool ram_low() const { return (last_1ffd & 0x01) != 0; }
};

} // namespace vitrine::cores::zx
