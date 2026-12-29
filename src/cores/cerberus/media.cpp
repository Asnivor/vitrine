// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cerberus/media.h"

#include "common/hash.h"
#include "devices/storage/sd_card/fat32_card.h"

#include <array>
#include <span>
#include <stdexcept>

namespace vitrine::cerberus {
namespace {

void check_slot(std::size_t slot) {
  if (slot != 0) {
    throw std::out_of_range("No such media slot");
  }
}

bool ends_with_img(std::string_view name) {
  const std::string low = [&] {
    std::string out(name);
    for (char& c : out) {
      if (c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
    }
    return out;
  }();
  return low.ends_with(".img");
}

} // namespace

Media::Media(CardFirmware firmware) : firmware_(firmware) {
  if (!firmware_.chardefs.empty()) {
    own_card_ = devices::DiskImage::open(devices::make_fat32_card(maker_files(firmware_)));
  }
}

const Media::Card* Media::current_card() const {
  const auto* entry = cards_.current_entry();
  return entry != nullptr ? &entry->value : nullptr;
}

devices::DiskImage* Media::image() const {
  const Card* card = current_card();
  return card != nullptr ? card->image.get() : own_card_.get();
}

ProgramStart Media::start() const {
  const Card* card = current_card();
  return card != nullptr ? card->start : ProgramStart{};
}

const Media::Entry* Media::current_entry() const { return cards_.current_entry(); }

std::span<const emu::MediaSlot> Media::slots() const {
  static const std::array<emu::MediaSlot, 1> kSlots{{{"sd", "SD card", {"img", "bin", "prg", "bbc"}}}};
  return kSlots;
}

std::size_t Media::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  check_slot(slot);
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  Card card;
  if (is_card_image(image)) {
    card.image = devices::DiskImage::open(std::move(image));
  } else {
    const std::array<emu::NamedFile, 1> files{{{name, image}}};
    auto made = card_with(files, firmware_);
    if (!made) {
      throw std::runtime_error("This is neither an SD card's image nor a program for the CERBERUS: "
                               "a .bin program, a .bbc for BBC BASIC, or a .prg for the 6502 BASIC, which needs basic65.bin.");
    }
    card.image = devices::DiskImage::open(std::move(made->image));
    card.start = std::move(made->start);
  }
  const std::size_t index = cards_.add(std::move(name), hash, std::move(card));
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
  Card card;
  card.image = devices::DiskImage::open_file(path);
  const std::size_t index = cards_.add(std::move(name), identity, std::move(card));
  if (!cards_.current()) {
    select(slot, index);
  }
  return index;
}

std::optional<std::uint64_t> Media::file_writes(std::size_t slot) const {
  const devices::DiskImage* disk = image();
  return disk != nullptr && disk->file_backed() ? std::optional(disk->changes()) : std::nullopt;
}

void Media::file_parts(std::size_t slot,
                       const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const {
  if (const devices::DiskImage* disk = image()) {
    disk->for_each_write([&](std::uint64_t sector, std::span<const std::uint8_t> bytes) {
      use(sector * devices::DiskImage::kSectorBytes, bytes);
    });
  }
}

void Media::write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kSector = devices::DiskImage::kSectorBytes;
  devices::DiskImage* disk = image();
  for (std::size_t at = 0; disk != nullptr && at + kSector <= bytes.size(); at += kSector) {
    static_cast<void>(disk->write((offset + at) / kSector, bytes.subspan(at).first<kSector>()));
  }
}

void Media::select(std::size_t slot, std::optional<std::size_t> index) {
  check_slot(slot);
  cards_.set_current(index);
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
  const auto& card = entry.value;
  if (!card.image->has_writes() || card.image->file_backed()) {
    return std::nullopt;
  }
  const bool made = !ends_with_img(entry.name);
  return Written{card.image->contents(), "img", made,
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
  auto made = card_with(files, firmware_);
  if (!made) {
    return std::nullopt;
  }
  return made->image;
}

void Media::sync_state(emu::StateArchive& archive) {
  archive.section("Media", 1, [&] {
    if (own_card_) {
      own_card_->sync_writes(archive);
    }
    cards_.sync_state(archive, "SD card");
    for (auto& entry : cards_.entries()) {
      entry.value.image->sync_writes(archive);
    }
  });
}

} // namespace vitrine::cerberus
