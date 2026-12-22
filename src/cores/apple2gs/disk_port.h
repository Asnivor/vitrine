// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2gs/smartport.h"
#include "cores/apple2gs/timing.h"
#include "devices/storage/floppy/controllers/iwm_gs/iwm_gs.h"
#include "devices/storage/floppy/drives/apple/apple_drives.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::apple2gs {

// The disk port: the IWM and what hangs on it. Two 3.5" drives answer while the disk register at $C031 selects them;
// otherwise the lines go through to the SmartPort hard disks and the two 5.25" drives.
class DiskPort {
public:
  DiskPort() : iwm_(*this) {}

  void reset(std::uint64_t time);
  std::uint8_t read(int address, std::uint64_t time) { return iwm_.read(address, time); }
  void write(int address, std::uint8_t value, std::uint64_t time) { iwm_.write(address, value, time); }
  [[nodiscard]] std::uint8_t peek(std::uint64_t time) { return iwm_.peek(time); }
  void run_to(std::uint64_t time) { iwm_.sync(time); }

  // $C031: bit 7 the 3.5" drives' head select, bit 6 the 3.5" drives themselves.
  void set_register(std::uint8_t value, std::uint64_t time);
  [[nodiscard]] std::uint8_t disk_register() const { return register_; }

  devices::AppleDrive525& drive525(int drive) { return drives525_[static_cast<std::size_t>(drive)]; }
  devices::AppleDrive35& drive35(int drive) { return drives35_[static_cast<std::size_t>(drive)]; }
  [[nodiscard]] const devices::AppleDrive525& drive525(int drive) const {
    return drives525_[static_cast<std::size_t>(drive)];
  }
  [[nodiscard]] const devices::AppleDrive35& drive35(int drive) const {
    return drives35_[static_cast<std::size_t>(drive)];
  }
  // How many 3.5-inch drives are plugged in: none to two.
  void set_drives_35(int count) { drives_fitted_35_ = count; }
  SmartPortDisks& hard_disks() { return hard_disks_; }
  [[nodiscard]] const SmartPortDisks& hard_disks() const { return hard_disks_; }
  // The machine has ejected a 3.5" drive's disk since the last call.
  [[nodiscard]] bool take_ejected(int drive);

  void sync_state(emu::StateArchive& archive);

  // ---- IwmGs's Host ----
  bool iwm_next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at);
  void iwm_write_bit(std::uint64_t time, bool transition);
  void iwm_write_end(std::uint64_t time);
  bool iwm_sense(std::uint64_t time);
  void iwm_phases(std::uint8_t phases, std::uint64_t time);
  void iwm_enable(int drive, std::uint64_t time);
  std::uint64_t iwm_q3_count(std::uint64_t time) { return q3_count(time); }
  std::uint64_t iwm_q3_time(std::uint64_t count) { return q3_time(count); }

private:
  static constexpr std::uint8_t kHeadSelect = 0x80, kSelect35 = 0x40;

  [[nodiscard]] bool selects_35() const { return (register_ & kSelect35) != 0; }
  // The drive the lines reach, or nothing.
  [[nodiscard]] devices::AppleDrive35* current_35();
  [[nodiscard]] devices::AppleDrive525* current_525();
  void route(std::uint64_t time);

  devices::IwmGs<DiskPort> iwm_;
  std::array<devices::AppleDrive525, 2> drives525_;
  std::array<devices::AppleDrive35, 2> drives35_;
  SmartPortDisks hard_disks_;
  std::uint8_t register_ = 0;
  std::uint8_t phases_ = 0;
  std::int32_t drives_fitted_35_ = 2;
  std::int32_t drive_ = 0; // the enable line that is low: 0 is neither
  std::array<bool, 2> ejected_{};
};

} // namespace vitrine::cores::apple2gs
