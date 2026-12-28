// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"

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

// What lies in a LaserActive's tray: a compact disc, or LaserDiscs with the side that is up.
struct LaserMedium {
  std::shared_ptr<const devices::optical::CdImage> compact;
  std::shared_ptr<const devices::optical::LaserDisc> laser;
  std::uint32_t side = 0; // of all the discs' sides
};

class LaserDiscSlot final : public QueuedSlot<LaserMedium> {
public:
  // `insert` gets what is in, or null. It stays for as long as it is in the drive.
  using Insert = std::function<void(const LaserMedium* medium, bool restored)>;

  LaserDiscSlot(std::string id, std::string label, Insert insert);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  // An .mmi image stays in its file, which is read as the disc turns.
  std::optional<std::size_t> add_file(const std::filesystem::path& path, std::string name,
                                      std::uint64_t identity) override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override;

  // The next side up; the first comes after the last. The number of the side, from 0, or nullopt if there is no other.
  std::optional<std::uint32_t> turn();

  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  Insert insert_;
};

} // namespace vitrine::cores
