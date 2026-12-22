// SPDX-License-Identifier: GPL-2.0-or-later
// Hatari contributors, Nicolas Pomarede
// Derived from: Hatari src/floppy_stx.c (2.6.1, FDC_ReadSector_STX timing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atarist/stx.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
// Pasti v3 track records (Sarnau's format description, MAME pasti_dsk.cpp).
constexpr unsigned kHeader = 16;
constexpr unsigned kDescriptor = 16;
constexpr int kSectorRecords = 1;
constexpr int kTrackImage = 0x40;
constexpr int kSyncPosition = 0x80;
constexpr int kBadCrc = 8;
constexpr int kMissingData = 0x10;
constexpr int kDeleted = 0x20;
constexpr int kFuzzy = 0x80;
constexpr int kVariableTime = 1;
constexpr int kBlockBytes = 16;
constexpr int kTimingHeader = 4;
constexpr int kFdcPeriodNs = 125;
constexpr int kTimingUnit = 32;
constexpr int kBlockOverhead = 28;
constexpr int kCellsPerByte = 16;

std::span<const std::uint8_t> slice(std::span<const std::uint8_t> data, std::size_t offset, std::size_t size) {
  if (offset > data.size() || size > data.size() - offset) {
    throw DiskFormatError("An STX record extends beyond its track.");
  }
  return data.subspan(offset, size);
}

unsigned word(std::span<const std::uint8_t> data, int offset) {
  const auto bytes = slice(data, offset, 2);
  return bytes[0] + 256u * bytes[1];
}

unsigned long_word(std::span<const std::uint8_t> data, int offset) {
  return word(data, offset) | (word(data, offset + 2) << 16);
}

// A track image contains WD read-track bytes. Overlay the sector observations
// at their angular positions, including the missing-clock marks that a normal
// stream of MFM bytes cannot encode. The weak mask marks only data cells.
class Revolution {
public:
  Revolution(int length, std::span<const std::uint8_t> image) : size_(length * kCellsPerByte) {
    MfmTrackWriter writer;
    for (int i = 0; i < length; ++i) {
      writer.write_byte(i < static_cast<int>(image.size()) ? image[i] : 0x4e);
    }
    cells_ = writer.build()->packed_cells();
    weak_.resize(cells_.size());
  }

  void sector(std::span<const std::uint8_t> header, std::span<const std::uint8_t> bytes,
              std::span<const std::uint8_t> fuzz, std::span<const std::uint8_t> blocks = {}) {
    MfmTrackWriter writer;
    // The position is in data bits, measured to the first ID byte after FE.
    const int start = static_cast<int>(word(header, 4)) * 2 - 4 * kCellsPerByte;
    for (int i = 0; i < 3; ++i) {
      writer.write_sync_a1();
    }
    writer.write_byte(0xfe);
    writer.write_bytes(header.subspan(8, 6)); // CHRN and the recorded ID CRC
    int data_start = 0;
    if (!bytes.empty()) {
      writer.write_bytes(0x4e, 22);
      writer.write_bytes(0, 12);
      auto crc = crc16::kInit;
      for (int i = 0; i < 3; ++i) {
        writer.write_sync_a1();
        crc = crc16::update(crc, 0xa1);
      }
      const std::uint8_t mark = (header[14] & kDeleted) != 0 ? 0xf8 : 0xfb;
      writer.write_byte(mark);
      crc = crc16::update(crc, mark);
      data_start = writer.cell_count();
      const auto duration = word(header, 6);
      if (duration != 0 || !blocks.empty()) {
        auto& field = timings_.emplace_back();
        field.cell = (size_ + start + data_start) % size_;
        auto& times = field.nanoseconds;
        times.push_back(0);
        if (blocks.empty()) {
          for (std::size_t i = 1; i <= bytes.size(); ++i) {
            times.push_back(duration * 1000ull * i / bytes.size());
          }
        } else {
          // Pasti 0.4b stores big-endian counts for each 16-byte block.
          // Accumulate endpoints before rounding to host cycles.
          for (std::size_t i = 0; i < blocks.size(); i += 2) {
            const int units = blocks[i] * 256 + blocks[i + 1];
            const auto ns = (units * kTimingUnit + kBlockOverhead) * static_cast<std::int64_t>(kFdcPeriodNs);
            const auto base = times.back();
            for (int j = 1; j <= kBlockBytes; ++j) {
              times.push_back(base + ns * j / kBlockBytes);
            }
          }
        }
      }
      for (const auto byte : bytes) {
        writer.write_byte(byte);
        crc = crc16::update(crc, byte);
      }
      if ((header[14] & kBadCrc) != 0) {
        crc ^= 0xffff;
      }
      writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
      writer.write_byte(static_cast<std::uint8_t>(crc));
    }
    const auto field = writer.build();
    for (int i = 0; i < field->cell_count(); ++i) {
      const int cell = (size_ + start + i) % size_;
      const auto mask = static_cast<std::uint8_t>(1 << (cell & 7));
      auto& target = cells_[cell / 8];
      target = static_cast<std::uint8_t>((target & ~mask) | (field->cell(i) ? mask : 0));
      // Hatari floppy_stx.c FDC_ReadSector_STX: a set mask bit preserves
      // the read value. A clear bit changes on successive revolutions.
      const int bit = i - data_start;
      weak_[cell / 8] &= ~mask;
      if (bit >= 0 && (bit & 1) != 0 && bit / 16 < static_cast<int>(fuzz.size()) &&
          (fuzz[bit / 16] & (0x80 >> ((bit / 2) & 7))) == 0) {
        weak_[cell / 8] |= mask;
      }
    }
  }

  FluxDisk::Track build() {
    return std::make_shared<MfmTrack>(std::move(cells_), size_, std::move(weak_), std::vector<std::uint32_t>{},
                                      std::move(timings_));
  }

private:
  int size_;
  std::vector<std::uint8_t> cells_;
  std::vector<std::uint8_t> weak_;
  std::vector<MfmTrack::FieldTiming> timings_;
};

FluxDisk::Track read_track(std::span<const std::uint8_t> record, int revision) {
  const unsigned count = word(record, 8);
  const unsigned flags = word(record, 10);
  const auto body = record.subspan(kHeader);
  if (count > 64) {
    throw DiskFormatError("The STX track has too many sectors.");
  }
  if ((flags & kSectorRecords) == 0) {
    std::vector<TrackSector> sectors;
    for (unsigned i = 0; i < count; ++i) {
      auto& sector = sectors.emplace_back();
      sector.c = record[14] & 127;
      sector.h = record[14] >> 7;
      sector.r = static_cast<std::uint8_t>(i + 1);
      sector.n = 2;
      const auto bytes = slice(body, i * 512, 512);
      sector.data.assign(bytes.begin(), bytes.end());
    }
    return mfm_format::build_standard_track(sectors, 24);
  }
  auto fuzz = slice(body, count * kDescriptor, long_word(record, 4));
  const auto data = body.subspan(count * kDescriptor + fuzz.size());
  std::span<const std::uint8_t> image;
  std::size_t timing_offset = 0;
  if ((flags & kTrackImage) != 0) {
    const int offset = (flags & kSyncPosition) != 0 ? 2 : 0;
    image = slice(data, offset + 2, word(data, offset));
    timing_offset = offset + 2 + image.size();
  }
  // Observations may point inside the track image or into separate
  // sector data. The revision 2 table follows the last of both.
  for (unsigned i = 0; i < count; ++i) {
    const auto header = slice(body, i * kDescriptor, kDescriptor);
    if ((header[14] & kMissingData) == 0) {
      const std::size_t offset = long_word(header, 0);
      timing_offset = std::max(timing_offset, offset + (128u << (header[11] & 3)));
    }
  }
  timing_offset += kTimingHeader;
  const auto length = word(record, 12);
  Revolution track(length >= 5000 && length <= 8000 ? static_cast<int>(length) : 6250, image);
  for (unsigned i = 0; i < count; ++i) {
    const auto header = slice(body, i * kDescriptor, kDescriptor);
    if ((header[14] & kMissingData) != 0) {
      track.sector(header, {}, {});
      continue;
    }
    const auto size = 128u << (header[11] & 3);
    const auto bytes = slice(data, long_word(header, 0), size);
    const auto mask = slice(fuzz, 0, (header[14] & kFuzzy) != 0 ? size : 0);
    std::span<const std::uint8_t> blocks;
    if (revision == 2 && (header[14] & kVariableTime) != 0) {
      blocks = slice(data, timing_offset, size / kBlockBytes * 2);
      timing_offset += blocks.size();
    }
    track.sector(header, bytes, mask, blocks);
    fuzz = fuzz.subspan(mask.size());
  }
  return track.build();
}
} // namespace

FluxDisk load_stx(std::span<const std::uint8_t> data) {
  const auto header = slice(data, 0, kHeader);
  if (long_word(header, 0) != 0x00595352 || word(header, 4) != 3 || header[10] == 0) {
    throw DiskFormatError("Expected a version 3 Pasti image.");
  }
  FluxDisk disk;
  data = data.subspan(kHeader);
  for (int i = 0; i < header[10]; ++i) {
    const auto record = slice(data, 0, long_word(data, 0));
    if (record.size() < kHeader) {
      throw DiskFormatError("The STX track header is incomplete.");
    }
    disk.set_track(record[14] & 127, record[14] >> 7, read_track(record, header[11]));
    data = data.subspan(record.size());
  }
  disk.write_protected = true;
  return disk;
}
} // namespace vitrine::devices
