// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/sd_card.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::agon {

// The SD card's socket.
class Media final : public emu::MediaBay {
public:
  // `basic`: BBC BASIC, or nothing, for the cards that are made of BASIC programs.
  Media(devices::SdCard& socket, std::vector<std::uint8_t> basic) : socket_(socket), basic_(std::move(basic)) {}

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

  void sync_state(emu::StateArchive& archive);

private:
  using Cards = emu::MediaQueue<std::shared_ptr<devices::DiskImage>>;

  [[nodiscard]] devices::DiskImage* card_image(std::size_t slot) const;
  void load_card();

  devices::SdCard& socket_;
  std::vector<std::uint8_t> basic_;
  Cards cards_;
};

} // namespace vitrine::agon
