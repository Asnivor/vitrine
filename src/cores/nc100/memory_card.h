// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::nc100 {

// A PCMCIA memory card (type 1, "Release 1.0"): static RAM with a battery of its own, 16K to 1M, and a switch that
// keeps it from being written. A smaller one repeats in the megabyte the machine can address.
class MemoryCard {
public:
  static constexpr std::size_t kLargest = 1024 * 1024;

  // A new card.
  explicit MemoryCard(std::size_t size) : bytes_(size, 0) {}
  // One with an image on it, on the smallest card that holds it. Throws std::runtime_error if none does.
  MemoryCard(std::span<const std::uint8_t> image, const std::string& name);

  [[nodiscard]] std::uint8_t* data() { return bytes_.data(); }
  [[nodiscard]] const std::vector<std::uint8_t>& bytes() const { return bytes_; }
  [[nodiscard]] std::size_t size() const { return bytes_.size(); }
  void restore(std::span<const std::uint8_t> contents);
  void sync_state(emu::StateArchive& archive);

  bool write_protected = false;
  bool changed = false; // since its image went in

private:
  std::vector<std::uint8_t> bytes_;
};

// The card slot, for cards that come as files. A card keeps what is written to it while it waits outside.
class CardSlot final : public QueuedSlot<MemoryCard> {
public:
  // `changed`: another card is in, or none.
  explicit CardSlot(std::function<void()> changed);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  void remove(std::size_t index) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  [[nodiscard]] MemoryCard* card() {
    auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool /*restored*/) override { changed_(); }

  std::function<void()> changed_;
};

} // namespace vitrine::cores::nc100
