// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/disks.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::atari030 {

// What goes into the machine: the ST's DMA chip with its two floppy drives, two hard disks on the ACSI port and the
// cartridge port, and two hard disks on the SCSI bus.
class Storage final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kScsiSlot = atarist::Disks::kCartridgeSlot + 1;
  static constexpr std::size_t kScsiDisks = 2;

  Storage();

  [[nodiscard]] atarist::Disks& chip() { return chip_; }
  [[nodiscard]] const atarist::Disks& chip() const { return chip_; }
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
  bool light_on() const override { return chip_.light_on() || scsi_light_; }
  std::string light_label() const override { return "Disk"; }

  void sync_state(emu::StateArchive& archive);

private:
  using Image = std::shared_ptr<devices::AtaImage>;
  atarist::Disks chip_;
  std::array<emu::MediaQueue<Image>, kScsiDisks> images_;
  std::array<devices::ScsiBusDisk, kScsiDisks> scsi_;
  std::uint64_t accesses_ = 0;
  bool scsi_light_ = false;
};

} // namespace vitrine::cores::atari030
