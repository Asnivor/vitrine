// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/controllers/swim/swim.h"
#include "devices/storage/floppy/drives/sony35/sony35.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "devices/storage/scsi/apple_cd/apple_cd.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/scsi/controllers/ncr53c96/ncr53c96.h"
#include "devices/storage/scsi/ncr5380/ncr5380.h"
#include "emu/media_queue.h"
#include "emu/services.h"
#include "emu/types.h"

#include <array>
#include <memory>
#include <optional>

namespace vitrine::cores::mac {

// The Macintosh's disks: the IWM with its two Sony drives, and from the Plus the 5380 with a SCSI hard disk and a
// CD-ROM drive; and the slots they appear as. Times are counts of the CPU's clock.
class Storage final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  struct Fittings {
    devices::Sony35Drive::Model drives; // SuperDrives come with a SWIM
    bool second_drive;
    bool scsi;
    bool both_inside;  // the SE's two drives, one above the other in its case
    int iwm_scale;     // the IWM's clock over the CPU's
    bool outside_only = false; // the one drive is outside the case, where the second would be
    bool fast_scsi = false;    // a 53C96 in the 5380's place
  };
  Storage(int clock, const Fittings& fittings);

  void reset(std::uint64_t now);
  // The time, which the host's changes (a disk put in between frames) take effect at.
  void set_time(std::uint64_t now) { now_ = now; }
  // Once a scan line: the IWM's off-timer, and a disk that the computer has ejected.
  void tick(std::uint64_t now);

  std::uint8_t iwm_read(int address, std::uint64_t now);
  void iwm_write(int address, std::uint8_t value, std::uint64_t now);
  [[nodiscard]] std::uint8_t iwm_peek(int address) const {
    return swim_ ? swim_->peek(address) : iwm_.peek(address);
  }
  void set_head_select(bool high, std::uint64_t now);
  // The SE's switch between the drives in its case and the socket for one outside, which has none here.
  void set_inside(bool inside, std::uint64_t now);
  // The Portable's switch between the two places for drives in its case: whether the first drive is connected.
  void set_first(bool on, std::uint64_t now);
  void set_speed(std::uint32_t milli_rpm, std::uint64_t now);
  [[nodiscard]] const devices::Sony35Drive& drive(int index) const { return drives_[static_cast<std::size_t>(index)]; }

  [[nodiscard]] devices::Ncr5380& scsi() { return scsi_; }
  [[nodiscard]] const devices::Ncr5380& scsi() const { return scsi_; }

  [[nodiscard]] devices::Ncr53c96& fast_scsi() { return *fast_scsi_; }
  [[nodiscard]] const devices::Ncr53c96& fast_scsi() const { return *fast_scsi_; }

  // The CD's sound over a frame of `length` clocks, added to the machine's own.
  [[nodiscard]] emu::AudioView end_frame(emu::AudioView machine, std::uint64_t length);

  void sync_state(emu::StateArchive& archive);

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  // ---- MediaBay ----
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  // ---- DriveActivity ----
  [[nodiscard]] std::vector<Drive> drives() const override;

private:
  static constexpr std::size_t kDrives = 2;
  using Disk = std::shared_ptr<devices::MacDisk>;
  using Disc = std::shared_ptr<const devices::optical::CdImage>;
  using HardDisk = std::shared_ptr<devices::AtaImage>;

  [[nodiscard]] bool is_hard_disk(std::size_t slot) const { return slot == drive_count_; }
  [[nodiscard]] bool is_disc(std::size_t slot) const { return has_scsi_ && slot == drive_count_ + 1; }
  void run_cd(std::uint64_t now);
  void insert(std::size_t slot);
  void connect(std::size_t index, devices::IwmDrive* drive, std::uint64_t now);
  void sync_controller(std::uint64_t now);

  std::uint64_t scale_;
  std::uint64_t clock_;
  std::uint64_t now_ = 0;
  std::size_t drive_count_;
  std::size_t first_place_; // of the drives on the controller
  bool has_scsi_;
  std::vector<emu::MediaSlot> slots_;
  std::array<emu::MediaQueue<Disk>, kDrives> queues_;
  emu::MediaQueue<HardDisk> hard_disks_;
  emu::MediaQueue<Disc> discs_;
  std::array<devices::Sony35Drive, kDrives> drives_;
  devices::Iwm iwm_;
  std::optional<devices::Swim> swim_; // in its place, where the drives are SuperDrives
  devices::ScsiBusDisk hard_disk_;
  devices::Ncr5380 scsi_;
  std::optional<devices::Ncr53c96> fast_scsi_;
  devices::AppleCd cd_;
  devices::StereoSynth cd_synth_;
  std::uint64_t frame_start_ = 0;
  std::uint64_t cd_time_ = 0;  // of the CD's next sample
  std::uint64_t cd_phase_ = 0; // and the part of a clock after that
  std::array<int, 2> cd_level_{};
  std::vector<std::int16_t> samples_;
  std::uint64_t last_accesses_ = 0;
  int hard_disk_light_ = 0; // scan lines the light stays on for. Not state.
};

} // namespace vitrine::cores::mac
