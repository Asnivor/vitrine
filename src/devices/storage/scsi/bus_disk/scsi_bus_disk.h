// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

#include <cstdint>

namespace vitrine::devices {

// A SCSI-1 hard disk of 512-byte sectors, with the commands a computer of the middle 1980s sends (README.md).
class ScsiBusDisk final : public ScsiBusTarget {
public:
  // `clock`: what the times count, in hertz.
  ScsiBusDisk(int id, std::uint32_t clock) : ScsiBusTarget(id, clock, AtaImage::kSectorSize) {}

  // The disk; null for a drive that is not there (it never answers).
  void attach(AtaImage* image);
  void set_write_protected(bool on) { write_protected_ = on; }

  void sync_state(emu::StateArchive& archive);

private:
  void run_command(std::uint64_t now) override;
  void read_block(std::uint32_t lba) override;
  void write_block(std::uint32_t lba) override;
  void start_transfer(bool write, std::uint32_t lba, std::uint32_t blocks, std::uint64_t now);
  void inquiry(std::uint64_t now);
  void mode_sense(std::uint64_t now);
  [[nodiscard]] std::uint64_t seek_time(std::uint32_t lba) const;

  AtaImage* image_ = nullptr;
  bool write_protected_ = false;
};

} // namespace vitrine::devices
