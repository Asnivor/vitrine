// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

// A disk as an image of its sectors one after another, in the order of their numbers; what can't be read is nought.
[[nodiscard]] std::vector<std::uint8_t> raw_from_flux(const devices::FluxDisk& disk,
                                                      const devices::DiskGeometry& geometry);

// The drives of a disk station: 80 tracks and 5.25 inches unless the machine says otherwise.
struct DiskMechanism {
  const devices::FloppyDriveProfile& profile = devices::FloppyDriveProfile::kFloppy525;
  const char* kind = "5.25inch"; // which drive's sounds it makes
  // Disks of 40 tracks are read two steps to a track, as their makers' own loaders did in a drive of 80 (the SMC-777).
  bool two_steps_for_40_tracks = false;
  int first_unit = 0; // the number by which a uPD765 selects the first drive
  int drives = 2;     // how many are fitted: one (the NC200) or two
  int first_slot = 0; // zero-based offset of this unit's media slots
};

// One floppy drive's slot: its disks, the one in, and each written disk back as an image of the machine's own raw
// format (its sectors one after another, cylinder by cylinder with the sides together).
class DiskSlot final : public QueuedSlot<std::shared_ptr<devices::FluxDisk>> {
public:
  using Load = std::function<devices::FluxDisk(std::span<const std::uint8_t> image, std::string_view name)>;

  // `extensions[0]` names the format a changed disk is saved in: D88, an Extended DSK (edsk), or the raw one, which has
  // no header and whose geometry says what is in it.
  DiskSlot(emu::MediaSlot slot, devices::DiskGeometry geometry, devices::FloppyDrive& drive,
           bool two_steps_for_40_tracks = false, Load load = {})
      : QueuedSlot(with_flux_images(std::move(slot))), geometry_(geometry), drive_(drive),
        two_steps_for_40_tracks_(two_steps_for_40_tracks), load_(std::move(load)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] std::string current_name() const;
  void sync_state(emu::StateArchive& archive);

private:
  // Every machine takes the flux images, besides its own.
  static emu::MediaSlot with_flux_images(emu::MediaSlot slot);
  void changed(bool restored) override;

  devices::DiskGeometry geometry_;
  devices::FloppyDrive& drive_;
  const bool two_steps_for_40_tracks_;
  const Load load_;
};

// One or two floppy drives with their slots, and what the frontend shows of them, whatever controller they are on.
class DiskDrives : public emu::DriveActivity, public emu::DiskInfo {
public:
  static constexpr std::size_t kDrives = 2;

  void attach(SlotBay& bay);
  // Whether the controller is at work.
  [[nodiscard]] virtual bool busy() const = 0;
  // The motors turn together.
  void set_motors(bool on);
  [[nodiscard]] const devices::FloppyDrive& drive(std::size_t index) const { return drives_[index]; }

  // ---- emu::DriveActivity and emu::DiskInfo ----
  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return mechanism_.drives; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return slot_id(static_cast<std::size_t>(drive)); }

protected:
  DiskDrives(devices::DiskGeometry geometry, std::vector<std::string> extensions, DiskMechanism mechanism,
             DiskSlot::Load load = {});

  // Runs a controller to this moment.
  template <class Controller>
  void run(Controller& controller, std::int64_t now) {
    constexpr std::int64_t kLongestClock = 100'000;
    std::int64_t left = now - caught_up_;
    caught_up_ = now;
    while (left > 0) {
      const std::int64_t step = std::min(left, kLongestClock);
      controller.clock(static_cast<int>(step));
      left -= step;
    }
  }
  template <class Controller>
  void sync_station(emu::StateArchive& archive, Controller& controller) {
    archive.section("disk_station", 1, [&] {
      archive.sync("caught_up", caught_up_);
      for (DiskSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      controller.sync_state(archive);
      for (auto& drive : drives_) {
        drive.sync_state(archive);
      }
    });
  }

  std::array<devices::FloppyDrive, kDrives> drives_;

private:
  struct CachedReport {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };

  [[nodiscard]] std::size_t fitted() const { return static_cast<std::size_t>(mechanism_.drives); }
  static std::string slot_id(std::size_t drive) { return "disk" + std::to_string(drive + 1); }

  const DiskMechanism mechanism_;
  std::array<DiskSlot, kDrives> slots_;
  std::int64_t caught_up_ = 0;
  mutable std::array<CachedReport, kDrives> reports_;
};

// The drives on a WD1793. The machine decodes the controller's registers and its own drive, side and motor latches; it
// calls catch_up() before touching either.
class DiskStation final : public DiskDrives {
public:
  DiskStation(devices::DiskGeometry geometry, std::vector<std::string> extensions, std::int64_t clock_hz,
              DiskMechanism mechanism = {}, DiskSlot::Load load = {});

  void reset(std::int64_t now);
  void catch_up(std::int64_t now) { run(controller_, now); }

  [[nodiscard]] devices::Wd1793& controller() { return controller_; }
  // The latches: the drive selected and its side.
  void select(int drive, int side, bool double_density, bool motor);
  [[nodiscard]] bool busy() const override { return controller_.active(); }

  void sync_state(emu::StateArchive& archive) { sync_station(archive, controller_); }

private:
  devices::Wd1793 controller_;
};

// The drives on a uPD765, which selects them itself. The machine calls catch_up() before touching its registers.
class Upd765Station final : public DiskDrives {
public:
  Upd765Station(devices::DiskGeometry geometry, std::vector<std::string> extensions, std::int64_t clock_hz,
                DiskMechanism mechanism = {}, DiskSlot::Load load = {});

  void reset(std::int64_t now);
  void catch_up(std::int64_t now) { run(controller_, now); }

  [[nodiscard]] devices::Upd765& controller() { return controller_; }
  [[nodiscard]] const devices::Upd765& controller() const { return controller_; }
  [[nodiscard]] bool busy() const override { return controller_.active(); }

  void sync_state(emu::StateArchive& archive) { sync_station(archive, controller_); }

private:
  devices::Upd765 controller_;
};

// The drive light of a machine with disks and nothing else.
class DiskLight final : public emu::DriveLight {
public:
  explicit DiskLight(const DiskDrives& disks) : disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  const DiskDrives& disks_;
};

// The drive light of a machine with a cassette recorder and disks: the disks' while they work, else the tape's.
class TapeAndDiskLight final : public emu::DriveLight {
public:
  TapeAndDiskLight(const emu::DriveLight& tape, const DiskDrives& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disks_.busy() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : tape_.light_label(); }

private:
  const emu::DriveLight& tape_;
  const DiskDrives& disks_;
};

} // namespace vitrine::cores
