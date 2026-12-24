// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/card_slot.h"

#include "common/hash.h"

#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::cores::z88 {

std::size_t CardSlot::add(std::vector<std::uint8_t> image, std::string name) {
  Card card(image, name);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  const std::size_t index = enqueue(std::move(name), hash, std::move(card));
  changed_(true); // the queue may have moved the card that is in
  return index;
}

void CardSlot::remove(std::size_t index) {
  QueuedSlot::remove(index);
  changed_(true);
}

std::optional<emu::MediaBay::Written> CardSlot::written(std::size_t index) const {
  const auto& entries = queue_.entries();
  if (index >= entries.size() || !entries[index].value.changed()) {
    return std::nullopt;
  }
  const Card& card = entries[index].value;
  emu::MediaBay::Written written;
  written.image.assign(card.data(), card.data() + card.size());
  written.extension = "epr";
  written.converted = entries[index].name.ends_with(".63"); // a bank file's few bytes behind the bank are gone
  return written;
}

void CardSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    auto saved = static_cast<std::uint32_t>(queue_.size());
    archive.sync("cards", saved);
    sync_queue(archive);
    auto& entries = queue_.entries();
    for (std::size_t index = 0; index < saved && index < entries.size(); ++index) {
      entries[index].value.sync_state(archive, "card");
    }
  });
}

} // namespace vitrine::cores::z88
