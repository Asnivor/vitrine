// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/core.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// A Commodore 1541 as device 8 on a machine's serial bus, with its disk slot and what the frontend shows of it. The
// machine calls catch_up() with its clock before it reads or drives the bus, then lines().
class CbmDrive final : public QueuedSlot<std::shared_ptr<devices::GcrDisk>>,
                       public emu::DriveActivity,
                       public emu::DiskInfo,
                       public emu::DriveLight {
public:
  // `rom` is the 16K DOS; `clock_hz` a multiple of the drive's 1 MHz.
  CbmDrive(std::vector<std::uint8_t> rom, std::int64_t clock_hz);

  void power_on(std::int64_t now);
  void reset(std::int64_t now);

  void catch_up(std::int64_t now);
  // The lines the machine pulls low.
  void drive_bus(const devices::IecLines& pulled) { drive_.set_bus(pulled); }
  [[nodiscard]] bool pulls_clock() const { return drive_.pulls_clk(); }
  [[nodiscard]] bool pulls_data() const { return drive_.pulls_data(); }

  void sync_state(emu::StateArchive& archive);

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return 1; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int /*drive*/) const override { return slot_.id; }
  [[nodiscard]] bool light_on() const override { return drive_.led(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  // The firmware a core with this drive declares, under its own ids ("<core>.1541ii" and so on), and the DOS it
  // finds of them: the 1541-II's, or else the first 1541's in its two halves.
  using Firmware = std::function<std::optional<std::vector<std::uint8_t>>(const std::string& id)>;
  [[nodiscard]] static std::vector<emu::FirmwareRequirement> firmware(const std::string& core);
  [[nodiscard]] static std::optional<std::vector<std::uint8_t>> find_rom(const std::string& core,
                                                                         const Firmware& firmware);

private:
  void changed(bool restored) override;

  devices::Cbm1541 drive_;
  std::int64_t ticks_per_cycle_;
  std::int64_t caught_up_ = 0;
  std::uint64_t steps_ = 0;
  std::uint64_t bumps_ = 0;
  mutable const devices::GcrDisk* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<Report> report_;
};

} // namespace vitrine::cores
