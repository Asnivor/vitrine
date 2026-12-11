// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// VDK, PC-Dragon's disk image (README.md): a header ("dk", its length, the version, the cylinders, the sides, the
// write-protect flag, an optional name), then 18 sectors of 256 bytes a track, numbered from 1, cylinder by
// cylinder with the sides together.
[[nodiscard]] bool is_vdk(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_vdk(std::span<const std::uint8_t> d);
// The disk back as a VDK (the header Vitrine writes, no name; unreadable sectors as zeros).
[[nodiscard]] std::vector<std::uint8_t> vdk_from_flux(const FluxDisk& disk);

// JVC (Jeff Vavasour's CoCo image; the Dragon's .DSK): sectors raw, track by track with the sides together, after
// an optional header of up to 255 bytes (the file's length modulo 256: sectors a track, sides, the size code, the
// first sector's number, the attribute flag). With no header, 18 sectors of 256 bytes from 1; a headerless image
// of 80 tracks' size is two-sided 40 tracks when its DragonDOS directory says so (or anything past 88 tracks is
// two-sided, as XRoar takes it).
[[nodiscard]] bool is_jvc_size(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_jvc(std::span<const std::uint8_t> d);
// Back as a headerless JVC when the geometry is the default's, else with a header.
[[nodiscard]] std::vector<std::uint8_t> jvc_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
