// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/lisa_fdc/lisa_fdc.h"
#include "devices/storage/floppy/drives/sony35/sony35.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"
#include "devices/storage/hard_disk/profile/profile_drive.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::lisa {

// The Lisa's disks: its floppy controller with a Sony drive, and a ProFile, or the hard disk inside a 2/10 that
// answers as one; and the slots they appear as. Times are counts of the machine's clock.
class Storage final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  struct Fittings {
    devices::LisaDiskController::Board board;
    devices::Sony35Drive::Model drive;
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> sequencer;
    bool hard_disk_inside;
  };
  Storage(int clock, Fittings fittings);

  [[nodiscard]] devices::LisaDiskController& controller() { return controller_; }
  [[nodiscard]] devices::ProfileDrive& profile() { return profile_; }
  // Once a scan line: the controller, and a disk that the computer has ejected.
  void tick(std::uint64_t now);

  void sync_state(emu::StateArchive& archive);

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  // ---- MediaBay ----
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  // ---- DriveActivity ----
  [[nodiscard]] std::vector<Drive> drives() const override;

private:
  static constexpr std::size_t kFloppySlot = 0;
  static constexpr std::size_t kHardDiskSlot = 1;
  using Disk = std::shared_ptr<devices::MacDisk>;
  using HardDisk = std::shared_ptr<devices::ProfileImage>;

  void insert(std::size_t slot, std::uint64_t drive_time);
  void change_disk(std::size_t slot);

  std::vector<emu::MediaSlot> slots_;
  emu::MediaQueue<Disk> disks_;
  emu::MediaQueue<HardDisk> hard_disks_;
  devices::Sony35Drive drive_;
  devices::LisaDiskController controller_;
  devices::ProfileDrive profile_;
  std::uint64_t last_accesses_ = 0;
  int hard_disk_light_ = 0;  // scan lines the light stays on for. Not state.
};

} // namespace vitrine::cores::lisa
