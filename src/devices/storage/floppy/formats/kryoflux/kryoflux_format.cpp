// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// KryoFlux stream files: one per track and side ("trackNN.S.raw"). The stream is flux counts in
// sample-clock ticks, interleaved with out-of-band blocks. By leading byte:
//   00-07  Flux2: (b << 8) + next byte          0B  Ovl16: add &10000 to the next flux
//   08     Nop1, 09 Nop2, 0A Nop3               0C  Flux3: next two bytes, big-endian
//   0D     OOB: type, 16-bit LE size, payload   0E-FF  Flux1: b
// OOB type 2 is an index pulse carrying the stream position (a count of non-OOB bytes) where it fell;
// type 3 ends the stream and type &0D ends the file. The sample clock is ((18432000 x 73) / 14) / 4,
// about 24.027 MHz. Each revolution between index pulses is decoded; the best is kept and differing
// unreadable sectors across revolutions make weak bytes.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

namespace vitrine::devices {

namespace {

constexpr double kSampleClockHz = 18'432'000.0 * 73.0 / 14.0 / 4.0;
constexpr double kTickNs = 1e9 / kSampleClockHz;

} // namespace

bool is_kryoflux_stream(std::span<const std::uint8_t> d) {
  // Any of its out-of-band blocks can come first: the index's does when the disk was at it.
  return d.size() >= 8 && d[0] == 0x0D && d[1] >= 0x01 && d[1] <= 0x04;
}

std::shared_ptr<const MfmTrack> decode_kryoflux_track(std::span<const std::uint8_t> d) {
  std::vector<std::int64_t> flux;
  std::vector<std::int64_t> positions;
  std::vector<std::int64_t> indexes;
  flux.reserve(d.size());
  positions.reserve(d.size());

  std::int64_t overflow = 0;
  std::int64_t stream_pos = 0;
  std::size_t i = 0;
  while (i < d.size()) {
    const int b = d[i];
    const std::int64_t at = stream_pos;
    std::int64_t value = 0;
    if (b == 0x0D) {
      if (i + 3 >= d.size()) {
        break;
      }
      const int type = d[i + 1];
      const int size = d[i + 2] | (d[i + 3] << 8);
      if (type == 0x0D) {
        break;
      }
      if (type == 0x02 && size >= 4 && i + 8 <= d.size()) {
        indexes.push_back(static_cast<std::uint32_t>(d[i + 4] | (d[i + 5] << 8) | (d[i + 6] << 16)) |
                          (static_cast<std::uint32_t>(d[i + 7]) << 24));
      }
      if (type == 0x03) {
        break;
      }
      i += 4 + static_cast<std::size_t>(size);
      continue;
    }
    if (b <= 0x07) {
      if (i + 1 >= d.size()) {
        break;
      }
      value = (b << 8) | d[i + 1];
      i += 2;
      stream_pos += 2;
    } else if (b >= 0x08 && b <= 0x0A) {  // Nop1, Nop2, Nop3
      i += static_cast<std::size_t>(b - 0x07);
      stream_pos += b - 0x07;
      continue;
    } else if (b == 0x0B) {
      overflow += 0x10000;
      i += 1;
      stream_pos += 1;
      continue;
    } else if (b == 0x0C) {
      if (i + 2 >= d.size()) {
        break;
      }
      value = (d[i + 1] << 8) | d[i + 2];
      i += 3;
      stream_pos += 3;
    } else {
      value = b;
      i += 1;
      stream_pos += 1;
    }
    flux.push_back(static_cast<std::int64_t>(static_cast<double>(overflow + value) * kTickNs));
    positions.push_back(at);
    overflow = 0;
  }
  if (flux.empty()) {
    return nullptr;
  }

  // The flux index at which each index pulse fell: the first flux whose position reaches it.
  std::vector<int> cuts;
  std::size_t fi = 0;
  for (const auto idx : indexes) {
    while (fi < positions.size() && positions[fi] < idx) {
      ++fi;
    }
    cuts.push_back(static_cast<int>(fi));
  }
  return best_revolution(flux, cuts, nominal_cell_time(flux));
}

} // namespace vitrine::devices
