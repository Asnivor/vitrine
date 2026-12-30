// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/optical/cd_image/cd_image.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

// The disc in a console's own CD drive: an image with its tracks (.cue with its files, .chd) or the data alone (.iso).
class DiscSlot final : public QueuedSlot<std::shared_ptr<const devices::optical::CdImage>> {
public:
  // `insert` gets the disc, or nothing when it is taken out. It stays for as long as it is in the drive.
  using Insert = std::function<void(const devices::optical::CdImage* disc, bool restored)>;

  DiscSlot(std::string id, std::string label, Insert insert, bool subcode = false);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  // The host leaves an image of 256M and more in its file. A disc is all read at once even so.
  std::optional<std::size_t> add_file(const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;
  void sync_state(emu::StateArchive& archive);

  // The whole of a disc's file. Throws std::runtime_error when it can't be read.
  [[nodiscard]] static std::shared_ptr<const devices::optical::CdImage> read_disc(const std::filesystem::path& path);

private:
  void changed(bool restored) override;

  Insert insert_;
  bool subcode_;
};

} // namespace vitrine::cores
