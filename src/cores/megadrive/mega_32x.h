// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/megadrive/cartridge.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::megadrive {

// The 32X in the console's cartridge slot: two SH-2 at 23 MHz with 256K, a picture of its own that goes over or under
// the console's, and two channels of sound by the width of pulses.
//
// It runs behind the console: whatever the console reads or writes here first lets it catch up. Times are the
// console's crystal's clocks, 7/3 of which are one of the SH-2s'.
class Mega32x {
public:
  static constexpr std::size_t kVectorBytes = 0x100;
  static constexpr std::size_t kMasterBytes = 0x800;
  static constexpr std::size_t kSlaveBytes = 0x400;
  static constexpr int kWidth = 320;
  static constexpr int kMostLines = 240;

  struct Roms {
    std::span<const std::uint8_t> vectors; // the 68000's
    std::span<const std::uint8_t> master;
    std::span<const std::uint8_t> slave;
  };
  // Of the cartridge only ROM and RAM are read here; it stays the console's.
  Mega32x(const Roms& roms, Cartridge& cartridge, bool pal, devices::StereoSynth& synth);
  ~Mega32x();
  Mega32x(const Mega32x&) = delete;
  Mega32x& operator=(const Mega32x&) = delete;

  void power_on(std::int64_t now);
  void reset(std::int64_t now); // the console's button
  void set_level(int level);    // of the sound, 256 for the whole

  // How the SH-2s' programs are run, which changes nothing of what comes out.
  void use_recompiler(bool on);

  void begin_frame(std::int64_t frame_start);
  void run_to(std::int64_t now);
  // The console's gap between two lines begins; `next` is the line after it by its counter.
  void end_line(int next, std::int64_t now);

  // 000000h to 9FFFFFh, by words; `lanes` has bit 1 for the upper byte, bit 0 for the lower.
  [[nodiscard]] std::uint16_t read(std::uint32_t address, std::uint16_t open, std::int64_t now);
  void write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);
  // A13000h to A153FFh; false if the address is the cartridge's.
  [[nodiscard]] static bool has_register(std::uint32_t address);
  [[nodiscard]] std::uint16_t read_register(std::uint32_t address, std::uint16_t open, std::int64_t now);
  void write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);

  // A line of the picture as 15 bits with bit 15 for "over the console's", or empty if there is none in the whole
  // picture.
  [[nodiscard]] std::span<const std::uint16_t> line(int index) const;

  [[nodiscard]] std::span<std::uint16_t> memory();
  [[nodiscard]] std::span<std::uint16_t> frame_buffers();
  [[nodiscard]] std::span<std::uint16_t> colours();
  // Without side effects.
  [[nodiscard]] std::uint16_t peek(std::uint32_t address) const;

  void sync_state(emu::StateArchive& archive);

  class Unit;

private:
  std::unique_ptr<Unit> unit_;
};

} // namespace vitrine::cores::megadrive
