// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/psion2/pack_slot.h"

#include "common/hash.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::psion2 {

std::size_t PackSlot::add(std::vector<std::uint8_t> image, std::string name) {
  auto pack = devices::PsionDatapack::from_file(image, name);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  const std::size_t index = enqueue(std::move(name), hash, std::move(pack));
  changed_(); // the queue may have moved the pack that is in
  return index;
}

void PackSlot::remove(std::size_t index) {
  QueuedSlot::remove(index);
  changed_();
}

std::optional<emu::MediaBay::Written> PackSlot::written(std::size_t index) const {
  const auto& entries = queue_.entries();
  if (index >= entries.size() || !entries[index].value.changed()) {
    return std::nullopt;
  }
  emu::MediaBay::Written written;
  written.image = entries[index].value.to_file();
  written.extension = entries[index].name.ends_with(".op1") ? "op1" : "opk";
  return written;
}

void PackSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    auto saved = static_cast<std::uint32_t>(queue_.size());
    archive.sync("packs", saved);
    sync_queue(archive);
    auto& entries = queue_.entries();
    for (std::size_t index = 0; index < saved && index < entries.size(); ++index) {
      entries[index].value.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::psion2
