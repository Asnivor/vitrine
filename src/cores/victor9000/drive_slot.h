// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "cores/victor9000/floppy.h"
#include "devices/storage/floppy/formats/victor9000/victor_disk.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::victor9000 {

// The door of one of the two drives.
class DriveSlot final : public QueuedSlot<std::shared_ptr<devices::VictorDisk>> {
public:
  DriveSlot(const char* id, const char* label, FloppyBoard::Drive& drive, int clock_hz);

  void run_to(std::int64_t now);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  void changed(bool restored) override;
  void load();

  FloppyBoard::Drive& drive_;
  int clock_hz_;
  std::int64_t now_ = 0;
  std::int64_t arrival_ = kNever; // when a disk put in place of another is in
};

} // namespace vitrine::cores::victor9000
