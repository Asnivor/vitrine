// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nc100/memory_card.h"

#include "common/hash.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::nc100 {
namespace {

constexpr std::size_t kSmallest = 16 * 1024;

} // namespace

MemoryCard::MemoryCard(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.empty() || image.size() > kLargest) {
    throw std::runtime_error(name + " isn't a memory card's image: they are up to 1M.");
  }
  bytes_.assign(std::max(std::bit_ceil(image.size()), kSmallest), 0);
  std::copy(image.begin(), image.end(), bytes_.begin());
}

void MemoryCard::restore(std::span<const std::uint8_t> contents) {
  std::copy_n(contents.begin(), std::min(contents.size(), bytes_.size()), bytes_.begin());
}

void MemoryCard::sync_state(emu::StateArchive& archive) {
  archive.sync("write_protected", write_protected);
  archive.sync("changed", changed);
  archive.sync_vector("bytes", bytes_);
}

CardSlot::CardSlot(std::function<void()> changed)
    : QueuedSlot({"card", "Memory card", {"crd", "rom", "bin"}, true}), changed_(std::move(changed)) {}

std::size_t CardSlot::add(std::vector<std::uint8_t> image, std::string name) {
  MemoryCard card(image, name);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  const std::size_t index = enqueue(std::move(name), hash, std::move(card));
  changed_(); // the queue may have moved its cards in memory
  return index;
}

void CardSlot::remove(std::size_t index) {
  QueuedSlot::remove(index);
  changed_();
}

std::optional<emu::MediaBay::Written> CardSlot::written(std::size_t index) const {
  if (index >= queue_.size() || !queue_.entries()[index].value.changed) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{queue_.entries()[index].value.bytes(), "crd"};
}

std::optional<bool> CardSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value.write_protected) : std::nullopt;
}

bool CardSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value.write_protected = on;
  return true;
}

void CardSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    auto saved = static_cast<std::uint32_t>(queue_.size());
    archive.sync("cards", saved);
    sync_queue(archive);
    auto& entries = queue_.entries();
    for (std::size_t index = 0; index < saved && index < entries.size(); ++index) {
      entries[index].value.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::nc100
