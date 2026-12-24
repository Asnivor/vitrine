// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::kc87 {

// Robotron's floppy module: a U8272 (a uPD765) at ports 98 to 9F without DMA or interrupts, its extra register at A0
// (the two motors, terminal count and the chip's reset), and two 80-track double-sided drives.
class FloppyModule final : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  explicit FloppyModule(std::int64_t clock_hz);

  void attach(SlotBay& bay);
  void reset(std::int64_t now);

  [[nodiscard]] static bool takes_port(std::uint8_t port) {
    return (port & 0xF8) == 0x98 || (port & 0xF8) == 0xA0;
  }
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port, std::int64_t now);
  void write_port(std::uint8_t port, std::uint8_t value, std::int64_t now);
  // Brings the chip up to `now`: once a frame, and before each access.
  void catch_up(std::int64_t now);
  [[nodiscard]] bool busy() const { return controller_.active(); }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return "disk" + std::to_string(drive + 1); }

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  devices::Upd765 controller_;
  std::array<devices::FloppyDrive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  std::uint8_t control_ = 0; // port A0
  mutable std::array<CachedReport, kDrives> reports_;
};

} // namespace vitrine::cores::kc87
