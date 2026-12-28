// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/disc_slot.h"

#include "common/hash.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <utility>

namespace vitrine::cores {

DiscSlot::DiscSlot(std::string id, std::string label, Insert insert)
    : QueuedSlot({std::move(id), std::move(label), {"iso", "cue", "chd"}}), insert_(std::move(insert)) {}

std::size_t DiscSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, devices::optical::cd_from_image(image));
}

std::optional<std::vector<std::uint8_t>> DiscSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::optical::cd_bundle_from_files(files);
}

void DiscSlot::changed(bool restored) {
  const auto* entry = queue_.current_entry();
  insert_(entry != nullptr ? entry->value.get() : nullptr, restored);
}

void DiscSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] { sync_queue(archive); });
}

} // namespace vitrine::cores
