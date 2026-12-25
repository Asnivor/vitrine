// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/ide/ide_channel.h"
#include "devices/storage/optical/cd_image/cd_image.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::sprinter {

// A PC's disks and TR-DOS's, and Estex programs by themselves, each of which is put on a disk of its own.
[[nodiscard]] FluxStationSetup floppy_setup(std::int64_t clock_hz);

// A hard disk on one of the two IDE cables.
class HardDiskSlot final : public QueuedSlot<std::shared_ptr<devices::DiskImage>> {
public:
  HardDiskSlot(std::string id, std::string name, devices::IdeChannel& cable, int unit);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  void sync_state(emu::StateArchive& archive);

private:
  class Drive final : public devices::IdeDisk {
  public:
    void set_image(devices::DiskImage* image) { image_ = image; }
    [[nodiscard]] int cylinders() const override { return image_->shape().cylinders; }
    [[nodiscard]] int heads() const override { return image_->shape().heads; }
    [[nodiscard]] int sectors() const override { return image_->shape().sectors; }
    void read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) override;
    void write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) override;

  private:
    devices::DiskImage* image_ = nullptr;
  };

  void changed(bool restored) override;

  devices::IdeChannel& cable_;
  const int unit_;
  Drive drive_;
};

// The disc in the CD-ROM drive, which is always fitted.
class DiscSlot final : public QueuedSlot<std::shared_ptr<const devices::optical::CdImage>> {
public:
  DiscSlot(devices::IdeChannel& cable, int unit);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  devices::IdeChannel& cable_;
  const int unit_;
};

} // namespace vitrine::cores::sprinter
