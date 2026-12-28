// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 diskimage/fd/fdd_xdf.c, fdd_dcp.c and fdd_nfd.c (the images' layouts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

// How a PC-98 disk was recorded.
enum class Pc98Density { k2Dd, k2Hd, k1440 };

// A PC-98 disk's image as flux, with what it takes to write it back.
struct Pc98Disk {
  // Images that hold only sectors, in order; the others are saved as a D88.
  enum class Format { Raw, Fdi, Other };

  FluxDisk disk;
  Pc98Density density = Pc98Density::k2Hd;
  Format format = Format::Other;
  std::vector<std::uint8_t> header; // of an FDI
};

// The two of its formats that say what they are: Anex86's FDI, whose header has to agree with the file's length, and
// NFD. `head` is the file's start.
[[nodiscard]] bool is_pc98_fdi(std::span<const std::uint8_t> head, std::uint64_t file_size);
[[nodiscard]] bool is_nfd(std::span<const std::uint8_t> image);

// Reads any of the PC-98's images: FDI (Anex86), NFD (T98-Next, both revisions), DCP and DCU (Disk Copy Plus and
// Universal), D88 under its several names, headerless sectors (HDM, TFD, XDF and others, told by their size), and flux.
// `extension` is in lower case; only DCP and DCU (also seen as D98) need it. Throws DiskFormatError.
[[nodiscard]] Pc98Disk read_pc98_disk(std::span<const std::uint8_t> image, std::string_view extension);

// The disk back as a raw or an FDI image, which may not hold everything on it.
[[nodiscard]] std::vector<std::uint8_t> pc98_sectors_from_flux(const Pc98Disk& disk);

// As a D88 with its density in the header.
[[nodiscard]] std::vector<std::uint8_t> pc98_d88_from_flux(const FluxDisk& disk, Pc98Density density);

} // namespace vitrine::devices
