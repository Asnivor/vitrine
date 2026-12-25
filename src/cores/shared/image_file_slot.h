// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/hard_disk/disk_image.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// A slot for the image of a hard disk or a memory card, which may be of gigabytes: it stays in its file, and the host
// asks for what the machine has written.
class ImageFileSlot final : public QueuedSlot<std::shared_ptr<devices::DiskImage>> {
public:
  // Gets the image now in, or none.
  using Apply = std::function<void(std::shared_ptr<devices::DiskImage> image, bool restored)>;

  ImageFileSlot(emu::MediaSlot slot, Apply apply) : QueuedSlot(std::move(slot)), apply_(std::move(apply)) {}

  // For a machine whose programs come on cards: files that aren't an image themselves are put on one.
  struct CardMaker {
    std::function<bool(std::span<const std::uint8_t> bytes)> is_image;
    // nullopt for files it can't start.
    std::function<std::optional<std::vector<std::uint8_t>>(std::span<const emu::NamedFile> files)> card_with;
    std::string refusal; // what to say then
  };
  void make_cards(CardMaker maker) { maker_ = std::move(maker); }

  // The one that is in, or null.
  [[nodiscard]] devices::DiskImage* image() const {
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? entry->value.get() : nullptr;
  }

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    if (maker_ && !maker_->is_image(image)) {
      const std::array<emu::NamedFile, 1> files{{{name, image}}};
      auto card = maker_->card_with(files);
      if (!card) {
        throw std::runtime_error(maker_->refusal);
      }
      image = std::move(*card);
    }
    return enqueue(std::move(name), hash, devices::DiskImage::open(std::move(image)));
  }
  std::optional<std::size_t> add_file(const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override {
    return enqueue(std::move(name), identity, devices::DiskImage::open_file(path));
  }

  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    if (!maker_ ||
        std::ranges::any_of(files, [&](const emu::NamedFile& file) { return maker_->is_image(file.data); })) {
      return std::nullopt;
    }
    return maker_->card_with(files);
  }

  [[nodiscard]] std::optional<std::uint64_t> file_writes() const override {
    const devices::DiskImage* disk = image();
    return disk != nullptr && disk->file_backed() ? std::optional(disk->changes()) : std::nullopt;
  }
  void file_parts(const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const override {
    if (const devices::DiskImage* disk = image()) {
      disk->for_each_write([&](std::uint64_t sector, std::span<const std::uint8_t> bytes) {
        use(sector * devices::DiskImage::kSectorBytes, bytes);
      });
    }
  }
  void write_file_part(std::uint64_t offset, std::span<const std::uint8_t> bytes) override {
    constexpr std::size_t kSector = devices::DiskImage::kSectorBytes;
    devices::DiskImage* disk = image();
    for (std::size_t at = 0; disk != nullptr && at + kSector <= bytes.size(); at += kSector) {
      static_cast<void>(disk->write((offset + at) / kSector, bytes.subspan(at).first<kSector>()));
    }
  }
  // The whole image, of one that is in memory.
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    if (index >= queue_.size()) {
      return std::nullopt;
    }
    const auto& entry = queue_.entries()[index];
    if (!entry.value->has_writes() || entry.value->file_backed()) {
      return std::nullopt;
    }
    const bool made = maker_ && !entry.name.ends_with(".img") && !entry.name.ends_with(".IMG");
    return emu::MediaBay::Written{entry.value->contents(), "img", made,
                                  made ? "saved as the image of the SD card that the files were put on" : ""};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_" + slot_.id, 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        entry.value->sync_writes(archive);
      }
    });
  }

private:
  void changed(bool restored) override {
    const auto* entry = queue_.current_entry();
    apply_(entry != nullptr ? entry->value : nullptr, restored);
  }

  Apply apply_;
  std::optional<CardMaker> maker_;
};

} // namespace vitrine::cores
