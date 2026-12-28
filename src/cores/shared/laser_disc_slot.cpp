// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/laser_disc_slot.h"

#include "common/hash.h"
#include "cores/shared/disc_slot.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores {

using devices::optical::DiscFile;
using devices::optical::LaserDisc;

LaserDiscSlot::LaserDiscSlot(std::string id, std::string label, Insert insert)
    : QueuedSlot({std::move(id), std::move(label), {"mmi", "iso", "cue", "chd"}}), insert_(std::move(insert)) {}

std::size_t LaserDiscSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  LaserMedium medium;
  if (LaserDisc::is_image(image)) {
    medium.laser = std::make_shared<const LaserDisc>(DiscFile::of(std::move(image)));
  } else {
    medium.compact = devices::optical::cd_from_image(image);
  }
  return enqueue(std::move(name), hash, std::move(medium));
}

std::optional<std::size_t> LaserDiscSlot::add_file(const std::filesystem::path& path, std::string name,
                                                   std::uint64_t identity) {
  constexpr std::uint64_t kHead = 4096;
  const DiscFile::Ptr file = DiscFile::open(path);
  std::vector<std::uint8_t> head(static_cast<std::size_t>(std::min(file->size(), kHead)));
  static_cast<void>(file->read(0, head));
  LaserMedium medium;
  if (LaserDisc::is_image(head)) {
    medium.laser = std::make_shared<const LaserDisc>(file);
  } else {
    medium.compact = DiscSlot::read_disc(path);
  }
  return enqueue(std::move(name), identity, std::move(medium));
}

std::optional<std::vector<std::uint8_t>> LaserDiscSlot::merge_files(std::span<const emu::NamedFile> files) const {
  return devices::optical::cd_bundle_from_files(files);
}

std::optional<std::uint32_t> LaserDiscSlot::turn() {
  const std::optional<std::size_t> current = queue_.current();
  if (!current) {
    return std::nullopt;
  }
  LaserMedium& medium = queue_.entries()[*current].value;
  if (!medium.laser || medium.laser->sides().size() < 2) {
    return std::nullopt;
  }
  medium.side = (medium.side + 1) % static_cast<std::uint32_t>(medium.laser->sides().size());
  changed(false);
  return medium.side;
}

void LaserDiscSlot::changed(bool restored) {
  const auto* entry = queue_.current_entry();
  insert_(entry != nullptr ? &entry->value : nullptr, restored);
}

void LaserDiscSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      archive.sync("side", entry.value.side);
      if (archive.is_reading() && entry.value.laser) {
        entry.value.side %= static_cast<std::uint32_t>(entry.value.laser->sides().size());
      }
    }
  });
  if (archive.is_reading()) {
    changed(true); // the side may be another
  }
}

} // namespace vitrine::cores
