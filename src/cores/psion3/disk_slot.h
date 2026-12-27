// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/psion3/serial_bus.h"
#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::psion3 {

// A door for Solid State Disks that come as files. A disk keeps what is written to it while it is out of the machine.
class DiskSlot final : public QueuedSlot<DiskImage> {
public:
  // `changed`: another disk is in, or none (`opened`: somebody opened the door for it), or the disks have moved in
  // memory.
  DiskSlot(emu::MediaSlot slot, std::function<void(bool opened)> changed)
      : QueuedSlot(std::move(slot)), changed_(std::move(changed)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  void remove(std::size_t index) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  [[nodiscard]] DiskImage* disk() {
    auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override { changed_(!restored); }

  std::function<void(bool opened)> changed_;
};

} // namespace vitrine::cores::psion3
