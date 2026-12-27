// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// HxC Floppy Emulator HFE v1/v2 ("HXCPICFE"): each track a raw cell bitstream (clock and data),
// LSB first - how MfmTrack packs cells - with the two sides in alternating 256-byte halves of
// 512-byte blocks. Loading is de-interleaving, plus marking runs with no flux weak; the controller
// finds the sync marks.
// HFE v3 ("HXCHFEV3") puts commands among the cells, for what a plain bitstream can't say: where the index is, how long
// the cells are and which are noise. MFM never has four ones in a row, so a byte that starts with four is a command.
// The HxC tools' MFM file ("HXCMFM") holds the same cells, most significant bit first, with each side by itself.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeaderSize = 512;
constexpr std::size_t kBlockSize = 512;
constexpr std::size_t kSideHalf = 256;

bool matches(std::span<const std::uint8_t> d, std::string_view sig) {
  return d.size() >= kHeaderSize && std::equal(sig.begin(), sig.end(), d.begin());
}

std::size_t le16(std::span<const std::uint8_t> d, std::size_t o) { return static_cast<std::size_t>(d[o] | (d[o + 1] << 8)); }

// One side's cell bytes out of the interleaved blocks (side 0 the first 256 bytes of each block). `length` is both
// sides' together; a last block that isn't full holds as much of each.
std::vector<std::uint8_t> deinterleave(std::span<const std::uint8_t> d, std::size_t offset, std::size_t length, int side) {
  std::vector<std::uint8_t> out;
  const std::size_t each = length / 2;
  out.reserve(each);
  for (std::size_t start = offset + static_cast<std::size_t>(side) * kSideHalf; out.size() < each; start += kBlockSize) {
    if (start >= d.size()) {
      break;
    }
    const auto part = d.subspan(start, std::min({kSideHalf, each - out.size(), d.size() - start}));
    out.insert(out.end(), part.begin(), part.end());
  }
  return out;
}

// A version 3 track's bytes are packed as the cells are, first bit lowest, so a command is in the high half of its
// byte.
std::shared_ptr<const MfmTrack> track_from_v3(std::span<const std::uint8_t> bytes) {
  enum : std::uint8_t { kNothing = 0x0F, kIndex = 0x8F, kCellTime = 0x4F, kSkipBits = 0xCF, kNoise = 0x2F };
  const auto reversed = [](std::uint8_t b) {
    int out = 0;
    for (int i = 0; i < 8; ++i) {
      out = out << 1 | (b >> i & 1);
    }
    return out;
  };
  constexpr double kTickNs = 1e9 / 36'000'000.0;
  struct Cell {
    bool one;
    bool noise;
    double ns;
  };
  std::vector<Cell> cells;
  cells.reserve(bytes.size() * 8);
  double cell_ns = 0;
  std::size_t index = 0;
  int skipped = 0;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    const std::uint8_t b = bytes[i];
    if (skipped == 0 && (b & 0x0F) == 0x0F) {
      switch (b) {
      case kIndex:
        index = cells.size();
        break;
      case kCellTime:
        if (++i < bytes.size()) {
          cell_ns = reversed(bytes[i]) * kTickNs;
        }
        break;
      case kSkipBits:
        if (++i < bytes.size()) {
          skipped = reversed(bytes[i]) & 7;
        }
        break;
      case kNoise:
        cells.insert(cells.end(), 8, Cell{false, true, cell_ns});
        break;
      default:
        break; // nothing
      }
      continue;
    }
    for (int bit = std::exchange(skipped, 0); bit < 8; ++bit) {
      cells.push_back({(b >> bit & 1) != 0, false, cell_ns});
    }
  }
  if (cells.empty()) {
    return nullptr;
  }
  std::ranges::rotate(cells, cells.begin() + static_cast<std::ptrdiff_t>(index % cells.size()));
  const auto count = cells.size();
  std::vector<std::uint8_t> packed((count + 7) / 8);
  std::vector<std::uint8_t> noise(packed.size());
  std::vector<std::uint32_t> timing;
  double at = 0;
  bool timed = true;
  for (std::size_t i = 0; i < count; ++i) {
    if (i % MfmTrack::kTimingStride == 0) {
      timing.push_back(static_cast<std::uint32_t>(at));
    }
    at += cells[i].ns;
    timed = timed && cells[i].ns > 0;
    const int bit = 1 << (i & 7);
    packed[i / 8] = static_cast<std::uint8_t>(packed[i / 8] | (cells[i].one ? bit : 0));
    noise[i / 8] = static_cast<std::uint8_t>(noise[i / 8] | (cells[i].noise ? bit : 0));
  }
  timing.push_back(static_cast<std::uint32_t>(at));
  if (!timed) {
    timing.clear();
  }
  const auto runs = weak_runs(packed, static_cast<int>(count));
  for (std::size_t i = 0; i < runs.size(); ++i) {
    noise[i] = static_cast<std::uint8_t>(noise[i] | runs[i]);
  }
  if (std::ranges::all_of(noise, [](std::uint8_t b) { return b == 0; })) {
    noise.clear();
  }
  return std::make_shared<const MfmTrack>(std::move(packed), static_cast<int>(count), std::move(noise),
                                          std::move(timing));
}

} // namespace

bool is_hfe(std::span<const std::uint8_t> d) { return matches(d, "HXCPICFE"); }
bool is_hfe_v3(std::span<const std::uint8_t> d) { return matches(d, "HXCHFEV3"); }

FluxDisk flux_from_hfe(std::span<const std::uint8_t> d) {
  const bool v3 = is_hfe_v3(d);
  if (!v3 && !is_hfe(d)) {
    throw DiskFormatError("not an HFE image");
  }
  const int tracks = d[0x009];
  const int sides = d[0x00A];
  const std::size_t lut = le16(d, 0x012) * kBlockSize;
  FluxDisk disk;
  disk.write_protected = d[0x014] == 0x00;  // 0x00 protected, 0xFF not
  for (int t = 0; t < tracks; ++t) {
    const std::size_t entry = lut + static_cast<std::size_t>(t) * 4;
    if (entry + 4 > d.size()) {
      break;
    }
    const std::size_t offset = le16(d, entry) * kBlockSize;
    const std::size_t length = le16(d, entry + 2);
    if (offset == 0 || length == 0 || offset > d.size()) {
      continue;
    }
    for (int side = 0; side < sides; ++side) {
      auto cells = deinterleave(d, offset, length, side);
      if (cells.empty()) {
        continue;
      }
      if (v3) {
        if (auto track = track_from_v3(cells)) {
          disk.set_track(t, side, std::move(track));
        }
        continue;
      }
      const int count = static_cast<int>(cells.size() * 8);
      auto weak = weak_runs(cells, count);
      disk.set_track(t, side, std::make_shared<const MfmTrack>(std::move(cells), count, std::move(weak)));
    }
  }
  return disk;
}

bool is_hxc_mfm(std::span<const std::uint8_t> d) { return matches(d, std::string_view("HXCMFM\0", 7)); }

FluxDisk flux_from_hxc_mfm(std::span<const std::uint8_t> d) {
  if (!is_hxc_mfm(d)) {
    throw DiskFormatError("not an HxC MFM image");
  }
  const auto le32 = [&](std::size_t at) { return le16(d, at) | le16(d, at + 2) << 16; };
  const std::size_t count = le16(d, 7) * d[9]; // cylinders and sides
  const std::size_t list = le32(15);
  constexpr std::size_t kEntry = 11; // cylinder, side, length, place
  constexpr std::size_t kLongest = 1 << 20;
  FluxDisk disk;
  for (std::size_t i = 0; i < count && list + (i + 1) * kEntry <= d.size(); ++i) {
    const std::size_t entry = list + i * kEntry;
    const int cylinder = static_cast<int>(le16(d, entry));
    const int side = d[entry + 2];
    const std::size_t length = le32(entry + 3);
    const std::size_t offset = le32(entry + 7);
    if (length == 0 || length > kLongest || offset > d.size() || length > d.size() - offset || side > 1 ||
        cylinder > 127) {
      continue;
    }
    std::vector<std::uint8_t> cells(length);
    std::ranges::transform(d.subspan(offset, length), cells.begin(), [](std::uint8_t b) {
      b = static_cast<std::uint8_t>(b >> 4 | b << 4);
      b = static_cast<std::uint8_t>((b & 0xCC) >> 2 | (b & 0x33) << 2);
      return static_cast<std::uint8_t>((b & 0xAA) >> 1 | (b & 0x55) << 1);
    });
    const int cell_count = static_cast<int>(length * 8);
    auto weak = weak_runs(cells, cell_count);
    disk.set_track(cylinder, side, std::make_shared<const MfmTrack>(std::move(cells), cell_count, std::move(weak)));
  }
  return disk;
}

std::vector<std::uint8_t> hfe_from_flux(const FluxDisk& disk) {
  const int tracks = std::min(disk.cylinders(), 128), sides = std::clamp(disk.sides(), 1, 2);
  // Each side's cells, padded to a byte with cells that go on alternating (a gap is there, at the end of a track).
  const auto cells_of = [&](int cylinder, int side) {
    const auto track = disk.track(cylinder, side);
    if (!track) {
      return std::vector<std::uint8_t>();
    }
    auto cells = track->packed_cells();
    cells.resize(static_cast<std::size_t>((track->cell_count() + 7) / 8));
    for (std::size_t i = 0; i < track->weak_mask().size() && i < cells.size(); ++i) {
      cells[i] &= static_cast<std::uint8_t>(~track->weak_mask()[i]); // no flux: read as noise
    }
    bool last = track->cell_count() > 0 && track->cell(track->cell_count() - 1);
    for (int i = track->cell_count(); (i & 7) != 0; ++i) {
      last = !last;
      const auto bit = static_cast<std::uint8_t>(1 << (i & 7));
      auto& b = cells[static_cast<std::size_t>(i >> 3)];
      b = last ? static_cast<std::uint8_t>(b | bit) : static_cast<std::uint8_t>(b & ~bit);
    }
    return cells;
  };
  std::vector<std::uint8_t> out(2 * kBlockSize, 0xFF);
  const auto put16 = [&](std::size_t at, std::size_t value) {
    out[at] = static_cast<std::uint8_t>(value);
    out[at + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  std::size_t longest = 0;
  for (int t = 0; t < tracks; ++t) {
    std::array<std::vector<std::uint8_t>, 2> side;
    for (int s = 0; s < sides; ++s) {
      side[static_cast<std::size_t>(s)] = cells_of(t, s);
    }
    // the two share a length: the shorter is filled with the pattern of an empty gap
    const auto each = std::max(side[0].size(), side[1].size());
    if (each * 2 > 0xFFFF) {
      throw DiskFormatError("this disk's tracks are too long for an HFE");
    }
    longest = std::max(longest, each);
    for (auto& s : side) {
      s.resize(each, 0x55);
    }
    put16(kBlockSize + static_cast<std::size_t>(t) * 4, each == 0 ? 0 : out.size() / kBlockSize);
    put16(kBlockSize + static_cast<std::size_t>(t) * 4 + 2, each * 2);
    for (std::size_t at = 0; at < each; at += kSideHalf) {
      const auto count = std::min(kSideHalf, each - at);
      const auto block = out.size();
      out.resize(block + kBlockSize, 0xFF);
      for (std::size_t s = 0; s < 2; ++s) {
        std::copy_n(side[s].begin() + static_cast<std::ptrdiff_t>(at), count,
                    out.begin() + static_cast<std::ptrdiff_t>(block + s * kSideHalf));
      }
    }
  }
  std::ranges::copy(std::string_view("HXCPICFE"), out.begin());
  out[8] = 0; // the format's revision
  out[9] = static_cast<std::uint8_t>(tracks);
  out[10] = static_cast<std::uint8_t>(sides);
  out[11] = 0;                                // IBM's MFM
  // A revolution at double density is 12,500 bytes of cells, and at high density 20,800 or 25,000.
  const bool high_density = longest > 18'000;
  put16(12, high_density ? 500 : 250);        // thousands of bits a second
  put16(14, 0);                               // the speed: not used
  out[16] = high_density ? 0x01 : 0x07;       // a PC's high-density drive, or an ordinary Shugart one
  out[17] = 1;
  put16(18, 1);                               // the table of tracks is in the next block
  out[20] = disk.write_protected ? 0x00 : 0xFF;
  return out;
}

std::optional<WrittenDisk> written_capture(const FluxDisk& disk, std::string_view name) {
  if (!disk.captured) {
    return std::nullopt;
  }
  // What is written is version 1, which hasn't room for the cells' own times: a file that has them is left as it is.
  bool timed = false;
  for (int c = 0; c < disk.cylinders() && !timed; ++c) {
    for (int side = 0; side < disk.sides() && !timed; ++side) {
      const auto track = disk.track(c, side);
      timed = track && track->has_timing();
    }
  }
  const bool same = !timed && (name.ends_with(".hfe") || name.ends_with(".HFE"));
  try {
    return WrittenDisk{hfe_from_flux(disk), "hfe", !same,
                       same ? "" : "saved as an HFE, which keeps the disk's tracks as they are"};
  } catch (const DiskFormatError&) {
    return std::nullopt;
  }
}

} // namespace vitrine::devices
