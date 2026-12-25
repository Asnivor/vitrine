// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// An Apridisk image: the sectors of a disk one by one, each with its place, and those of one byte throughout given by
// that byte.
struct ApridiskImage {
  std::vector<std::uint8_t> sectors; // in order, as a plain image has them; one the file leaves out is of zeroes
  DiskGeometry geometry;
  std::string comment; // often what the disk's label says
};

[[nodiscard]] bool is_apridisk(std::span<const std::uint8_t> image);
[[nodiscard]] ApridiskImage parse_apridisk(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
