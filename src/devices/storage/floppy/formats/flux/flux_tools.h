// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The nominal double-density bit cell: 2 us (250 kbit/s).
inline constexpr std::int64_t kDefaultCellTimeNs = 2000;

// The software data separator shared by the flux-level formats: flux intervals (ns) in, MFM cells
// out, packed LSB-first as MfmTrack keeps them. A real dump does not run at exactly the nominal cell
// time and has per-transition jitter, so the cell time is first estimated from the track's own flux,
// then followed by a slow integral loop. With `timing`, it also gets the track's MfmTrack timing
// table: where each cell really fell in time, so a sector written slow or fast keeps its length.
[[nodiscard]] std::vector<std::uint8_t> flux_to_cells(std::span<const std::int64_t> flux, std::int64_t cell_time_ns,
                                                      int& cell_count, std::vector<std::uint32_t>* timing = nullptr);

// Of a capture over several revolutions (cut at `cuts`, the flux index of each index pulse), the
// revolution that decodes the most sectors with good CRCs. Null if nothing decodes.
[[nodiscard]] std::shared_ptr<const MfmTrack> best_revolution(std::span<const std::int64_t> flux,
                                                              std::span<const int> cuts, std::int64_t cell_time_ns);

// A whole disk of per-track flux stream files (KryoFlux "trackNN.S.raw", HxC "trackNN.S.hxcstream")
// packed into one image, so a set of files loads like any other disk: "VITFLUXSET", a version byte,
// then per track the cylinder, the side, a 32-bit little-endian length and the file.
struct FluxStreamTrack {
  int cylinder = 0;
  int side = 0;
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_flux_stream_set(std::span<const std::uint8_t> d);
// Sorted by cylinder, then side.
[[nodiscard]] std::vector<std::uint8_t> pack_flux_stream_set(std::vector<FluxStreamTrack> tracks);
[[nodiscard]] FluxDisk flux_from_stream_set(std::span<const std::uint8_t> d);
// The cylinder and side a stream file's name stands for ("track07.1.raw"), if it is one; `data` must
// look like the matching stream format.
[[nodiscard]] bool parse_flux_stream_name(std::string_view file_name, std::span<const std::uint8_t> data, int& cylinder,
                                          int& side);

} // namespace vitrine::devices
