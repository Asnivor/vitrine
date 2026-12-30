// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: ajfa
// Derived from: a MAME driver for the Hobbit @ db241df3f0,
//               src/mame/sinclair/hobbit.cpp, by ajfa (THIRD-PARTY-NOTICES.md)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/clones.h"
#include "devices/io/i8251/i8251.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine::cores::zx {

// InterCompex's Hobbit (Leningrad, 1990): a 48K with 64K of RAM, a Beta-compatible disk controller, and 64K of ROM that
// holds BASIC, a DOS, Forth or LOGO, and a "shadow" system that the hardware enters by NMI: from its keys, and at
// addresses of the BASIC ROM (docs/zxspectrum.md, "The Hobbit").
class Hobbit final : public Clone48 {
public:
  explicit Hobbit(const MachineConfig& config) : Clone48(config) {}

  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t addr) override;
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  void rebuild_memory_map() override;
  void hard_reset() override;
  void soft_reset() override;
  void prepare_for_snapshot() override;
  void trap_trdos(std::uint16_t addr) override;
  void on_nmi() override {}
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void sync_model_state(emu::StateArchive& ar) override;

  // The RAM under the ROMs: the manual's banks a and b.
  static constexpr std::size_t kLowBank = 3;

protected:
  void start_extended_keys() override { frame_key_ = 0; }
  void press_extended_key(const std::string& name) override;

private:
  // The memory configurations (the low three bits of port &0F).
  enum Configuration { kBasic = 0, kBasicToo = 1, kDos = 2, kAllRam = 3, kForth = 4, kAllRamToo = 5, kShadowB = 6,
                       kShadowA = 7 };

  [[nodiscard]] int configuration() const;
  [[nodiscard]] std::uint8_t read_low(std::uint16_t addr) const;
  void leave_shadow();
  void raise_nmi();
  void scan_keys();
  [[nodiscard]] int key_code() const;
  void reset_logic();

  std::array<std::uint8_t, 0x4000> shadow_rom_{};  // banks g (the lower half) and h
  devices::I8251 network_;                         // the network's; its /DTR chooses the screen
  bool has_shadow_ = true;                         // the 64K ROM, not the English 16K one
  std::uint8_t system_ = 0;                        // port &0F
  bool shadow_ = false;
  bool dos_ = false;
  bool nmi_pending_ = false;
  bool leaving_ = false;                           // in the shadow system's RETN
  std::uint8_t key_ = 0;                           // the last key's code; bit 7 while it is down
  std::uint8_t counter_ = 0;
  std::uint8_t row_ = 0xFF;                        // the rows the program last read, low for chosen
  std::uint8_t frame_key_ = 0;                     // one of the keys round the Spectrum's, held this frame
  std::int64_t next_scan_ = 0;
};

} // namespace vitrine::cores::zx
