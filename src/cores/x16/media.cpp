// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x16/media.h"

#include "common/hash.h"
#include "cores/x16/programs.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::x16 {
namespace {

void check_slot(std::size_t slot) {
  if (slot > Media::kCartridge) {
    throw std::out_of_range("No such media slot");
  }
}

} // namespace

devices::X16Cartridge* Media::cartridge() const {
  const auto* entry = cartridges_.current_entry();
  return entry != nullptr ? entry->value.get() : nullptr;
}

std::string Media::cartridge_name() const {
  const auto* entry = cartridges_.current_entry();
  return entry != nullptr ? entry->name : std::string();
}

bool Media::take_cartridge_change() { return std::exchange(cartridge_changed_, false); }

devices::DiskImage* Media::card_image(std::size_t slot) const {
  const auto* entry = slot == kCard ? cards_.current_entry() : nullptr;
  return entry != nullptr ? entry->value.get() : nullptr;
}

void Media::load_card() {
  const auto* entry = cards_.current_entry();
  socket_.insert(entry != nullptr ? entry->value : nullptr);
}

std::span<const emu::MediaSlot> Media::slots() const {
  static const std::array<emu::MediaSlot, 2> kSlots{{{"sd", "SD card", {"img", "prg", "cx16", "bas", "basl", "x16"}},
                                                     {"cart", "Cartridge", {"crt"}}}};
  return kSlots;
}

std::size_t Media::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  check_slot(slot);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  bool first = false;
  if (slot == kCartridge) {
    auto cartridge = std::make_shared<devices::X16Cartridge>(devices::X16Cartridge::read(image));
    index = cartridges_.add(std::move(name), hash, std::move(cartridge));
    first = !cartridges_.current();
  } else {
    if (!is_card_image(image)) {
      const std::array<emu::NamedFile, 1> files{{{name, image}}};
      auto made = card_with(files);
      if (!made) {
        throw std::runtime_error("This is neither an SD card's image nor a program for the Commander X16.");
      }
      image = std::move(*made);
    }
    index = cards_.add(std::move(name), hash, devices::DiskImage::open(std::move(image)));
    first = !cards_.current();
  }
  if (first) {
    select(slot, index);
  }
  return index;
}

std::optional<std::size_t> Media::add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                           std::uint64_t identity) {
  if (slot != kCard) {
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
  if (slot == kCartridge) {
    cartridges_.set_current(index);
    cartridge_changed_ = true;
  } else {
    cards_.set_current(index);
    load_card();
  }
}

void Media::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (slot == kCartridge) {
    cartridges_.remove(index);
  } else {
    cards_.remove(index);
  }
}

std::vector<std::string> Media::queue(std::size_t slot) const {
  check_slot(slot);
  return slot == kCartridge ? cartridges_.names() : cards_.names();
}

std::optional<std::size_t> Media::current(std::size_t slot) const {
  check_slot(slot);
  return slot == kCartridge ? cartridges_.current() : cards_.current();
}

std::optional<emu::MediaBay::Written> Media::written(std::size_t slot, std::size_t index) const {
  check_slot(slot);
  if (slot == kCartridge) {
    if (index >= cartridges_.size()) {
      return std::nullopt;
    }
    const auto& cartridge = *cartridges_.entries()[index].value;
    return cartridge.saved ? std::optional(Written{cartridge.write(), "crt", false, ""}) : std::nullopt;
  }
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
  if (slot != kCard) {
    return std::nullopt;
  }
  for (const emu::NamedFile& file : files) {
    if (is_card_image(file.data) || devices::X16Cartridge::recognise(file.data)) {
      return std::nullopt; // a medium already
    }
  }
  return card_with(files);
}

void Media::sync_state(emu::StateArchive& archive) {
  archive.section("Media", 1, [&] {
    cards_.sync_state(archive, "SD card");
    for (auto& entry : cards_.entries()) {
      entry.value->sync_writes(archive);
    }
    cartridges_.sync_state(archive, "Cartridge");
    for (auto& entry : cartridges_.entries()) {
      archive.sync("saved", entry.value->saved);
      for (auto& bank : entry.value->banks) {
        if (bank.writable()) {
          archive.sync_array("bank", std::span(bank.data));
        }
      }
    }
  });
  if (archive.is_reading()) {
    load_card();
    cartridge_changed_ = false;
  }
}

} // namespace vitrine::cores::x16
