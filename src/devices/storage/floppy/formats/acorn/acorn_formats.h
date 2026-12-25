// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The BBC Micro's sector images, which have no header: the file's extension says which.
//   .ssd, .bbc  DFS, single-sided: FM, 10 x 256 a track, up to 80 tracks; bigger than that, the second side follows
//               the whole of the first
//   .dsd        DFS, double-sided, interleaved by track
//   .ads, .adm  ADFS S (40 tracks) and M (80): MFM, 16 x 256
//   .adl        ADFS L: double-sided, interleaved by track
//   .adf        ADFS S, M or L, as the size says
//   .fsd        an FSD sector dump (it has a header): each sector as it was read, with its ID, size and
//               error, so protected discs keep their odd sectors (deleted data, CRC errors, weak bits,
//               unformatted tracks)
[[nodiscard]] bool is_acorn_disc_name(const std::string& name);
// Whether a disc image's first sector is the directory of Torch's CPN, which its Z80 Communicator's discs have, and the
// programs (.COM) in the directory.
[[nodiscard]] bool is_torch_cpn_disc(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<std::string> torch_cpn_programs(std::span<const std::uint8_t> data);
// Throws DiskFormatError.
[[nodiscard]] FluxDisk load_acorn_disc(const std::string& name, std::span<const std::uint8_t> data);
// A disc's sectors back in the layout `name`'s extension gives (an SSD or DSD's 10 x 256 in FM, an ADFS image's
// 16 x 256 in MFM; an FSD as an SSD, or a DSD when it has two sides): sectors that can't be read are zero.
[[nodiscard]] std::vector<std::uint8_t> acorn_disc_from_flux(const FluxDisk& disk, const std::string& name);

} // namespace vitrine::devices
