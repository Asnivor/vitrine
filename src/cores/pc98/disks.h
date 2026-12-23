// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/clock.h"
#include "cores/pc98/hard_disk_image.h"
#include "cores/pc98/ide.h"
#include "cores/pc98/model.h"
#include "cores/pc98/sasi.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::pc98 {

// Everything that takes a disk. The two built-in drives and their uPD765A, which the PC-98 reaches through two sets of
// ports: those of the 2HD interface (90 to 94) and those of the 2DD one (C8 to CC). Port BE says which is connected and
// how fast the drives turn, and port 4BE sets one for 1.44 MB disks. The hard disks and the CD-ROM drive are on the SASI
// or the IDE interface. Time is master ticks.
class Disks final : public devices::FdcHost,
                    public emu::MediaBay,
                    public emu::DriveActivity,
                    public emu::DriveLight,
                    public emu::DiskInfo {
public:
  static constexpr std::size_t kFloppyDrives = 2;

  struct Options {
    bool three_mode = false;      // the drives take 1.44 MB disks
    bool three_half_inch = false; // for their sound
    HardDiskBus bus = HardDiskBus::None;
    bool cd = false; // on the second IDE cable
  };

  explicit Disks(const Options& options);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const {
    const std::int64_t hard_disks = options_.bus == HardDiskBus::Sasi  ? sasi_.next_event()
                                    : options_.bus == HardDiskBus::Ide ? ide_.next_event()
                                                                       : INT64_MAX;
    return std::min(next_event_, hard_disks);
  }

  // Any of the interfaces' ports. False where nothing answers.
  bool read(int port, std::uint8_t& value, std::int64_t time);
  bool write(int port, std::uint8_t value, std::int64_t time);

  // The interface that is connected: 2HD's is interrupt 11 and DMA channel 2, and 2DD's 10 and 3.
  [[nodiscard]] bool high_density_ports() const { return (interface_mode_ & 1) != 0; }
  [[nodiscard]] bool interrupt() const { return interrupt_ || delay_done_; }
  // The US, FS and BX2's BIOSes read with the DMA enable bit clear, so their interface can't have the gate.
  [[nodiscard]] bool data_request() const {
    return data_request_ && (options_.three_mode || (control_ & kDmaEnable) != 0);
  }
  std::uint8_t dma_read() { return controller_.dma_read(); }
  void dma_write(std::uint8_t value) { controller_.dma_write(value); }
  void terminal_count() { controller_.terminal_count(); }

  // The hard disks' interface, or null.
  [[nodiscard]] Sasi* sasi() { return options_.bus == HardDiskBus::Sasi ? &sasi_ : nullptr; }
  [[nodiscard]] Ide* ide() { return options_.bus == HardDiskBus::Ide ? &ide_ : nullptr; }
  [[nodiscard]] const Ide* ide() const { return options_.bus == HardDiskBus::Ide ? &ide_ : nullptr; }
  [[nodiscard]] bool hard_disk_interrupt() const {
    return options_.bus == HardDiskBus::Sasi ? sasi_.interrupt() : options_.bus == HardDiskBus::Ide && ide_.interrupt();
  }

  void on_fdc_interrupt(bool level) override { interrupt_ = level; }
  void on_fdc_data_request(bool level) override { data_request_ = level; }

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
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kFloppyDrives); }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].id;
  }

private:
  static constexpr int kDmaEnable = 0x10;

  struct Floppy {
    devices::Pc98Disk image;
    std::string extension;
  };

  static constexpr std::size_t kHardDisks = 2;
  static constexpr std::size_t kNone = SIZE_MAX;

  void load(std::size_t drive);
  void connect_hard_disk(std::size_t number);
  void connect_disc();
  void select_floppy(std::size_t slot, std::optional<std::size_t> index);
  // Calls `use` with the slot's queue, whatever it holds.
  template <class Self, class Use>
  static auto with_queue(Self& self, std::size_t slot, Use use) {
    if (slot < kFloppyDrives) {
      return use(self.floppies_[slot]);
    }
    if (const std::size_t disk = self.hard_disk_of(slot); disk != kNone) {
      return use(self.hard_disks_[disk]);
    }
    return use(self.discs_);
  }
  [[nodiscard]] std::optional<Written> written_floppy(std::size_t slot, std::size_t index) const;
  // Which hard disk a slot is, or kNone.
  [[nodiscard]] std::size_t hard_disk_of(std::size_t slot) const {
    return options_.bus != HardDiskBus::None && slot >= kFloppyDrives && slot < kFloppyDrives + kHardDisks
               ? slot - kFloppyDrives
               : kNone;
  }
  [[nodiscard]] const HardDiskImage* streamed(std::size_t slot) const;
  void set_speeds();
  void set_motors();
  void write_control(std::uint8_t value, bool high_density, std::int64_t time);
  [[nodiscard]] bool any_ready() const;
  [[nodiscard]] static std::shared_ptr<devices::FluxDisk> flux(const std::shared_ptr<Floppy>& floppy) {
    return {floppy, &floppy->image.disk};
  }

  Options options_;
  std::array<emu::MediaQueue<std::shared_ptr<Floppy>>, kFloppyDrives> floppies_;
  std::array<devices::FloppyDrive, kFloppyDrives> units_;
  devices::Upd765 controller_;
  Sasi sasi_;
  Ide ide_;
  std::array<emu::MediaQueue<std::shared_ptr<HardDiskImage>>, kHardDisks> hard_disks_;
  emu::MediaQueue<std::shared_ptr<const devices::optical::CdImage>> discs_;
  std::vector<emu::MediaSlot> slots_;
  std::int64_t time_ = 0; // the controller's clock has run to here
  std::int64_t next_event_ = 0;
  // When a disk put in place of another arrives, or INT64_MAX.
  std::array<std::int64_t, kFloppyDrives> arrival_{INT64_MAX, INT64_MAX};
  std::array<bool, kFloppyDrives> high_capacity_{}; // set for 1.44 MB
  int interface_mode_ = 3;                          // port BE
  int control_ = 0;                                 // port 94 or CC
  std::int64_t delay_end_ = INT64_MAX;              // of the 2DD interface's timer
  bool delay_done_ = false;
  bool interrupt_ = false;
  bool data_request_ = false;
  // The disk panel's last report on each drive, and the disk and its count of writes that it was made from.
  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };
  mutable std::array<Reported, kFloppyDrives> reported_;
};

} // namespace vitrine::cores::pc98
