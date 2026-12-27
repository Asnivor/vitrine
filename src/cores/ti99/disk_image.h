// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::ti99 {

// A disk in a drive: the written-tracks view and the geometry its image came from, for writing it back. (A flux image
// goes back as its tracks, so the geometry says nothing of one.)
struct DiskMedium {
  std::shared_ptr<devices::FluxDisk> disk;
  int tracks = 40;
  int sectors = 9;
  int sides = 1;
  bool mfm = false; // double density, MFM tracks rather than FM
};

// The files that read_disk_image() takes: the TI's own and flux images.
[[nodiscard]] std::vector<std::string> disk_extensions();

// Reads a TI sector dump (V9T9), a PC99 dump of tracks or a flux image. Throws std::runtime_error for anything else.
DiskMedium read_disk_image(std::span<const std::uint8_t> image);

// The disk as a sector dump again, or as the flux image it was, if it has been written to.
std::optional<emu::MediaBay::Written> written_disk_image(const DiskMedium& medium, std::string_view name);

} // namespace vitrine::cores::ti99
