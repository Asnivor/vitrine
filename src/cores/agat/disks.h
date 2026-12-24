// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/agat840/agat840.h"
#include "devices/storage/floppy/controllers/disk2/disk2.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::agat {

// A disk of either kind.
struct AgatDisk {
  std::unique_ptr<devices::apple_disk::Image> small; // 140K, an Apple II's
  std::unique_ptr<devices::agat_disk::Image> large;  // 840K
};

// The machine's two disk controllers and their drives, two each. A slot takes either kind of disk and puts it in the
// drive of its number that it fits.
class Disks final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr std::size_t kSlots = 2;

  Disks(bool has_small, bool has_large);

  void attach(SlotBay& bay);
  void reset();
  void tick() {
    if (has_small_) {
      small_.tick(devices::Agat840::kCycleClocks, 1);
    }
    if (has_large_) {
      large_.tick();
    }
  }
  [[nodiscard]] devices::Disk2& small() { return small_; }
  [[nodiscard]] devices::Agat840& large() { return large_; }
  [[nodiscard]] bool has_small() const { return has_small_; }
  [[nodiscard]] bool has_large() const { return has_large_; }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity: the 840K drives, then the 140K ones ----
  [[nodiscard]] std::vector<Drive> drives() const override;

  // ---- emu::DiskInfo, by slot ----
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kSlots); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override;

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  class Slot final : public QueuedSlot<AgatDisk> {
  public:
    Slot(emu::MediaSlot slot, Disks& disks, std::size_t number)
        : QueuedSlot(std::move(slot)), disks_(disks), number_(number) {}

    std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
    [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
    [[nodiscard]] std::optional<bool> write_protected() const override;
    bool set_write_protected(bool on) override;

    [[nodiscard]] const AgatDisk* disk() const;
    [[nodiscard]] std::string disk_name() const;
    void mount();
    void sync_state(emu::StateArchive& archive);

  private:
    void changed(bool restored) override;

    Disks& disks_;
    std::size_t number_;
  };

  const bool has_small_;
  const bool has_large_;
  devices::Disk2 small_;
  devices::Agat840 large_;
  std::array<Slot, kSlots> slots_;
};

} // namespace vitrine::cores::agat
