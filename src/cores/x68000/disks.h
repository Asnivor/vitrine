// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/harddisk/image/hard_disk_image.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::x68000 {

using devices::HardDiskImage;

// The two built-in floppy drives with their uPD72065, and what is in the hard disk. The drives eject by command, lock
// their buttons, and say when a disk has come or gone (Inside X68000's floppy chapter). Time is 200 MHz ticks.
class Disks final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight, public emu::DiskInfo {
public:
  static constexpr std::size_t kFloppyDrives = 2;
  static constexpr std::size_t kHardDiskSlot = kFloppyDrives;

  explicit Disks(bool scsi);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  devices::Upd765& controller() { return controller_; }
  [[nodiscard]] const devices::Upd765& controller() const { return controller_; }
  // E94005 and E94007.
  [[nodiscard]] std::uint8_t drive_status() const;
  void write_drive_control(std::uint8_t value);
  void write_drive_select(std::uint8_t value);
  // The YM2151's CT2: the controller sees every drive ready.
  void force_ready(bool on) { controller_.ready_tied = on; }
  // A disk has been put in or taken out since this was last called.
  bool take_disk_change();

  [[nodiscard]] HardDiskImage* hard_disk();

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kFloppyDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].id;
  }

private:
  enum class Format { Dim, Xdf, D88, Flux };

  struct Floppy {
    devices::FluxDisk disk;
    Format format = Format::Xdf;
    std::string extension;
    std::vector<std::uint8_t> header; // the DIM header, kept for writing back
  };

  void load(std::size_t drive);

  std::array<emu::MediaQueue<std::shared_ptr<Floppy>>, kFloppyDrives> floppies_;
  emu::MediaQueue<std::shared_ptr<HardDiskImage>> hard_disks_;
  std::array<devices::FloppyDrive, kFloppyDrives> units_;
  devices::Upd765 controller_;
  std::vector<emu::MediaSlot> slots_;

  std::int64_t time_ = 0; // the controller's clock has run to here
  std::int64_t next_event_ = 0;
  // When a disk put in place of another arrives, or INT64_MAX.
  std::array<std::int64_t, kFloppyDrives> arrival_{INT64_MAX, INT64_MAX};
  std::uint8_t control_ = 0;
  std::uint8_t select_ = 0;
  bool changed_ = false;

  // The disk panel's last report on each drive, and the disk and its count of writes that it was made from.
  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };
  mutable std::array<Reported, kFloppyDrives> reported_;
};

} // namespace vitrine::cores::x68000
