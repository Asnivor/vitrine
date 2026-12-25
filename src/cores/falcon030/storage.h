// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/disks.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/ide/ide_channel.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::falcon030 {

// A hard disk's image as the drive inside has it. The Falcon's IDE port joins the drive's data lines to the
// processor's straight, so an ATA word's first byte comes second in memory. An image made on a Falcon has its bytes in
// the drive's order; one in the order that programs see has them turned round here.
class IdeImage final : public devices::IdeDisk {
public:
  void attach(devices::AtaImage* image);
  [[nodiscard]] bool attached() const { return image_ != nullptr; }
  // The image's sectors are in the drive's own order (Hatari hdc.c, HDC_PartitionCount: by the partition table).
  [[nodiscard]] static bool in_drive_order(const devices::AtaImage& image);

  [[nodiscard]] int cylinders() const override { return image_->cylinders(); }
  [[nodiscard]] int heads() const override { return image_->heads(); }
  [[nodiscard]] int sectors() const override { return image_->sectors_per_track(); }
  void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) override;
  void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) override;

private:
  devices::AtaImage* image_ = nullptr;
  bool turned_ = false;
};

// What goes into the machine: the ST's DMA chip with its two floppy drives and the cartridge port, two hard disks on
// the IDE cable and two on the SCSI bus.
class Storage final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kDrives = atarist::Disks::kFloppyDrives;
  static constexpr std::size_t kCartridge = kDrives;
  static constexpr std::size_t kHardDisks = 4;
  static constexpr std::size_t kIdeDisks = 2;

  Storage();

  [[nodiscard]] atarist::Disks& chip() { return chip_; }
  [[nodiscard]] const atarist::Disks& chip() const { return chip_; }
  [[nodiscard]] devices::IdeChannel& ide() { return ide_; }
  [[nodiscard]] const devices::IdeChannel& ide() const { return ide_; }
  [[nodiscard]] devices::ScsiBusDisk& scsi_disk(std::size_t id) { return scsi_[id]; }
  void begin_frame();

  std::span<const emu::MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  std::vector<std::string> queue(std::size_t slot) const override;
  std::optional<std::size_t> current(std::size_t slot) const override;
  std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  std::vector<Drive> drives() const override { return chip_.drives(); }
  bool light_on() const override { return chip_.light_on() || scsi_light_ || ide_.active(); }
  std::string light_label() const override { return "Disk"; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFirstHardDisk = kCartridge + 1;
  using Image = std::shared_ptr<devices::AtaImage>;

  // The slots before the hard disks are the DMA chip's, whose numbers have its own hard disks among them.
  static std::size_t chip_slot(std::size_t slot) { return slot == kCartridge ? atarist::Disks::kCartridgeSlot : slot; }
  void connect(std::size_t disk);

  atarist::Disks chip_;
  std::array<emu::MediaQueue<Image>, kHardDisks> images_;
  std::array<IdeImage, kIdeDisks> ide_images_;
  devices::IdeChannel ide_;
  std::array<devices::ScsiBusDisk, kHardDisks - kIdeDisks> scsi_;
  std::uint64_t accesses_ = 0;
  bool scsi_light_ = false;
};

} // namespace vitrine::cores::falcon030
