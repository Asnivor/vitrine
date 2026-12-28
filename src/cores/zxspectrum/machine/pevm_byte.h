// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/byte.cpp (the ports, the ROM's corrections, the keyboard's matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/clones.h"
#include "devices/io/i8253/i8253.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::zx {

// The Byte of Brest's electromechanical works (BEMZ, Belarus, 1989 to 1995): a 48K in discrete logic with a KR580VI53,
// a copy of Intel's 8253, for music in three voices, a keyboard with ten more keys, and a BASIC that writes Cyrillic. A
// button chooses which of the ROM's bytes two small PROMs correct (docs/zxspectrum.md, "The Byte").
class PevmByte final : public Clone48 {
public:
  explicit PevmByte(const MachineConfig& config) : Clone48(config) {}

  // The 16K of BASIC, then the two PROMs, where they are there: DD66 (512 bytes) and DD71 (2K).
  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void rebuild_memory_map() override;
  void reset_line() override;
  void hard_reset() override;
  void soft_reset() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void set_volumes(int ear, int tape, int ay) override;
  void end_model_sound() override;
  void sync_model_state(emu::StateArchive& ar) override;

  // The keys that the Spectrum hasn't, on bits 5 and 7 of its half-rows.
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
  static constexpr int kVoices = 3;

  void correct_rom(bool on);
  void run_synthesizer(std::int64_t to);

  devices::I8253 synthesizer_{devices::I8253::Part::kKr580Vi53};
  std::array<devices::OneBitBeeper, kVoices> voices_{devices::OneBitBeeper("Voice1"), devices::OneBitBeeper("Voice2"),
                                                     devices::OneBitBeeper("Voice3")};
  std::int64_t synthesizer_time_ = 0; // T-states into the frame
  bool rom_corrected_ = false;        // port &1F has been read since the reset
  std::array<std::uint8_t, 8> extra_rows_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
};

} // namespace vitrine::cores::zx
