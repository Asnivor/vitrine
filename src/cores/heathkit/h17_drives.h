// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/h17/h17.h"
#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::heathkit {

// One of the H-17's drives as a slot for H8D images.
class H17Slot final : public QueuedSlot<std::shared_ptr<devices::HardSectorDisk>> {
public:
  H17Slot(emu::MediaSlot slot, devices::H17Controller::Drive& drive) : QueuedSlot(std::move(slot)), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] std::string current_name() const;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  devices::H17Controller::Drive& drive_;
};

// The H-17 with its three drives, and what the frontend shows of them.
class H17Drives final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  H17Drives();

  void attach(SlotBay& bay);
  [[nodiscard]] devices::H17Controller& controller() { return controller_; }
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(slots_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].slot().id;
  }
  [[nodiscard]] bool light_on() const override { return controller_.motor() && controller_.selected() >= 0; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  devices::H17Controller controller_;
  std::array<H17Slot, devices::H17Controller::kDrives> slots_;
};

} // namespace vitrine::cores::heathkit
