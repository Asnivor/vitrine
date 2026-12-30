// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/fdc/fdc.cpp and src/diskdrive/diskdrive.cpp (the floppy interface's registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/cd_drive.h"
#include "cores/fmtowns/clock.h"
#include "cores/fmtowns/hard_disk_image.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::fmtowns {

// Everything that takes a disk: the 3.5-inch floppy drives with their MB8877A (ports 200h to 20Eh), the hard disk's image
// and the CD. Time is master ticks.
class Disks final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight, public emu::DiskInfo {
public:
  static constexpr std::size_t kMaxFloppies = 2;

  struct Options {
    int floppy_drives = 2;
    bool three_mode = false; // they take 1.44 MB disks too
    bool hard_disk = true;
  };

  Disks(const Options& options, CdDrive& cd);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] bool interrupt() const { return controller_.int_request() && (control_ & kInterruptEnable) != 0; }
  // The DMA controller moves a byte when this says so.
  [[nodiscard]] bool data_request() const { return controller_.data_request() && time_ >= next_byte_; }
  [[nodiscard]] std::uint8_t dma_read();
  void dma_write(std::uint8_t value);

  [[nodiscard]] HardDiskImage* hard_disk();
  void note_hard_disk_use(std::int64_t time) { hard_disk_until_ = time + kLampTime; }

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::uint64_t> file_writes(std::size_t slot) const override;
  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& take) const override;
  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(
      std::size_t slot, std::span<const emu::NamedFile> files) const override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return options_.floppy_drives; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[floppy_slot(static_cast<std::size_t>(drive))].id;
  }

private:
  static constexpr int kInterruptEnable = 0x01;
  static constexpr std::int64_t kLampTime = 100 * kMillisecond;
  static constexpr std::size_t kCdSlot = 0;
  static constexpr std::size_t kNone = SIZE_MAX;

  struct Floppy {
    devices::Pc98Disk image;
    std::string extension;
  };

  [[nodiscard]] static constexpr std::size_t floppy_slot(std::size_t drive) { return drive + 1; }
  // Which drive a slot is, or kNone.
  [[nodiscard]] std::size_t floppy_of(std::size_t slot) const {
    return slot > kCdSlot && slot <= static_cast<std::size_t>(options_.floppy_drives) ? slot - 1 : kNone;
  }
  template <class Self, class Use>
  static auto with_queue(Self& self, std::size_t slot, Use use) {
    if (slot == kCdSlot) {
      return use(self.discs_);
    }
    if (const std::size_t drive = self.floppy_of(slot); drive != kNone) {
      return use(self.floppies_[drive]);
    }
    return use(self.hard_disks_);
  }
  [[nodiscard]] const HardDiskImage* streamed(std::size_t slot) const;
  void load(std::size_t drive);
  void update_drive();
  [[nodiscard]] int selected() const;
  [[nodiscard]] devices::Pc98Density density() const;
  [[nodiscard]] std::int64_t byte_time() const;
  [[nodiscard]] static std::shared_ptr<devices::FluxDisk> flux(const std::shared_ptr<Floppy>& floppy) {
    return {floppy, &floppy->image.disk};
  }
  [[nodiscard]] std::optional<Written> written_floppy(std::size_t drive, std::size_t index) const;

  Options options_;
  CdDrive& cd_;
  std::array<emu::MediaQueue<std::shared_ptr<Floppy>>, kMaxFloppies> floppies_;
  std::array<devices::FloppyDrive, kMaxFloppies> units_;
  devices::Wd1793 controller_;
  emu::MediaQueue<std::shared_ptr<HardDiskImage>> hard_disks_;
  emu::MediaQueue<std::shared_ptr<const devices::optical::CdImage>> discs_;
  std::vector<emu::MediaSlot> slots_;

  std::int64_t time_ = 0; // the controller's clock has run to here
  std::int64_t next_event_ = 0;
  std::int64_t next_byte_ = 0; // when the DMA controller may have another
  std::int64_t hard_disk_until_ = 0;
  std::array<std::int64_t, kMaxFloppies> arrival_{INT64_MAX, INT64_MAX};
  std::int64_t cd_arrival_ = INT64_MAX;
  std::array<bool, kMaxFloppies> changed_{true, true}; // DSKCHG
  std::uint8_t control_ = 0;                           // port 208h
  std::uint8_t select_ = 0;                            // port 20Ch
  bool high_speed_ = false;                            // HISPD, taken as a drive is selected
  bool mode_b_ = false;

  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };
  mutable std::array<Reported, kMaxFloppies> reported_;
};

} // namespace vitrine::cores::fmtowns
