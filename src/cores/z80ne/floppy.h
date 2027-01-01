// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace vitrine::cores {

// The LX390 floppy disk interface: a Western Digital FD1771 (FM, single density) at ports D0-D3 and D7, with its
// drive latch at D6 (bits 0-3 select one of up to four 5.25-inch single-sided drives, bit 5 the side; a write starts
// the selected drive's motor and deselects the others). The shared WD1772 in its FD1771 mode (set_1771) gives the
// chip's FM behaviour, 1770 step rates and motor handling by the interface. Reading port D6 releases the boot ROM's
// shadow over the RAM at 0000-03FF (the monitor's ENH line), which the machine does.
//
// Its ROM, EP390/EP1390/EP2390, at F000-F3FF, is the machine's; the disks are IMD, DMK or JV1/JV3, and what the
// machine writes goes back as an image (IMD, the machine's own).
class Lx390 final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr int kDrives = 4;

  Lx390(SlotBay& bay, std::int64_t clock_hz);

  void catch_up(std::int64_t now);
  void reset(std::int64_t now);

  // Ports D0-D7 (offset = port - 0xD0).
  [[nodiscard]] std::uint8_t read(std::int64_t now, int offset);
  void write(std::int64_t now, int offset, std::uint8_t value);

  [[nodiscard]] int selected_drive() const { return selected_; }
  [[nodiscard]] std::size_t slot_id(int drive) const { return static_cast<std::size_t>(drive) % kDrives; }
  [[nodiscard]] bool motor_on() const;

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return kDrives; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return "disk" + std::to_string(slot_id(drive) + 1);
  }
  [[nodiscard]] bool light_on() const override { return motor_on() || controller_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  void sync_state(emu::StateArchive& archive);

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  void command(std::uint8_t value);
  void select_drives(std::uint8_t value);
  void advance_controller(std::int64_t now);
  void set_motors(bool on);
  void point_controller();
  static devices::FloppyDriveProfile drive_profile() { return {40, 1, 300, 1, 12, 15}; }

  FluxStationSetup setup_;
  devices::Wd1772 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<FluxSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  std::int64_t motor_until_ = 0; // when the motors' one-shot ends
  int selected_ = -1;
  int side_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores
