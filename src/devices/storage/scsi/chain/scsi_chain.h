// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/cdrom/scsi_cdrom.h"
#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// A SCSI bus's targets: up to eight hard disks by their IDs, and a CD-ROM drive. To the controller chip it looks as one
// target does (ScsiDisk's interface); the one that answered the selection has the bus until it lets go.
class ScsiChain {
public:
  static constexpr int kIds = 8;
  using Phase = ScsiDisk::Phase;

  // `access` and `byte`: the disks' times, as ScsiDisk's. `clock_hz`: the clocks in a second.
  ScsiChain(std::int64_t access, std::int64_t byte, std::int64_t clock_hz);

  // A disk's medium, lent; null takes the disk off the bus.
  void set_disk(int id, ScsiMedium* medium) { media_[static_cast<std::size_t>(id)] = medium; }
  void set_cdrom(std::optional<int> id);
  [[nodiscard]] bool has_cdrom() const { return cdrom_fitted_; }
  [[nodiscard]] ScsiCdrom& cdrom() { return cdrom_; }
  [[nodiscard]] const ScsiCdrom& cdrom() const { return cdrom_; }

  void reset(); // the bus's RST line
  // True if a target answers.
  bool select(int id, bool attention, std::int64_t clock);
  [[nodiscard]] bool busy() const;
  [[nodiscard]] Phase phase() const;
  [[nodiscard]] bool request() const;
  [[nodiscard]] std::uint8_t data() const;
  void set_attention(bool on);
  void acknowledge(std::uint8_t value);
  void release_acknowledge(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kNobody = -1;
  static constexpr int kCdrom = kIds; // after the disks

  [[nodiscard]] ScsiDisk& disk() { return disks_[static_cast<std::size_t>(active_)]; }
  [[nodiscard]] const ScsiDisk& disk() const { return disks_[static_cast<std::size_t>(active_)]; }

  std::array<ScsiDisk, kIds> disks_;
  std::array<ScsiMedium*, kIds> media_{};
  ScsiCdrom cdrom_;
  bool cdrom_fitted_ = false;
  int active_ = kNobody; // the disk's ID, or kCdrom
};

} // namespace vitrine::devices
