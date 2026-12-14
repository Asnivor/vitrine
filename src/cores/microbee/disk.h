// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::microbee {

// The Microbee's disks: CPCEMU .dsk/.edsk (the format MAME uses, 40 or 80 tracks, one or two sides,
// ten 512-byte sectors a track), and raw sector images named by their geometry (.ss80: 80 tracks,
// one side; .ds40: 40 tracks, two sides; .ds80: 80 tracks, two sides; .img, by its size). Raw images
// are laid out cylinder by cylinder, side 0 then side 1, ten 512-byte sectors numbered from 1, with
// the 23-byte gap 3 the Microbee's disks carry.
[[nodiscard]] devices::FluxDisk load_microbee_disk(std::span<const std::uint8_t> data, const std::string& name);

// A disk the machine wrote to, back as the format its file name gives (an Extended DSK for .dsk,
// else raw sectors in the same layout).
struct WrittenMicrobeeDisk {
  std::vector<std::uint8_t> image;
  std::string extension;
};
[[nodiscard]] std::optional<WrittenMicrobeeDisk> write_microbee_disk(const devices::FluxDisk& disk,
                                                                     const std::string& name);

} // namespace vitrine::cores::microbee
