// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "cores/ti99/disk.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::geneve {

// One of the disk card's drives, as a slot. The card has the disks.
class DriveSlot final : public SlotDevice {
public:
  DriveSlot(ti99::DiskCard& card, std::size_t drive)
      : card_(card), drive_(drive), slot_{"dsk" + std::to_string(drive + 1),
                                          "Disk drive DSK" + std::to_string(drive + 1), ti99::disk_extensions()} {}

  [[nodiscard]] const emu::MediaSlot& slot() const override { return slot_; }
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    return card_.add(drive_, image, std::move(name));
  }
  void select(std::optional<std::size_t> index) override { card_.select(drive_, index); }
  void remove(std::size_t index) override {
    queue().remove(index);
    card_.select(drive_, queue().current());
  }
  [[nodiscard]] std::vector<std::string> names() const override { return queue().names(); }
  [[nodiscard]] std::optional<std::size_t> current() const override { return queue().current(); }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    return card_.written(drive_, index);
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    return devices::merge_flux_streams(files);
  }

private:
  [[nodiscard]] emu::MediaQueue<ti99::DiskMedium>& queue() const { return card_.disks_[drive_]; }

  ti99::DiskCard& card_;
  std::size_t drive_;
  emu::MediaSlot slot_;
};

// The drives' lamps and sounds.
class DriveWatch final : public emu::DriveActivity, public emu::DriveLight {
public:
  explicit DriveWatch(const ti99::DiskCard& card) : card_(card) {}

  [[nodiscard]] std::vector<Drive> drives() const override {
    std::vector<Drive> result;
    for (std::size_t index = 0; index < static_cast<std::size_t>(card_.drive_count()); ++index) {
      const auto& drive = card_.drives_[index];
      result.push_back({"5.25inch", drive.motor_on, drive.disk != nullptr, drive.steps_taken, 6, 0,
                        drive.current_cylinder()});
    }
    return result;
  }
  [[nodiscard]] bool light_on() const override {
    for (const auto& drive : card_.drives_) {
      if (drive.motor_on) {
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  const ti99::DiskCard& card_;
};

} // namespace vitrine::cores::geneve
