// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/cassette.h"
#include "cores/ibmpc/time.h"
#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::ibmpc {

// The machine's media: the diskette adapter with its drives, and what is in the hard disks and the cassette recorder.
// The adapter is a uPD765 with a digital output register at 3F2h, which selects a drive, runs the motors and resets the
// controller; DMA channel 2 and interrupt 6. The PCjr's register, at F2h, has other bits, and its processor does the
// controller's DMA and waiting.
class Disks final : public emu::MediaBay,
                    public emu::DriveActivity,
                    public emu::DriveLight,
                    public emu::DiskInfo,
                    public devices::FdcHost {
public:
  static constexpr std::size_t kFloppyDrives = 2;
  static constexpr std::size_t kHardDisks = 2;
  static constexpr std::size_t kCartridges = 2;

  enum class DriveType : std::uint8_t { kNone, k360K, k720K, k1200K, k1440K };
  [[nodiscard]] static DriveType drive_type(std::string_view name);

  struct Config {
    std::array<DriveType, kFloppyDrives> drives{};
    int hard_disks = 0;
    bool cdrom = false;
    emu::ControllerDefinition* cassette = nullptr; // where its keys go, on a machine with a cassette port
    bool at = false;                               // a register for the data rate, and the drives' disk change line
    bool change_line = false;                      // that line alone, as in the later Tandys
    bool pcjr = false;                             // its diskette register, and two cartridge slots
  };
  explicit Disks(const Config& config);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  // Ports 3F0h to 3F7h, by the low three bits.
  std::uint8_t read_port(int port, std::int64_t time);
  void write_port(int port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek_port(int port) const;

  [[nodiscard]] bool data_request() const { return data_request_ && (output_ & 0x08) != 0; }
  [[nodiscard]] bool interrupt() const { return interrupt_ && (output_ & 0x08) != 0; }
  std::uint8_t dma_read() { return controller_.dma_read(); }
  void dma_write(std::uint8_t value) { controller_.dma_write(value); }
  void terminal_count() { controller_.terminal_count(); }

  [[nodiscard]] int floppy_drives() const { return floppy_drives_; }
  [[nodiscard]] Cassette* cassette() { return cassette_ ? &*cassette_ : nullptr; }
  [[nodiscard]] devices::DiskImage* hard_disk(std::size_t index) const;
  // A hard disk has come or gone since this was last called.
  bool take_hard_disk_change();
  // What is in the CD-ROM drive, and whether it has changed since this was last called.
  [[nodiscard]] const devices::optical::CdImage* disc() const;
  bool take_disc_change();
  [[nodiscard]] const devices::JrCartridge* cartridge(std::size_t index) const;
  // A cartridge has come or gone since this was last called.
  bool take_cartridge_change();
  // The hard disks' lights and noises are their controller's to know.
  void set_hard_disk_activity(bool busy, std::uint64_t steps) {
    hard_disk_busy_ = busy;
    hard_disk_steps_ = steps;
  }

  void sync_state(emu::StateArchive& archive);

  void on_fdc_interrupt(bool level) override { interrupt_ = level; }
  void on_fdc_data_request(bool level) override { data_request_ = level; }

  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::uint64_t> file_writes(std::size_t slot) const override;
  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const override;
  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return floppy_drives_; }
  [[nodiscard]] Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].id;
  }

private:
  void load(std::size_t drive);
  void write_output(std::uint8_t value);
  void set_rate(std::uint8_t value);
  // A disk of 40 tracks in a drive of 80 has them twice as far apart.
  [[nodiscard]] int track_steps(std::size_t drive) const;
  [[nodiscard]] bool is_floppy(std::size_t slot) const { return slot < static_cast<std::size_t>(floppy_drives_); }
  [[nodiscard]] bool is_cassette(std::size_t slot) const { return cassette_ && slot == cassette_->media_slot(); }
  [[nodiscard]] std::size_t hard_disk_index(std::size_t slot) const {
    return slot - static_cast<std::size_t>(floppy_drives_);
  }

  [[nodiscard]] bool is_hard_disk(std::size_t slot) const {
    return !is_floppy(slot) && !is_cassette(slot) && !is_cartridge(slot) && !is_disc(slot);
  }
  [[nodiscard]] bool is_disc(std::size_t slot) const { return disc_slot_ && slot == *disc_slot_; }
  [[nodiscard]] bool is_cartridge(std::size_t slot) const {
    return pcjr_ && slot >= first_cartridge_ && slot < first_cartridge_ + kCartridges;
  }

  bool pcjr_ = false;
  bool at_ = false;
  bool change_line_ = false;
  std::size_t first_cartridge_ = 0; // its slot
  std::optional<std::size_t> disc_slot_;
  int floppy_drives_ = 0;
  std::array<DriveType, kFloppyDrives> types_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::PcDisk>>, kFloppyDrives> floppies_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::DiskImage>>, kHardDisks> hard_disks_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::JrCartridge>>, kCartridges> cartridges_;
  emu::MediaQueue<std::shared_ptr<const devices::optical::CdImage>> discs_;
  std::array<devices::FloppyDrive, kFloppyDrives> units_;
  devices::Upd765 controller_;
  std::optional<Cassette> cassette_;
  std::vector<emu::MediaSlot> slots_;

  std::int64_t time_ = 0; // the controller has run to here
  std::int64_t next_event_ = 0;
  std::array<std::int64_t, kFloppyDrives> arrival_{kNever, kNever}; // when a disk put in place of another is in
  std::uint8_t output_ = 0;
  std::array<bool, kFloppyDrives> changed_{};   // the disk change line, on until the head moves
  std::array<int, kFloppyDrives> changed_at_{}; // where the head was then
  bool interrupt_ = false;
  bool data_request_ = false;
  bool hard_disk_changed_ = false;
  bool cartridge_changed_ = false;
  bool disc_changed_ = false;
  bool hard_disk_busy_ = false;
  std::uint64_t hard_disk_steps_ = 0;

  // The disk panel's last report on each drive, and the disk and its count of writes that it was made from.
  struct Reported {
    const devices::FluxDisk* disk = nullptr;
    std::uint64_t changes = 0;
    std::optional<Report> report;
  };
  mutable std::array<Reported, kFloppyDrives> reported_;
};

} // namespace vitrine::cores::ibmpc
