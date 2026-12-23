// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::devices {

// A TRS-80 disk image: JV1 (raw single-density sectors, Model I), JV3 (the descriptor table), or DMK
// (a track dump; single and double density). Throws DiskFormatError.
[[nodiscard]] FluxDisk load_trs80_disk(std::span<const std::uint8_t> data, std::string_view name);
// Whether it is one with a mark of its own: a JV3 or a DMK, which only their tables tell.
[[nodiscard]] bool is_jv3(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_dmk(std::span<const std::uint8_t> data);
// A disk the machine wrote to: as a JV1 image when its tracks are the single-density 10 x 256-byte
// layout every TRS-80 emulator reads, else as an extended DSK. Empty when it can be neither.
[[nodiscard]] WrittenDisk trs80_disk_from_flux(const FluxDisk& disk, std::string_view name);

} // namespace vitrine::devices
