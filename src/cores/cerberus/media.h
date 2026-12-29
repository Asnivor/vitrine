// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cerberus/programs.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cerberus {

// The SD card's socket. CAT reads and writes the FAT card in it; a single program put in the slot is placed on a
// card with the files CAT needs, and started (programs.h).
class Media final : public emu::MediaBay {
public:
  struct Card {
    std::shared_ptr<devices::DiskImage> image;
    ProgramStart start;
  };

  using Entry = emu::MediaQueue<Card>::Entry;

  explicit Media(CardFirmware firmware);

  // ---- emu::MediaBay ----
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  std::optional<std::size_t> add_file(std::size_t slot, const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::uint64_t> file_writes(std::size_t slot) const override;
  void file_parts(std::size_t slot,
                  const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& use) const override;
  void write_file_part(std::size_t slot, std::uint64_t offset, std::span<const std::uint8_t> bytes) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;

  // The card in the socket (ours, with the maker's files, while the user has put none in), and what is to be started from it.
  [[nodiscard]] devices::DiskImage* image() const;
  [[nodiscard]] ProgramStart start() const;
  [[nodiscard]] const Entry* current_entry() const;

  void sync_state(emu::StateArchive& archive);

private:
  using Cards = emu::MediaQueue<Card>;
  [[nodiscard]] const Card* current_card() const;

  CardFirmware firmware_;
  std::shared_ptr<devices::DiskImage> own_card_;
  Cards cards_;
};

} // namespace vitrine::cerberus
