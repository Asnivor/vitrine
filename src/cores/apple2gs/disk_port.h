// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2gs/smartport.h"
#include "cores/apple2gs/timing.h"
#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/drives/apple/apple_drives.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::apple2gs {

// The disk port: the IWM and what hangs on it. Two 3.5" drives answer while the disk register at $C031 selects them;
// otherwise the lines go through to the SmartPort hard disks and the two 5.25" drives.
class DiskPort {
public:
  DiskPort() {
    iwm_.connect(0, &connectors_[0], 0);
    iwm_.connect(1, &connectors_[1], 0);
  }
  DiskPort(const DiskPort&) = delete; // the IWM's connections point into it
  DiskPort& operator=(const DiskPort&) = delete;

  void reset(std::uint64_t time);
  std::uint8_t read(int address, std::uint64_t time) { return iwm_.read(address, time); }
  void write(int address, std::uint8_t value, std::uint64_t time) { iwm_.write(address, value, time); }
  [[nodiscard]] std::uint8_t peek(int address) const { return iwm_.peek(address); }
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

private:
  // What the IWM sees behind each of its two enable lines: whatever $C031 has put there.
  class Connector final : public devices::IwmDrive {
  public:
    Connector(DiskPort& port, int drive) : port_(port), drive_(drive) {}
    std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) override { return port_.next_flux(time, limit); }
    void begin_write(std::uint64_t /*time*/) override {}
    void write_cell(std::uint64_t time, bool flux) override { port_.write_cell(time, flux); }
    void end_write(std::uint64_t /*time*/) override { port_.end_write(); }
    bool sense(std::uint64_t time) override { return port_.sense(time); }
    void set_phases(std::uint64_t time, std::uint8_t phases) override { port_.set_phases(phases, time); }
    void set_enabled(std::uint64_t time, bool enabled) override { port_.enable(enabled ? drive_ : 0, time); }

  private:
    DiskPort& port_;
    int drive_;
  };

  class Q3 final : public devices::IwmBusClock {
  public:
    std::uint64_t after(std::uint64_t time, unsigned count) override { return q3_time(q3_count(time) + count); }
  };

  static constexpr unsigned kClocksPerFclk = 2; // the machine's 14.318 MHz over the IWM's 7.159
  std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit);
  void write_cell(std::uint64_t time, bool flux);
  void end_write();
  bool sense(std::uint64_t time);
  void set_phases(std::uint8_t phases, std::uint64_t time);
  void enable(int drive, std::uint64_t time);

  static constexpr std::uint8_t kHeadSelect = 0x80, kSelect35 = 0x40;

  [[nodiscard]] bool selects_35() const { return (register_ & kSelect35) != 0; }
  // The drive the lines reach, or nothing.
  [[nodiscard]] devices::AppleDrive35* current_35();
  [[nodiscard]] devices::AppleDrive525* current_525();
  void route(std::uint64_t time);

  std::array<Connector, 2> connectors_{Connector(*this, 1), Connector(*this, 2)};
  Q3 q3_;
  devices::Iwm iwm_{kClocksPerFclk, &q3_};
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
