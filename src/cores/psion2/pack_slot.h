// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/cartridge/psion_datapack/psion_datapack.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::psion2 {

// A slot for Datapaks that come as files. A pack keeps what is written to it while it is out of the machine.
class PackSlot final : public QueuedSlot<devices::PsionDatapack> {
public:
  // `changed`: another pack is in, or none, or the packs have moved in memory.
  PackSlot(emu::MediaSlot slot, std::function<void()> changed)
      : QueuedSlot(std::move(slot)), changed_(std::move(changed)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  void remove(std::size_t index) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  [[nodiscard]] devices::PsionDatapack* pack() {
    auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool /*restored*/) override { changed_(); }

  std::function<void()> changed_;
};

} // namespace vitrine::cores::psion2
