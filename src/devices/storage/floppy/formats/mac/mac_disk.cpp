// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert, R. Belmont
// Derived from: MAME src/lib/formats/ap_dsk35.cpp, as_dsk.cpp and flopimg.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/floppy/formats/mac/mac_disk.h"

#include <algorithm>
#include <bit>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSingleSidedBytes = 409600;
constexpr std::size_t kDoubleSidedBytes = 819200;
constexpr std::size_t kHighDensityBytes = 1474560;

// ---- 6-and-2 GCR ----

constexpr std::array<std::uint8_t, 64> kGcr = {
    0x96, 0x97, 0x9a, 0x9b, 0x9d, 0x9e, 0x9f, 0xa6, 0xa7, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xcb, 0xcd, 0xce, 0xcf, 0xd3,
    0xd6, 0xd7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe5, 0xe6, 0xe7, 0xe9, 0xea, 0xeb, 0xec,
    0xed, 0xee, 0xef, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};

constexpr std::array<std::uint8_t, 256> kUngcr = [] {
  std::array<std::uint8_t, 256> table{};
  for (std::size_t value = 0; value < kGcr.size(); ++value) {
    table[kGcr[value]] = static_cast<std::uint8_t>(value);
  }
  return table;
}();

constexpr std::uint32_t kHeaderMark = 0xd5aa96;
constexpr std::uint32_t kDataMark = 0xd5aaad;
constexpr std::uint8_t kSlip1 = 0xde;
constexpr std::uint8_t kSlip2 = 0xaa;
// The self-sync group: five bytes of FF, each followed by two clear cells, as 48 cells.
constexpr std::uint32_t kSyncHigh = 0xff3fcf;
constexpr std::uint32_t kSyncLow = 0xf3fcff;
constexpr unsigned kSyncCells = 48;
constexpr int kSyncGroupsPerSector = 8;
constexpr int kTriplets = 175;  // 524 bytes in threes, the last a pair

class TrackWriter {
public:
  void write(std::uint32_t value, unsigned cells) {
    for (unsigned bit = cells; bit-- > 0;) {
      if ((track_.cell_count & 7) == 0) {
        track_.bits.push_back(0);
      }
      ++track_.cell_count;
      track_.set_cell(track_.cell_count - 1, ((value >> bit) & 1) != 0);
    }
  }
  void sync() {
    write(kSyncHigh, 24);
    write(kSyncLow, 24);
  }
  void gcr(unsigned value) { write(kGcr[value & 0x3f], 8); }
  // Three bytes as four codes: the top pairs of all three first.
  void triplet(std::uint8_t a, std::uint8_t b, std::uint8_t c, bool last = false) {
    gcr(((a >> 2) & 0x30) | ((b >> 4) & 0x0c) | ((c >> 6) & 0x03));
    gcr(a);
    gcr(b);
    if (!last) {
      gcr(c);
    }
  }
  [[nodiscard]] std::uint32_t cells() const { return track_.cell_count; }
  [[nodiscard]] SonyDisk::Track take() { return std::move(track_); }

private:
  SonyDisk::Track track_;
};

// The three rolling checksums of a data field.
struct Checksum {
  std::uint8_t a = 0;
  std::uint8_t b = 0;
  std::uint8_t c = 0;

  void rotate() { c = std::rotl(c, 1); }
  unsigned add_a(std::uint8_t value) {
    const unsigned sum = a + value + (c & 1u);
    a = static_cast<std::uint8_t>(sum);
    return sum >> 8;
  }
  unsigned add_b(std::uint8_t value, unsigned carry) {
    const unsigned sum = b + value + carry;
    b = static_cast<std::uint8_t>(sum);
    return sum >> 8;
  }
  void add_c(std::uint8_t value, unsigned carry) { c = static_cast<std::uint8_t>(c + value + carry); }
};

void write_data_field(TrackWriter& out, std::span<const std::uint8_t> sector) {
  Checksum sum;
  for (int i = 0; i < kTriplets; ++i) {
    const std::size_t at = static_cast<std::size_t>(i) * 3;
    const bool last = i == kTriplets - 1;
    const std::uint8_t a = sector[at];
    const std::uint8_t b = sector[at + 1];
    const std::uint8_t c = last ? std::uint8_t{0} : sector[at + 2];
    sum.rotate();
    const auto coded_a = static_cast<std::uint8_t>(a ^ sum.c);
    unsigned carry = sum.add_a(a);
    const auto coded_b = static_cast<std::uint8_t>(b ^ sum.a);
    carry = sum.add_b(b, carry);
    if (!last) {
      sum.add_c(c, carry);
    }
    out.triplet(coded_a, coded_b, static_cast<std::uint8_t>(c ^ sum.b), last);
  }
  out.triplet(sum.a, sum.b, sum.c);
}

// A track as the Macintosh formats it: the sectors interleaved two to one, each with its sync, its header and its
// data field; what is left of the revolution is sync before the first.
SonyDisk::Track build_track(int cylinder, int side, std::span<const std::uint8_t> sectors, std::uint8_t format) {
  const int count = SonyDisk::sectors(cylinder);
  std::array<int, 12> order{};
  int place = 0;
  for (int sector = 0; sector < count; ++sector) {
    order[place] = sector;
    place = (place + 2) % count;
    if (place == 0) {
      ++place;
    }
  }

  TrackWriter body;
  for (int position = 0; position < count; ++position) {
    const int sector = order[position];
    for (int group = 0; group < kSyncGroupsPerSector; ++group) {
      body.sync();
    }
    const auto high = static_cast<unsigned>(((cylinder & 0x40) != 0 ? 1 : 0) | (side != 0 ? 0x20 : 0));
    body.write(kHeaderMark, 24);
    body.gcr(static_cast<unsigned>(cylinder));
    body.gcr(static_cast<unsigned>(sector));
    body.gcr(high);
    body.gcr(format);
    body.gcr(static_cast<unsigned>(cylinder ^ sector) ^ high ^ format);
    body.write(0xdeaaff, 24);
    body.sync();
    body.write(kDataMark, 24);
    body.gcr(static_cast<unsigned>(sector));
    write_data_field(body, sectors.subspan(static_cast<std::size_t>(sector) * sizeof(MacSector), sizeof(MacSector)));
    body.write(0xdeaaffff, 32);
  }

  // The gap goes first, as whole sync groups with a short one before them.
  TrackWriter track;
  const std::uint32_t total = SonyDisk::nominal_cells(cylinder);
  std::uint32_t gap = total > body.cells() ? total - body.cells() : 0;
  if (const std::uint32_t odd = gap % kSyncCells; odd != 0) {
    track.write(kSyncLow, std::min(odd, 24u));
    if (odd > 24) {
      track.write(kSyncLow, odd - 24);
    }
    gap -= odd;
  }
  for (; gap > 0; gap -= kSyncCells) {
    track.sync();
  }
  const SonyDisk::Track sectors_only = body.take();
  for (std::uint32_t cell = 0; cell < sectors_only.cell_count; ++cell) {
    track.write(sectors_only.cell(cell) ? 1 : 0, 1);
  }
  return track.take();
}

// ---- big and little endian fields ----

std::uint32_t get_be32(std::span<const std::uint8_t> data, std::size_t at) {
  return (static_cast<std::uint32_t>(data[at]) << 24) | (static_cast<std::uint32_t>(data[at + 1]) << 16) |
         (static_cast<std::uint32_t>(data[at + 2]) << 8) | data[at + 3];
}
void put_be32(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    data[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (24 - i * 8));
  }
}
std::uint32_t get_le(std::span<const std::uint8_t> data, std::size_t at, int bytes) {
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value |= static_cast<std::uint32_t>(data[at + static_cast<std::size_t>(i)]) << (i * 8);
  }
  return value;
}
void put_le(std::span<std::uint8_t> data, std::size_t at, std::uint32_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    data[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (i * 8));
  }
}

// ---- sector images ----

constexpr std::uint8_t kFormatSingleSided = 0x02;
constexpr std::uint8_t kFormatDoubleSided = 0x22;

// DiskCopy 4.2's header.
constexpr std::size_t kDiskCopyHeader = 0x54;
constexpr std::size_t kDiskCopyDataSize = 0x40;
constexpr std::size_t kDiskCopyTagSize = 0x44;
constexpr std::size_t kDiskCopyDataSum = 0x48;
constexpr std::size_t kDiskCopyTagSum = 0x4c;
constexpr std::size_t kDiskCopyEncoding = 0x50;
constexpr std::size_t kDiskCopyFormat = 0x51;
constexpr std::size_t kDiskCopyMagic = 0x52;

bool is_disk_copy(std::span<const std::uint8_t> image) {
  if (image.size() < kDiskCopyHeader || image[0] >= 64 || image[kDiskCopyMagic] != 1 ||
      image[kDiskCopyMagic + 1] != 0) {
    return false;
  }
  const std::uint64_t size =
      kDiskCopyHeader + std::uint64_t{get_be32(image, kDiskCopyDataSize)} + get_be32(image, kDiskCopyTagSize);
  return image.size() >= size;
}

void load_sectors(SonyDisk& disk, std::span<const std::uint8_t> data, std::span<const std::uint8_t> tags,
                  std::uint8_t format) {
  const int sides = data.size() == kDoubleSidedBytes ? 2 : 1;
  disk.double_sided = sides == 2;
  std::size_t block = 0;
  std::array<std::uint8_t, 12 * sizeof(MacSector)> track{};
  for (int cylinder = 0; cylinder < SonyDisk::kCylinders; ++cylinder) {
    for (int side = 0; side < sides; ++side) {
      track.fill(0);
      for (int sector = 0; sector < SonyDisk::sectors(cylinder); ++sector, ++block) {
        const auto to = track.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(sector) * sizeof(MacSector));
        if ((block + 1) * kMacTagBytes <= tags.size()) {
          std::ranges::copy(tags.subspan(block * kMacTagBytes, kMacTagBytes), to);
        }
        std::ranges::copy(data.subspan(block * kMacDataBytes, kMacDataBytes),
                          to + static_cast<std::ptrdiff_t>(kMacTagBytes));
      }
      disk.set_track(cylinder, side, build_track(cylinder, side, track, format));
    }
  }
}

// ---- MOOF (applesaucefdc.com/moof-reference) ----

constexpr std::array<std::uint8_t, 8> kMoofSignature = {'M', 'O', 'O', 'F', 0xff, 0x0a, 0x0d, 0x0a};
constexpr std::size_t kMoofFirstChunk = 12;
constexpr std::size_t kMoofBlock = 512;
constexpr std::uint8_t kMoofNoTrack = 0xff;

std::uint32_t crc32(std::span<const std::uint8_t> data) {
  std::uint32_t crc = 0xffffffff;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320u : 0u);
    }
  }
  return ~crc;
}

std::span<const std::uint8_t> moof_chunk(std::span<const std::uint8_t> image, std::string_view tag) {
  std::size_t at = kMoofFirstChunk;
  while (at + 8 <= image.size()) {
    const std::size_t size = get_le(image, at + 4, 4);
    if (size > image.size() - at - 8) {
      return {};
    }
    if (std::equal(tag.begin(), tag.end(), image.begin() + static_cast<std::ptrdiff_t>(at))) {
      return image.subspan(at + 8, size);
    }
    at += 8 + size;
  }
  return {};
}

// A flux track's intervals (125 ns ticks, 255 carried on) as cells: each interval is the nearest whole number of
// 2 microsecond cells, the difference carried into the next so that a slow or fast stretch keeps its length.
SonyDisk::Track cells_from_flux(std::span<const std::uint8_t> flux) {
  constexpr int kTicksPerCell = 16;
  TrackWriter out;
  int time = 0;
  for (const std::uint8_t ticks : flux) {
    time += ticks;
    if (ticks == 0xff) {
      continue;
    }
    const int cells = std::max(1, (time + kTicksPerCell / 2) / kTicksPerCell);
    for (int i = 1; i < cells; ++i) {
      out.write(0, 1);
    }
    out.write(1, 1);
    time = (time - cells * kTicksPerCell) / 2;
  }
  return out.take();
}

MacDisk load_moof(std::span<const std::uint8_t> image) {
  const std::uint32_t stored = get_le(image, kMoofSignature.size(), 4);
  if (stored != 0 && stored != crc32(image.subspan(kMoofFirstChunk))) {
    throw MacDiskError("The MOOF image is damaged: its checksum is wrong");
  }
  const auto info = moof_chunk(image, "INFO");
  const auto map = moof_chunk(image, "TMAP");
  const auto tracks = moof_chunk(image, "TRKS");
  const auto flux = moof_chunk(image, "FLUX");
  if (info.size() < 5 || map.size() < SonyDisk::kTracks || tracks.size() < std::size_t{SonyDisk::kTracks} * 8) {
    throw MacDiskError("The MOOF image is missing a part it must have");
  }
  constexpr std::uint8_t kSingleSided = 1;
  constexpr std::uint8_t kDoubleSided = 2;
  if (info[1] != kSingleSided && info[1] != kDoubleSided) {
    throw MacDiskError("A 1.44 MB disk needs a SuperDrive, which none of these Macintoshes has");
  }
  MacDisk result;
  result.format = MacDiskFormat::kMoof;
  result.disk.double_sided = info[1] == kDoubleSided;
  result.disk.write_protected = info[2] != 0;
  for (int number = 0; number < SonyDisk::kTracks; ++number) {
    const auto place = static_cast<std::size_t>(number);
    const std::uint8_t flux_entry = flux.size() > place ? flux[place] : kMoofNoTrack;
    const std::uint8_t entry = flux_entry != kMoofNoTrack ? flux_entry : map[place];
    if (entry == kMoofNoTrack) {
      continue;
    }
    if (entry >= SonyDisk::kTracks) {
      throw MacDiskError("The MOOF image's track map is damaged");
    }
    const std::size_t start = get_le(tracks, entry * std::size_t{8}, 2) * kMoofBlock;
    const std::uint32_t count = get_le(tracks, entry * std::size_t{8} + 4, 4);
    const std::size_t bytes = flux_entry != kMoofNoTrack ? count : (std::size_t{count} + 7) / 8;
    if (start > image.size() || bytes > image.size() - start) {
      throw MacDiskError("The MOOF image is cut short");
    }
    SonyDisk::Track track;
    if (flux_entry != kMoofNoTrack) {
      track = cells_from_flux(image.subspan(start, bytes));
    } else {
      track.cell_count = count;
      const auto cells = image.subspan(start, bytes);
      track.bits.assign(cells.begin(), cells.end());
    }
    result.disk.set_track(number / 2, number % 2, std::move(track));
  }
  return result;
}

// ---- reading sectors back ----

std::vector<std::uint8_t> track_bytes(const SonyDisk::Track& track) {
  // The controller's framing: a byte is complete when a set cell reaches the top. Two revolutions, so that a sector
  // across the join is whole in the second.
  std::vector<std::uint8_t> bytes;
  bytes.reserve(track.cell_count / 4);
  std::uint8_t shift = 0;
  for (int revolution = 0; revolution < 2; ++revolution) {
    for (std::uint32_t cell = 0; cell < track.cell_count; ++cell) {
      shift = static_cast<std::uint8_t>((shift << 1) | (track.cell(cell) ? 1 : 0));
      if ((shift & 0x80) != 0) {
        bytes.push_back(shift);
        shift = 0;
      }
    }
  }
  return bytes;
}

bool read_data_field(std::span<const std::uint8_t> bytes, MacSector& sector) {
  constexpr std::size_t kFieldBytes = kTriplets * 4 - 1 + 4;
  if (bytes.size() < kFieldBytes) {
    return false;
  }
  Checksum sum;
  std::size_t at = 0;
  for (int i = 0; i < kTriplets; ++i) {
    const bool last = i == kTriplets - 1;
    const unsigned top = kUngcr[bytes[at]];
    const auto coded_a = static_cast<std::uint8_t>(((top << 2) & 0xc0) | kUngcr[bytes[at + 1]]);
    const auto coded_b = static_cast<std::uint8_t>(((top << 4) & 0xc0) | kUngcr[bytes[at + 2]]);
    const std::size_t to = static_cast<std::size_t>(i) * 3;
    sum.rotate();
    sector[to] = static_cast<std::uint8_t>(coded_a ^ sum.c);
    unsigned carry = sum.add_a(sector[to]);
    sector[to + 1] = static_cast<std::uint8_t>(coded_b ^ sum.a);
    carry = sum.add_b(sector[to + 1], carry);
    if (!last) {
      const auto coded_c = static_cast<std::uint8_t>(((top << 6) & 0xc0) | kUngcr[bytes[at + 3]]);
      sector[to + 2] = static_cast<std::uint8_t>(coded_c ^ sum.b);
      sum.add_c(sector[to + 2], carry);
    }
    at += last ? 3 : 4;
  }
  const unsigned top = kUngcr[bytes[at]];
  return sum.a == (((top << 2) & 0xc0) | kUngcr[bytes[at + 1]]) &&
         sum.b == (((top << 4) & 0xc0) | kUngcr[bytes[at + 2]]) &&
         sum.c == (((top << 6) & 0xc0) | kUngcr[bytes[at + 3]]);
}

} // namespace

MacDisk blank_mac_disk(bool double_sided) {
  MacDisk result;
  result.format = MacDiskFormat::kRaw;
  result.disk.double_sided = double_sided;
  result.disk.seal();
  return result;
}

MacDisk load_mac_disk(std::span<const std::uint8_t> image) {
  MacDisk result;
  if (image.size() > kMoofFirstChunk && std::ranges::equal(image.first(kMoofSignature.size()), kMoofSignature)) {
    result = load_moof(image);
  } else if (is_disk_copy(image)) {
    const std::size_t data_size = get_be32(image, kDiskCopyDataSize);
    const std::size_t tag_size = get_be32(image, kDiskCopyTagSize);
    if (data_size == kHighDensityBytes) {
      throw MacDiskError("A 1.44 MB disk needs a SuperDrive, which none of these Macintoshes has");
    }
    if (data_size != kSingleSidedBytes && data_size != kDoubleSidedBytes) {
      throw MacDiskError("The DiskCopy image is not of a 400K or 800K disk");
    }
    result.format = MacDiskFormat::kDiskCopy;
    result.header.assign(image.begin(), image.begin() + kDiskCopyHeader);
    // An Apple II's 800K disk has its own format byte (24); some images have none.
    std::uint8_t format = static_cast<std::uint8_t>(image[kDiskCopyFormat] & 0x3f);
    if (format == 0) {
      format = data_size == kDoubleSidedBytes ? kFormatDoubleSided : kFormatSingleSided;
    }
    load_sectors(result.disk, image.subspan(kDiskCopyHeader, data_size),
                 image.subspan(kDiskCopyHeader + data_size, tag_size), format);
  } else if (image.size() == kSingleSidedBytes || image.size() == kDoubleSidedBytes) {
    load_sectors(result.disk, image, {},
                 image.size() == kDoubleSidedBytes ? kFormatDoubleSided : kFormatSingleSided);
  } else if (image.size() == kHighDensityBytes) {
    throw MacDiskError("A 1.44 MB disk needs a SuperDrive, which none of these Macintoshes has");
  } else {
    throw MacDiskError("Not a Macintosh disk image: DiskCopy 4.2, MOOF, or 400K or 800K of sectors");
  }
  result.disk.seal();
  return result;
}

std::vector<std::optional<MacSector>> read_mac_track(const SonyDisk& disk, int cylinder, int side) {
  return read_mac_sectors(disk.track(cylinder, side), static_cast<std::size_t>(SonyDisk::sectors(cylinder)));
}

std::vector<std::uint8_t> encode_mac_header(unsigned cylinder, unsigned sector, unsigned high, unsigned format) {
  TrackWriter out;
  for (const unsigned value : {cylinder, sector, high, format, cylinder ^ sector ^ high ^ format}) {
    out.gcr(value);
  }
  return out.take().bits;
}

std::vector<std::uint8_t> encode_mac_data(unsigned sector, std::span<const std::uint8_t> contents) {
  TrackWriter out;
  out.gcr(sector);
  write_data_field(out, contents);
  return out.take().bits;
}

std::vector<std::optional<MacSector>> read_mac_sectors(const SonyDisk::Track& track, std::size_t count) {
  std::vector<std::optional<MacSector>> sectors(count);
  const std::vector<std::uint8_t> bytes = track_bytes(track);
  constexpr std::size_t kHeaderBytes = 7;  // cylinder, sector, side, format, checksum, DE AA
  std::uint32_t mark = 0;
  for (std::size_t at = 0; at + kHeaderBytes < bytes.size(); ++at) {
    mark = ((mark << 8) | bytes[at]) & 0xffffff;
    if (mark != kHeaderMark) {
      continue;
    }
    const auto header = std::span(bytes).subspan(at + 1, kHeaderBytes);
    const unsigned low = kUngcr[header[0]];
    const unsigned sector = kUngcr[header[1]];
    const unsigned high = kUngcr[header[2]];
    const unsigned format = kUngcr[header[3]];
    if (kUngcr[header[4]] != (low ^ sector ^ high ^ format) || header[5] != kSlip1 || header[6] != kSlip2 ||
        sector >= sectors.size() || sectors[sector].has_value()) {
      continue;
    }
    // The data field follows its header; another header first means that there is none.
    std::uint32_t data_mark = 0;
    for (std::size_t from = at + 1 + kHeaderBytes; from + 1 < bytes.size(); ++from) {
      data_mark = ((data_mark << 8) | bytes[from]) & 0xffffff;
      if (data_mark == kHeaderMark) {
        break;
      }
      if (data_mark == kDataMark) {
        MacSector contents{};
        if (read_data_field(std::span(bytes).subspan(from + 2), contents)) {
          sectors[sector] = contents;
        }
        break;
      }
    }
  }
  return sectors;
}

std::vector<std::uint8_t> write_moof(const SonyDisk& disk) {
  constexpr std::size_t kHeaderSize = 3 * kMoofBlock;  // the signature, INFO, TMAP and TRKS's table
  constexpr std::size_t kInfo = 20;
  constexpr std::size_t kMap = 88;
  constexpr std::size_t kTable = 256;
  constexpr std::string_view kCreator = "Vitrine                         ";
  std::vector<std::uint8_t> out(kHeaderSize, 0);
  std::ranges::copy(kMoofSignature, out.begin());
  const auto chunk = [&](std::size_t at, std::string_view tag, std::uint32_t size) {
    std::ranges::copy(tag, out.begin() + static_cast<std::ptrdiff_t>(at));
    put_le(out, at + 4, size, 4);
  };
  chunk(kInfo - 8, "INFO", 60);
  out[kInfo] = 1;                              // the chunk's version
  out[kInfo + 1] = disk.double_sided ? 2 : 1;  // the disk's kind
  out[kInfo + 2] = disk.write_protected ? 1 : 0;
  out[kInfo + 3] = 0;   // the tracks are not synchronised with each other
  out[kInfo + 4] = 16;  // the cell time, in 125 ns
  std::ranges::copy(kCreator, out.begin() + kInfo + 5);
  chunk(kMap - 8, "TMAP", SonyDisk::kTracks);
  std::fill_n(out.begin() + kMap, SonyDisk::kTracks, kMoofNoTrack);

  std::uint8_t entry = 0;
  std::size_t largest = 0;
  for (int number = 0; number < SonyDisk::kTracks; ++number) {
    if (number % 2 != 0 && !disk.double_sided) {
      continue;
    }
    const SonyDisk::Track& track = disk.track(number / 2, number % 2);
    if (std::ranges::all_of(track.bits, [](std::uint8_t byte) { return byte == 0; })) {
      continue;
    }
    const std::size_t start = out.size() / kMoofBlock;
    const std::size_t blocks = (track.bits.size() + kMoofBlock - 1) / kMoofBlock;
    largest = std::max(largest, blocks);
    out[kMap + static_cast<std::size_t>(number)] = entry;
    put_le(out, kTable + entry * std::size_t{8}, static_cast<std::uint32_t>(start), 2);
    put_le(out, kTable + entry * std::size_t{8} + 2, static_cast<std::uint32_t>(blocks), 2);
    put_le(out, kTable + entry * std::size_t{8} + 4, track.cell_count, 4);
    out.insert(out.end(), track.bits.begin(), track.bits.end());
    out.resize((start + blocks) * kMoofBlock, 0);
    ++entry;
  }
  put_le(out, kInfo + 38, static_cast<std::uint32_t>(largest), 2);
  chunk(kTable - 8, "TRKS", static_cast<std::uint32_t>(out.size() - kTable));
  put_le(out, kMoofSignature.size(), crc32(std::span(out).subspan(kMoofFirstChunk)), 4);
  return out;
}

WrittenMacDisk write_mac_disk(const MacDisk& source) {
  const SonyDisk& disk = source.disk;
  if (source.format == MacDiskFormat::kMoof) {
    return {write_moof(disk), "moof"};
  }
  const int sides = disk.double_sided ? 2 : 1;
  std::vector<std::uint8_t> data;
  std::vector<std::uint8_t> tags;
  for (int cylinder = 0; cylinder < SonyDisk::kCylinders; ++cylinder) {
    for (int side = 0; side < sides; ++side) {
      for (const auto& sector : read_mac_track(disk, cylinder, side)) {
        if (!sector) {
          return {write_moof(disk), "moof"};
        }
        tags.insert(tags.end(), sector->begin(), sector->begin() + kMacTagBytes);
        data.insert(data.end(), sector->begin() + kMacTagBytes, sector->end());
      }
    }
  }
  if (source.format == MacDiskFormat::kRaw) {
    return {std::move(data), "dsk"};
  }
  const auto encoding = static_cast<std::uint8_t>(disk.double_sided ? 1 : 0);
  return {write_disk_copy(source.header, data, tags, encoding), "dc42"};
}

std::vector<std::uint8_t> write_disk_copy(std::span<const std::uint8_t> header, std::span<const std::uint8_t> data,
                                          std::span<const std::uint8_t> tags, std::uint8_t encoding) {
  // DiskCopy's checksum: big-endian words added and the sum turned right a bit each time. The tags' leaves out the
  // first sector's.
  const auto checksum = [](std::span<const std::uint8_t> bytes) {
    std::uint32_t sum = 0;
    for (std::size_t at = 0; at + 1 < bytes.size(); at += 2) {
      sum = std::rotr(sum + ((static_cast<std::uint32_t>(bytes[at]) << 8) | bytes[at + 1]), 1);
    }
    return sum;
  };
  std::vector<std::uint8_t> out(header.begin(), header.end());
  out.resize(kDiskCopyHeader, 0);
  put_be32(out, kDiskCopyDataSize, static_cast<std::uint32_t>(data.size()));
  put_be32(out, kDiskCopyTagSize, static_cast<std::uint32_t>(tags.size()));
  put_be32(out, kDiskCopyDataSum, checksum(data));
  put_be32(out, kDiskCopyTagSum, checksum(tags.subspan(kMacTagBytes)));
  out[kDiskCopyEncoding] = encoding;
  out[kDiskCopyMagic] = 1;
  out[kDiskCopyMagic + 1] = 0;
  out.insert(out.end(), data.begin(), data.end());
  out.insert(out.end(), tags.begin(), tags.end());
  return out;
}

} // namespace vitrine::devices
