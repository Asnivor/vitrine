// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/altair/front_panel.h"
#include "cores/shared/sector_disk_slot.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/imsai_fif/imsai_fif.h"
#include "devices/storage/floppy/controllers/mits_dcdd/mits_dcdd.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::altair {

// The four 8-inch drives with their controller, MITS' for the Altair and IMSAI's own for the IMSAI, and what the
// frontend shows of them.
class DiskDrives final : public emu::DriveActivity, public emu::DiskInfo, public emu::DriveLight {
public:
  static constexpr std::size_t kDrives = 4;

  DiskDrives(Model model, devices::ImsaiFif::Memory memory);

  void attach(SlotBay& bay);
  [[nodiscard]] devices::MitsDcdd& mits() { return mits_; }
  [[nodiscard]] devices::ImsaiFif& imsai() { return imsai_; }
  [[nodiscard]] bool has_disk(std::size_t drive) const { return slots_[drive].disk() != nullptr; }
  void reset();
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(slots_.size()); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].slot().id;
  }
  [[nodiscard]] bool light_on() const override { return is_mits_ ? mits_.head_loaded() : imsai_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  template <std::size_t... Index>
  static std::array<SectorDiskSlot, kDrives> make_slots(DiskDrives& drives, std::index_sequence<Index...>) {
    return {drives.make_slot(Index)...};
  }
  [[nodiscard]] SectorDiskSlot make_slot(std::size_t index);

  bool is_mits_;
  devices::MitsDcdd mits_;
  devices::ImsaiFif imsai_;
  std::array<SectorDiskSlot, kDrives> slots_;
};

} // namespace vitrine::cores::altair
