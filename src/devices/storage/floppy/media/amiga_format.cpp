// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/amiga_format.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <array>

namespace vitrine::devices::amiga_format {
namespace {

constexpr std::uint32_t kSyncs = 0x4489'4489;
constexpr std::uint32_t kDataBits = 0x5555'5555; // the others are clock bits
constexpr int kLabelLongs = 4;
constexpr int kDataLongs = kSectorBytes / 4;
constexpr int kMostSectors = 22;
constexpr int kDdCells = 100'000; // a turn at 300 rpm, 2 us each
constexpr int kDdSectors = 11;
constexpr int kCylinders = 80, kSides = 2;

// Long words from the track's cells, split into odd and even bits as the blitter wants them.
class Reader {
public:
  Reader(const MfmTrack& track, int at) : track_(track), at_(at) {}

  // `count` long words: all their odd halves, then all their even ones. Each half goes into the checksum.
  void read(std::span<std::uint32_t> out, std::uint32_t& sum) {
    for (auto& x : out) {
      const auto half = raw();
      sum ^= half;
      x = half << 1;
    }
    for (auto& x : out) {
      const auto half = raw();
      sum ^= half;
      x |= half;
    }
  }
  [[nodiscard]] int at() const { return at_ % track_.cell_count(); }

private:
  std::uint32_t raw() {
    std::uint32_t x = 0;
    for (int i = 0; i < 32; ++i) {
      x = x << 1 | (track_.cell((at_ + i) % track_.cell_count()) ? 1u : 0u);
    }
    at_ += 32;
    return x & kDataBits;
  }

  const MfmTrack& track_;
  int at_;
};

// Data bits to MFM cells, a clock bit before each.
class Writer {
public:
  void write(std::span<const std::uint32_t> longs) {
    for (const int first : {31, 30}) { // the odd bits, then the even ones
      for (const auto x : longs) {
        for (int bit = first; bit >= 0; bit -= 2) {
          data((x >> bit & 1) != 0);
        }
      }
    }
  }
  void blank(int cells) {
    for (int i = 0; i < cells / 2; ++i) {
      data(false);
    }
  }
  void syncs() {
    for (int bit = 31; bit >= 0; --bit) {
      cell((kSyncs >> bit & 1) != 0);
    }
    last_ = true;
  }
  [[nodiscard]] std::vector<std::uint8_t> packed() const { return cells_; }
  [[nodiscard]] int count() const { return count_; }

private:
  void data(bool bit) {
    cell(!bit && !last_);
    cell(bit);
    last_ = bit;
  }
  void cell(bool on) {
    if (count_ % 8 == 0) {
      cells_.push_back(0);
    }
    cells_.back() |= static_cast<std::uint8_t>((on ? 1 : 0) << (count_ % 8));
    ++count_;
  }

  std::vector<std::uint8_t> cells_;
  int count_ = 0;
  bool last_ = false;
};

std::uint32_t checksum(std::span<const std::uint32_t> longs) {
  std::uint32_t sum = 0;
  for (const auto x : longs) {
    sum ^= (x >> 1 ^ x) & kDataBits;
  }
  return sum;
}

} // namespace

std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track) {
  std::vector<SectorLocation> out;
  const int cells = track.cell_count();
  if (cells < kSectorCells) {
    return out;
  }
  std::uint32_t window = 0;
  for (int i = 0; i < cells + 31; ++i) {
    window = window << 1 | (track.cell(i % cells) ? 1u : 0u);
    if (window != kSyncs || i < 31) {
      continue;
    }
    Reader reader(track, i + 1);
    std::array<std::uint32_t, 1> info{}, header_sum{}, data_sum{};
    std::array<std::uint32_t, kLabelLongs> label{};
    std::uint32_t sum = 0, ignored = 0;
    reader.read(info, sum);
    reader.read(label, sum);
    reader.read(header_sum, ignored);
    reader.read(data_sum, ignored);
    const auto number = static_cast<int>(info[0] >> 8 & 0xFF);
    const auto place = static_cast<int>(info[0] >> 16 & 0xFF);
    if (info[0] >> 24 != 0xFF || number >= kMostSectors) {
      continue; // a PC-style mark, or a loader's own format
    }
    SectorLocation found;
    found.data_start_cell = reader.at();
    auto& s = found.sector;
    s.c = static_cast<std::uint8_t>(place / 2);
    s.h = static_cast<std::uint8_t>(place % 2);
    s.r = static_cast<std::uint8_t>(number);
    s.n = 2;
    s.id_crc_ok = sum == header_sum[0];
    s.has_data = true;
    std::array<std::uint32_t, kDataLongs> data{};
    sum = 0;
    reader.read(data, sum);
    s.data_crc_ok = sum == data_sum[0];
    s.data.reserve(kSectorBytes);
    for (const auto x : data) {
      for (const int shift : {24, 16, 8, 0}) {
        s.data.push_back(static_cast<std::uint8_t>(x >> shift));
      }
    }
    out.push_back(std::move(found));
  }
  return out;
}

std::shared_ptr<const MfmTrack> build_track(int cylinder, int side, std::span<const std::uint8_t> data) {
  const int sectors = static_cast<int>(data.size()) / kSectorBytes;
  Writer w;
  for (int n = 0; n < sectors; ++n) {
    std::array<std::uint32_t, kDataLongs> longs{};
    for (std::size_t i = 0; i < longs.size(); ++i) {
      const auto at = static_cast<std::size_t>(n) * kSectorBytes + i * 4;
      longs[i] = static_cast<std::uint32_t>(data[at]) << 24 | static_cast<std::uint32_t>(data[at + 1]) << 16 |
                 static_cast<std::uint32_t>(data[at + 2]) << 8 | data[at + 3];
    }
    // The format, the track, the sector, and how many sectors are left before the track's gap.
    const std::array<std::uint32_t, 1> info{0xFF00'0000u | static_cast<std::uint32_t>(cylinder * 2 + side) << 16 |
                                            static_cast<std::uint32_t>(n) << 8 | static_cast<std::uint32_t>(sectors - n)};
    const std::array<std::uint32_t, kLabelLongs> label{};
    const std::array<std::uint32_t, 1> header_sum{checksum(info)}, data_sum{checksum(longs)};
    w.blank(32);
    w.syncs();
    w.write(info);
    w.write(label);
    w.write(header_sum);
    w.write(data_sum);
    w.write(longs);
  }
  w.blank(kDdCells * (sectors > kDdSectors ? 2 : 1) - w.count());
  return std::make_shared<const MfmTrack>(w.packed(), w.count());
}

FluxDisk disk_from_adf(std::span<const std::uint8_t> image) {
  constexpr std::size_t kTracks = kCylinders * kSides;
  const std::size_t track = image.size() / kTracks;
  if (image.size() % kTracks != 0 || (track != kDdSectors * kSectorBytes && track != kMostSectors * kSectorBytes)) {
    throw DiskFormatError("not the size of an Amiga's disk");
  }
  FluxDisk disk;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < kSides; ++side) {
      const auto at = static_cast<std::size_t>(cylinder * kSides + side) * track;
      disk.set_track(cylinder, side, build_track(cylinder, side, image.subspan(at, track)));
    }
  }
  return disk;
}

} // namespace vitrine::devices::amiga_format
