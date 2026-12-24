// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

// One floppy drive of a controller that works on a HardSectorDisk's sectors, as a slot. What was written comes back in
// the image's own format, the first of the slot's extensions.
class SectorDiskSlot final : public QueuedSlot<std::shared_ptr<devices::HardSectorDisk>> {
public:
  // `read` throws DiskFormatError for an image that isn't one.
  using Read = devices::HardSectorDisk (*)(std::span<const std::uint8_t> image);
  using Write = std::vector<std::uint8_t> (*)(const devices::HardSectorDisk& disk);

  // `drive` is where the controller looks for its disk.
  SectorDiskSlot(emu::MediaSlot slot, std::shared_ptr<devices::HardSectorDisk>& drive, Read read, Write write)
      : QueuedSlot(std::move(slot)), drive_(drive), read_(read), write_(write) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] const devices::HardSectorDisk* disk() const { return drive_.get(); }
  // What the frontend shows of the disk in it: `layout` describes a track in words.
  [[nodiscard]] std::optional<emu::DiskInfo::Report> report(const std::string& layout, int first_sector,
                                                            int sector_bytes) const;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  std::shared_ptr<devices::HardSectorDisk>& drive_;
  Read read_;
  Write write_;
};

} // namespace vitrine::cores
