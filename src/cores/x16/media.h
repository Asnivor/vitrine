// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/cartridge/x16_crt/x16_cartridge.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/sd_card.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::x16 {

// The SD card's socket and the cartridge slot.
class Media final : public emu::MediaBay {
public:
  static constexpr std::size_t kCard = 0;
  static constexpr std::size_t kCartridge = 1;

  explicit Media(devices::SdCard& socket) : socket_(socket) {}

  [[nodiscard]] devices::X16Cartridge* cartridge() const;
  [[nodiscard]] std::string cartridge_name() const;
  // Whether another cartridge has gone in or come out since the last call.
  [[nodiscard]] bool take_cartridge_change();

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
  using Cartridges = emu::MediaQueue<std::shared_ptr<devices::X16Cartridge>>;

  [[nodiscard]] devices::DiskImage* card_image(std::size_t slot) const;
  void load_card();

  devices::SdCard& socket_;
  Cards cards_;
  Cartridges cartridges_;
  bool cartridge_changed_ = false;
};

} // namespace vitrine::cores::x16
