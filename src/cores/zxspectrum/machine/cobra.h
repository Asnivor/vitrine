// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ a624495c5e
//               machines/cobra.c and display.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the
//               memory map and the 80-column picture
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/clones.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::zx {

class CobraDisk;

// The CoBra (Brasov, Romania, 1987 on): a Spectrum in discrete logic with 80K of RAM, a floppy board and CP/M. The
// machine has no paging port. Bit 7 of the Z80's R register, which the processor puts on the bus with every refresh,
// chooses the memory map, with bit 6 of port &FE as it was when R's bit fell (docs/zxspectrum.md, "The CoBra").
class Cobra final : public Clone48 {
public:
  explicit Cobra(const MachineConfig& config);

  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  void rebuild_memory_map() override;
  void hard_reset() override;
  void soft_reset() override;
  void reset_line() override;
  void prepare_for_snapshot() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t push_bus() override;
  void on_opcode(std::uint8_t opcode) override;
  void on_instruction_end() override;
  void draw_picture(const Ula::Canvas& canvas, int from, int to) override;

  // The RAM at &0000 in BASIC (a copy of its ROM, which can't be written) and in CP/M.
  static constexpr std::size_t kLowBank = 3;
  // The RAM behind the screen's, seen in its place with bit 6 of port &FE low.
  static constexpr std::size_t kSpareBank = 4;

private:
  enum class Map : std::uint8_t {
    Boot,  // the EPROMs at &0000 and &4000, kLowBank at &8000 and the screen at &C000
    Cpm,   // RAM everywhere, the screen at &4000
    Basic, // a 48K Spectrum
  };
  void set_map(Map map);
  void refresh(bool r7);
  [[nodiscard]] CobraDisk& board();
  // The bank at a 16K page; -1 to -2 for the first and second EPROM.
  [[nodiscard]] int bank_of(int page) const;
  [[nodiscard]] std::uint32_t colour_at(int x, int line) const;
  void sync_model_state(emu::StateArchive& ar) override;

  Map map_ = Map::Boot;
  bool r7_ = false;      // R's bit 7 as the last refresh had it
  bool r7_known_ = true; // (a snapshot's R changes nothing)
  std::uint8_t last_opcode_ = 0;
};

} // namespace vitrine::cores::zx
