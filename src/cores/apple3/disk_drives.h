// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/disk2/disk2.h"
#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::apple3 {

// One drive's disks.
class DiskSlot final : public QueuedSlot<std::shared_ptr<devices::apple_disk::Image>> {
public:
  DiskSlot(emu::MediaSlot slot, devices::Disk2& controller, unsigned drive)
      : QueuedSlot(std::move(slot)), controller_(controller), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] std::optional<emu::DiskInfo::Report> report() const;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  devices::Disk2& controller_;
  unsigned drive_;
};

// The Disk II controller on the main board, with the drive in the case and up to three outside it. Two lines of its own
// choose among the outside ones (MAME's wozfdc.cpp, BSD-3-Clause, for what the addresses do).
class DiskDrives final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr unsigned kMostDrives = devices::Disk2::kMostDrives;
  static constexpr std::size_t kSequencerSize = 256;

  // `first` is what the first drive's slot is called.
  explicit DiskDrives(unsigned fitted, const std::string& first = "Disk drive (built in)");

  void attach(SlotBay& bay);
  void set_sequencer(std::span<const std::uint8_t, kSequencerSize> prom) { controller_.set_sequencer(prom); }
  void reset();
  void tick(unsigned master_clocks) { controller_.tick(master_clocks); }

  // C0E0 to C0EF.
  std::uint8_t access(unsigned port, bool writing = false, std::uint8_t value = 0);
  // C0D0 to C0D7: which outside drive.
  void choose(unsigned port);

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(fitted_); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<unsigned>(drive)); }
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] bool holds_disk(unsigned drive) const { return controller_.drive(drive).image != nullptr; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  static std::string slot_id(unsigned drive) { return "disk" + std::to_string(drive + 1); }
  void select();

  unsigned fitted_;
  devices::Disk2 controller_{false, kMostDrives};
  std::array<std::unique_ptr<DiskSlot>, kMostDrives> slots_;
  unsigned outside_ = 0;   // the two lines
  bool internal_ = false;  // port 10 was the last of 10 and 11
};

} // namespace vitrine::cores::apple3
