// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/drives/luxor_55_21046/luxor_55_21046.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/luxor/abc_dos.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// Luxor's disk units (the ABC 830, 832 and 838) on a machine's ABC bus: the controller card, its two drives' slots and
// what the frontend shows of them. The slots are there without a unit too, so that a disk can say which one it needs.
class LuxorDrives final : public emu::DriveActivity, public emu::DiskInfo {
public:
  using Unit = devices::Luxor5521046::Unit;
  static constexpr std::size_t kDrives = 2;

  // The setting's values ("none", "abc830", "abc832", "abc838") and the card's ROM.
  static std::optional<Unit> unit_named(std::string_view name);
  static const char* unit_name(Unit unit);
  static emu::FirmwareRequirement firmware(const std::string& core, bool required);
  static std::vector<std::uint8_t> find_rom(const std::string& core, const emu::CoreCreateParams& params);
  // The unit a disk was written for.
  static Unit unit_for(const devices::FluxDisk& disk);

  // `rom` is empty without a unit. A disk for another unit is refused with the preset `preset_prefix` + its name.
  LuxorDrives(std::optional<Unit> unit, std::vector<std::uint8_t> rom, std::int64_t clock_hz,
              std::string preset_prefix);

  void attach(SlotBay& bay);
  // The card on the bus, or null.
  [[nodiscard]] devices::Luxor5521046* card() { return card_.get(); }
  [[nodiscard]] bool busy() const { return card_ != nullptr && card_->active(); }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return card_ != nullptr ? static_cast<int>(kDrives) : 0; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<std::size_t>(drive)); }

private:
  struct Medium {
    std::shared_ptr<devices::FluxDisk> disk;
    devices::AbcSectorOrder order; // of the image it came from
  };

  // One drive's queue of disks.
  class Slot final : public QueuedSlot<Medium> {
  public:
    Slot(LuxorDrives& drives, std::size_t index);

    std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
    [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
    [[nodiscard]] std::optional<std::vector<std::uint8_t>>
    merge_files(std::span<const emu::NamedFile> files) const override;
    [[nodiscard]] std::optional<bool> write_protected() const override;
    bool set_write_protected(bool on) override;
    [[nodiscard]] std::string current_name() const;
    void sync_state(emu::StateArchive& archive);

  private:
    void changed(bool restored) override;

    LuxorDrives& drives_;
    std::size_t index_;
  };

  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  static std::string slot_id(std::size_t drive) { return "disk" + std::to_string(drive); }
  void check_unit(const devices::FluxDisk& disk) const;

  std::string preset_prefix_;
  std::unique_ptr<devices::Luxor5521046> card_;
  std::array<Slot, kDrives> slots_;
  mutable std::array<CachedReport, kDrives> reports_;
};

// The drive light of a machine with a cassette recorder and these drives: the disks' while they work, else the tape's.
class TapeAndLuxorLight final : public emu::DriveLight {
public:
  TapeAndLuxorLight(const emu::DriveLight& tape, const LuxorDrives& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : tape_.light_label(); }

private:
  const emu::DriveLight& tape_;
  const LuxorDrives& disks_;
};

} // namespace vitrine::cores
