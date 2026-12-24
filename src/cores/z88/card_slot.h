// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "cores/z88/card.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::z88 {

// One of the three slots under the flap, for cards that come as files. A card keeps what is written to it while it
// waits outside.
class CardSlot final : public QueuedSlot<Card> {
public:
  // `changed`: another card is in, or none, or the cards have only moved in memory (true: that, or a savestate).
  CardSlot(emu::MediaSlot slot, std::function<void(bool)> changed)
      : QueuedSlot(std::move(slot)), changed_(std::move(changed)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  void remove(std::size_t index) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  [[nodiscard]] Card* card() {
    auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override { changed_(restored); }

  std::function<void(bool)> changed_;
};

} // namespace vitrine::cores::z88
