// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ 03457d4d80
//               machines/hc2000.c, as extended by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the
//               configuration port and the memory map
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/clones.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::zx {

// ICE Felix's HC computers (Romania, 1985 to 1994): 48K Spectrums in discrete logic, whose video doesn't hold the
// processor. The HC-85 and HC-90 are no more than that. The HC-91 and HC-2000 have 64K and two ports for CP/M: one
// chooses which half of a 32K EPROM is seen, and whether at &0000 or (its upper 8K) at &E000, and where the screen is;
// the other shows the RAM at &E000, under the EPROM, at &C000 instead (docs/zxspectrum.md, "The HCs"). ICE Felix's
// disk interface (inside an HC-2000) is an Interface 1 with a floppy controller for its Microdrives.
class HcMachine final : public Clone48 {
public:
  explicit HcMachine(const MachineConfig& config) : Clone48(config) {}

  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  void rebuild_memory_map() override;
  void reset_line() override;
  void hard_reset() override;
  void soft_reset() override;
  void prepare_for_snapshot() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_model_state(emu::StateArchive& ar) override;

  // The RAM at &0000 while the EPROM is at &E000.
  static constexpr std::size_t kLowBank = 3;

private:
  void reset_logic();
  [[nodiscard]] bool has_cpm_logic() const;
  [[nodiscard]] bool eprom_high() const { return (configuration_ & 0x02) != 0; }
  [[nodiscard]] const std::uint8_t* eprom(std::uint16_t offset) const { return &rom[configuration_ & 0x01][offset]; }

  std::uint8_t configuration_ = 0; // port &7E
  bool ram_shifted_ = false;       // &C7 written last, not &C5
};

} // namespace vitrine::cores::zx
