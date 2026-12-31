// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agon/media.h"

#include "common/hash.h"
#include "cores/agon/programs.h"

#include <array>
#include <span>
#include <stdexcept>

namespace vitrine::agon {
namespace {

void check_slot(std::size_t slot) {
  if (slot != 0) {
    throw std::out_of_range("No such media slot");
  }
}

} // namespace

devices::DiskImage* Media::card_image(std::size_t slot) const {
  const auto* entry = slot == 0 ? cards_.current_entry() : nullptr;
  return entry != nullptr ? entry->value.get() : nullptr;
}

void Media::load_card() {
  const auto* entry = cards_.current_entry();
  socket_.insert(entry != nullptr ? entry->value : nullptr);
}

std::span<const emu::MediaSlot> Media::slots() const {
  static const std::array<emu::MediaSlot, 1> kSlots{{{"sd", "SD card", {"img", "bin", "bas", "bbc"}}}};
  return kSlots;
}

std::size_t Media::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  check_slot(slot);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  if (!is_card_image(image)) {
    const std::array<emu::NamedFile, 1> files{{{name, image}}};
    auto made = card_with(files, basic_);
    if (!made) {
      throw std::runtime_error("This is neither an SD card's image nor a program for the Agon.");
    }
    image = std::move(*made);
  }
  const std::size_t index = cards_.add(std::move(name), hash, devices::DiskImage::open(std::move(image)));
  if (!cards_.current()) {
    select(slot, index);
  }
  return index;
}

std::optional<std::size_t> Media::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                           std::uint64_t identity) {
  if (slot != 0) {
    return std::nullopt;
  }
  const std::size_t index = cards_.add(std::move(name), identity, devices::DiskImage::open_file(path));
  if (!cards_.current()) {
    select(slot, index);
  }
  return index;
}

std::optional<std::uint64_t> Media::file_writes(std::size_t slot) const {
  const devices::DiskImage* image = card_image(slot);
  return image != nullptr && image->file_backed() ? std::optional(image->changes()) : std::nullopt;
}

void Media::file_parts(std::size_t slot,
                       const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const {
  if (const devices::DiskImage* image = card_image(slot)) {
    image->for_each_write([&](std::uint64_t sector, std::span<const std::uint8_t> bytes) {
      use(sector * devices::DiskImage::kSectorBytes, bytes);
    });
  }
}

void Media::write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kSector = devices::DiskImage::kSectorBytes;
  devices::DiskImage* image = card_image(slot);
  for (std::size_t at = 0; image != nullptr && at + kSector <= bytes.size(); at += kSector) {
    static_cast<void>(image->write((offset + at) / kSector, bytes.subspan(at).first<kSector>()));
  }
}

void Media::select(std::size_t slot, std::optional<std::size_t> index) {
  check_slot(slot);
  cards_.set_current(index);
  load_card();
}

void Media::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  cards_.remove(index);
}

std::vector<std::string> Media::queue(std::size_t slot) const {
  check_slot(slot);
  return cards_.names();
}

std::optional<std::size_t> Media::current(std::size_t slot) const {
  check_slot(slot);
  return cards_.current();
}

std::optional<emu::MediaBay::Written> Media::written(std::size_t slot, std::size_t index) const {
  check_slot(slot);
  if (index >= cards_.size()) {
    return std::nullopt;
  }
  const auto& entry = cards_.entries()[index];
  if (!entry.value->has_writes() || entry.value->file_backed()) {
    return std::nullopt;
  }
  const bool made = !entry.name.ends_with(".img") && !entry.name.ends_with(".IMG");
  return Written{entry.value->contents(), "img", made,
                 made ? "saved as the image of the SD card that the files were put on" : ""};
}

std::optional<std::vector<std::uint8_t>> Media::merge_files(std::size_t slot,
                                                            std::span<const emu::NamedFile> files) const {
  if (slot != 0) {
    return std::nullopt;
  }
  for (const emu::NamedFile& file : files) {
    if (is_card_image(file.data)) {
      return std::nullopt; // a medium already
    }
  }
  return card_with(files, basic_);
}

void Media::sync_state(emu::StateArchive& archive) {
  archive.section("Media", 1, [&] {
    cards_.sync_state(archive, "SD card");
    for (auto& entry : cards_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
  if (archive.is_reading()) {
    load_card();
  }
}

} // namespace vitrine::agon
