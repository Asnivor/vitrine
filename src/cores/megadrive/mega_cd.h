// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/, Copyright (c) 2004-2025 ares team, Near et al
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/, Copyright (c) 2026 krikzz

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"
#include "devices/storage/optical/laserdisc/laser_picture.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::megadrive {

// The Mega-CD beside the console: a second 68000 at 12.5 MHz with 512K, 256K that go from one processor to the other,
// the disc drive, a chip that turns and scales pictures, and Ricoh's sound chip.
//
// It runs behind the console: whatever the console reads or writes here first lets it catch up. Times are the console's
// 68000's cycles.
class MegaCd {
public:
  static constexpr std::size_t kBiosBytes = 0x20000;
  static constexpr std::size_t kBackupBytes = 0x2000;

  // `crystal` is the console's, seven of whose clocks are a cycle.
  // `laser`: in a LaserActive, whose player has registers of its own.
  MegaCd(std::span<const std::uint8_t> bios, int crystal, devices::StereoSynth& synth, bool laser = false);
  ~MegaCd();
  MegaCd(const MegaCd&) = delete;
  MegaCd& operator=(const MegaCd&) = delete;

  void power_on(std::int64_t now);
  void reset(std::int64_t now); // the console's button
  void insert(const devices::optical::CdImage* disc, bool restored);
  // One side of a LaserDisc, or null, for a LaserActive.
  void insert(const devices::optical::LaserSide* side, bool restored);
  [[nodiscard]] devices::optical::LaserPicture laser_picture() const;
  void set_levels(int disc, int samples); // 256 for the whole

  // Up to the end of the console's frame, which began at `frame_start`; before the synth's frame ends.
  void begin_frame(std::int64_t frame_start);
  void run_to(std::int64_t now);
  void finish_sound(std::int64_t now);

  // The expansion port's 4M, by words; `lanes` has bit 1 for the upper byte, bit 0 for the lower.
  [[nodiscard]] std::uint16_t read(std::uint32_t address, std::uint16_t open, std::int64_t now);
  void write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);
  // For the video chip's copying, which doesn't wait for the word RAM and gets the word before.
  [[nodiscard]] std::uint16_t read_copying(std::uint32_t address, std::int64_t now);
  // A12000h to A120FFh.
  [[nodiscard]] std::uint16_t read_register(std::uint32_t address, std::int64_t now);
  void write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now);

  [[nodiscard]] std::span<std::uint16_t> program_ram();
  [[nodiscard]] std::span<std::uint16_t> word_ram();
  [[nodiscard]] std::span<std::uint8_t> sample_ram();
  [[nodiscard]] std::span<std::uint8_t> backup_ram();
  // Without side effects.
  [[nodiscard]] std::uint16_t peek(std::uint32_t address) const;

  void sync_state(emu::StateArchive& archive);

  class Unit;

private:
  std::unique_ptr<Unit> unit_;
};

// The console's own backup RAM as its BIOS formats it, with nothing on it. A new console's is empty, and some games
// (Sonic CD) then stop and send the player to the BIOS's menu.
std::span<const std::uint8_t> formatted_backup();

} // namespace vitrine::cores::megadrive
