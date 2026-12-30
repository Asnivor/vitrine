// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/archimedes/floppy.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/hard_disk/hd63463/hd63463.h"
#include "devices/storage/ide/ide_channel.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::archimedes {

// How a hard disk is connected.
enum class HardDiskCable : std::uint8_t { None, Ide, St506 };

// A hard disk in the shape that ADFS formatted it in, which the disk itself tells.
class HardDisk final : public devices::IdeDisk, public devices::Hd63463::Disk {
public:
  HardDisk(std::shared_ptr<devices::DiskImage> image, HardDiskCable cable);

  [[nodiscard]] int cylinders() const override { return shape_.cylinders; }
  [[nodiscard]] int heads() const override { return shape_.heads; }
  [[nodiscard]] int sectors() const override { return shape_.sectors; }
  void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) override;
  void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) override;
  // An ST-506 drive's sectors can be smaller than the image's.
  [[nodiscard]] int sector_bytes() const override { return sector_bytes_; }
  void read(int cylinder, int head, int sector, std::span<std::uint8_t> data) override;
  void write(int cylinder, int head, int sector, std::span<const std::uint8_t> data) override;

  [[nodiscard]] devices::DiskImage& image() { return *image_; }
  [[nodiscard]] const devices::DiskImage& image() const { return *image_; }

private:
  std::shared_ptr<devices::DiskImage> image_;
  std::uint32_t first_ = 0; // some emulators' images have a header of one sector
  devices::DiskShape shape_;
  int sector_bytes_ = kSector;

  // Each part of the image's sectors that a range of bytes covers.
  template <typename Use>
  void pieces(int cylinder, int head, int sector, Use use);
};

// What a machine keeps things on: the floppy drive, and in some a hard disk: an ST-506 drive on
// an HD63463, or an IDE cable, which has an ATAPI CD-ROM drive too in the Risc PC. Times are in clocks of the machine's
// choosing, a whole number of them to the floppy controller's 8 MHz (and one, with an HD63463).
class Storage final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kFloppySlot = 0;
  static constexpr std::size_t kHardDiskSlot = 1;
  static constexpr std::size_t kDiscSlot = 2;

  struct Fit {
    bool super_io = false; // the floppy controller of a combined chip, not the WD1772
    bool i82077 = false;   // a later one, with the 82077's commands
    HardDiskCable hard_disk = HardDiskCable::None;
    bool cdrom = false;
  };
  Storage(const Fit& fit, std::int64_t clocks_per_second);

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;

  [[nodiscard]] Floppy& floppy() { return floppy_; }
  [[nodiscard]] const Floppy& floppy() const { return floppy_; }
  [[nodiscard]] bool hard_disk_fitted() const { return hard_disks_.current_entry() != nullptr; }
  [[nodiscard]] devices::IdeChannel& ide() { return ide_; }
  [[nodiscard]] devices::Hd63463& st506() { return st506_; }
  // The CD's sound, a pair at 44,100 Hz.
  [[nodiscard]] bool cd_playing() { return fit_.cdrom && ide_.cd(1).playing(); }
  std::array<std::int16_t, 2> cd_sample() { return ide_.cd(1).next_sample(); }

  void sync_state(emu::StateArchive& archive);
  // A state from before the Archimedes had hard disks: the floppy alone.
  void sync_floppy(emu::StateArchive& archive, std::int64_t time);

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return floppy_.light_on() || ide_.active() || st506_.active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  // ---- MediaBay ----
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::uint64_t> file_writes(std::size_t slot) const override;
  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const override;
  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;
  // ---- DriveActivity ----
  [[nodiscard]] std::vector<Drive> drives() const override { return floppy_.drives(); }

private:
  static constexpr std::int64_t kFloppyHz = 8'000'000;
  static constexpr std::int64_t kFloppyStep = 32; // of its clocks: less than a byte at the fastest rate

  void connect_hard_disk();
  void connect_disc();
  [[nodiscard]] devices::DiskImage* disk_image(std::size_t slot) const;

  Fit fit_;
  std::int64_t floppy_clock_; // the machine's clocks to one of the floppy controller's
  std::vector<emu::MediaSlot> slots_;
  Floppy floppy_;
  emu::MediaQueue<std::shared_ptr<HardDisk>> hard_disks_;
  emu::MediaQueue<std::shared_ptr<const devices::optical::CdImage>> discs_;
  devices::IdeChannel ide_;
  devices::Hd63463 st506_;
  std::int64_t floppy_time_ = 0;
};

} // namespace vitrine::cores::archimedes
