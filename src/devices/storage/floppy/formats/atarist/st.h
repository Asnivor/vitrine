// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {
struct StImage {
  FluxDisk disk;
  DiskGeometry geometry;
  std::string extension;
};

StImage load_st(std::span<const std::uint8_t> data);
// A fresh FAT12 disc with a single executable in AUTO, for TOS startup.
std::vector<std::uint8_t> st_program_disc(std::span<const std::uint8_t> program);
std::vector<std::uint8_t> write_st(const StImage& image);
} // namespace vitrine::devices
