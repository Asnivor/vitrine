// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 1999-2016 Philip Kendall, Fredrick Meunier, Witold Filipczyk, Darren Salt
// Copyright (c) 2015 Stuart Brady, Adrien Destugues
// Derived from: Fuse @ be08653c4b
//               machines/tc2068.c, machines/tc2048.c, peripherals/scld.c (fuse-emulator.sourceforge.net)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/hardware/timex_dock.h"
#include "cores/zxspectrum/machine/spectrum_base.h"

#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::zx {

// The Timex machines (docs/zxspectrum.md, "The Timex machines"): a Spectrum whose ULA is Timex's SCLD, which adds
//   port &FF (DEC): bits 0-2 the picture (Ula's Timex modes), 3-5 the 512-pixel mode's colours, 6 the frame interrupt
//                   held off, 7 the bank the horizontal select register pages: 0 the DOCK, 1 the EXROM
//   port &F4 (HSR): a bit for each 8K chunk of the CPU's 64K: 0 the HOME bank, 1 the DOCK or EXROM
// On the TC2068 and TS2068, with their 24K of ROM (16K HOME, 8K EXROM), there are the cartridge connector (the DOCK)
// and an AY-3-8912 at &F5 (register) and &F6 (data), the two joystick ports on its port A. The TC2048 has a 16K ROM
// (the 48K's with a few bytes changed), no connector or AY, and a built-in Kempston joystick port.
class TimexMachine final : public SpectrumBase {
public:
  explicit TimexMachine(const MachineConfig& config);

  void init_rom(std::span<const std::uint8_t> image) override;

  std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  std::uint8_t fetch_screen_memory(std::uint16_t addr) override { return ram[0][addr & 0x3FFF]; }
  // The SCLD holds the CPU's clock for &4000-&7FFF whichever bank is there (Fuse's scld_set_exrom_dock_contention).
  bool is_contended(std::uint16_t addr) const override { return (addr & 0xC000) == 0x4000; }
  bool contended_bank_paged() const override { return false; }
  bool is_in_48k_mode() const override { return true; }
  void rebuild_memory_map() override;

  void hard_reset() override;
  void reset_line() override;

  std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;

  [[nodiscard]] TimexDock* dock() override { return has_dock_ ? &dock_ : nullptr; }
  [[nodiscard]] std::uint8_t horizontal_select() const override { return horizontal_select_; }
  void restore_timex(std::uint8_t horizontal_select, std::uint8_t display_control) override;
  void sync_model_state(emu::StateArchive& ar) override;

private:
  // The chunk at `addr`: a place to read, and whether it can be written (null: nothing there).
  struct Mapped {
    std::uint8_t* bytes = nullptr;
    bool writable = false;
  };
  [[nodiscard]] Mapped mapped(std::uint16_t addr);
  void set_display_control(std::uint8_t value);
  [[nodiscard]] std::uint8_t joystick_pins() const;

  bool has_dock_; // the 2068s: the connector, the EXROM and the AY
  TimexDock dock_;
  std::uint8_t horizontal_select_ = 0; // port &F4
  std::uint16_t sound_port_ = 0;       // the address of the AY read in progress: A8 and A9 pick the joystick
};

[[nodiscard]] std::unique_ptr<SpectrumBase> make_timex_machine(const MachineConfig& config);

} // namespace vitrine::cores::zx
