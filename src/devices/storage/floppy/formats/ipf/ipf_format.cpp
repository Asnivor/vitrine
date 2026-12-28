// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SPS IPF images: the CAPS record container (12-byte headers: type, big-endian length, CRC) with an
// INFO record, an IMGE record per track and side, and DATA records holding block descriptors and
// their data streams. Each track is rolled into MFM cells: Sync and Raw samples are cells as they
// stand (8 per byte), Data and Gap samples are bytes to encode (16 cells each) unless the block is of raw cells, Fuzzy
// elements become weak cells, and each block is followed by its gap, filled with 4E.
//
// Not read: the record and data CRCs, which only flag a damaged file.

#include "devices/storage/floppy/formats/disk_formats.h"

#include <map>

namespace vitrine::devices {

namespace {

enum class DataType { End = 0, Sync = 1, Data = 2, Gap = 3, Raw = 4, Fuzzy = 5 };

struct DataElement {
  DataType type = DataType::End;
  int size = 0;              // in bytes, or bits when the block says so
  bool size_in_bits = false;
  std::vector<std::uint8_t> sample;  // empty for Fuzzy
};

struct Block {
  int data_bits = 0;
  int gap_bits = 0;
  int flags = 0;  // bit 2: sizes in bits
  bool cells_as_stored = false; // its encoding is "raw": Data and Gap are cells already (a Commodore's GCR)
  int data_offset = 0;
  std::vector<DataElement> elements;
  [[nodiscard]] bool data_in_bit() const { return (flags & 0x04) != 0; }
};

struct Image {
  int track = 0, side = 0;
  int data_bits = 0;
  int block_count = 0;
  int data_key = 0;
};

std::int32_t be32(std::span<const std::uint8_t> d, std::size_t o) {
  return static_cast<std::int32_t>((static_cast<std::uint32_t>(d[o]) << 24) | (static_cast<std::uint32_t>(d[o + 1]) << 16) |
                                   (static_cast<std::uint32_t>(d[o + 2]) << 8) | d[o + 3]);
}

bool has_caps_magic(std::span<const std::uint8_t> d) {
  return d.size() >= 12 && d[0] == 'C' && d[1] == 'A' && d[2] == 'P' && d[3] == 'S';
}

bool is_type(std::span<const std::uint8_t> d, std::size_t pos, const char* type) {
  return d[pos] == type[0] && d[pos + 1] == type[1] && d[pos + 2] == type[2] && d[pos + 3] == type[3];
}

void read_elements(std::span<const std::uint8_t> d, std::size_t start, std::size_t limit, Block& block) {
  std::size_t p = start;
  while (p < limit) {
    const int head = d[p++];
    if (head == 0) {
      break;  // a null head ends the list
    }
    const int size_width = (head >> 5) & 0x07;
    DataElement e;
    e.type = static_cast<DataType>(head & 0x1F);
    for (int i = 0; i < size_width && p < limit; ++i) {
      const std::uint32_t size = static_cast<std::uint32_t>(e.size) << 8 | d[p++];
      if (size > 16 * 1024 * 1024) {
        throw DiskFormatError("an IPF element is too large");
      }
      e.size = static_cast<int>(size);
    }
    e.size_in_bits = block.data_in_bit();
    if (e.type != DataType::Fuzzy) {
      const std::size_t bytes = static_cast<std::size_t>(block.data_in_bit() ? (e.size + 7) / 8 : e.size);
      if (e.size < 0 || p + bytes > limit) {
        break;
      }
      e.sample.assign(d.begin() + static_cast<std::ptrdiff_t>(p), d.begin() + static_cast<std::ptrdiff_t>(p + bytes));
      p += bytes;
    }
    block.elements.push_back(std::move(e));
  }
}

void emit_gap(MfmTrackWriter& w, int gap_cells) {
  const int full = gap_cells / 16;
  for (int i = 0; i < full; ++i) {
    w.write_byte(0x4E);
  }
  if (const int rest = gap_cells - full * 16; rest > 0) {
    w.write_raw_cells({}, rest);
  }
}

} // namespace

bool caps_has_record(std::span<const std::uint8_t> d, const char* type) {
  if (!has_caps_magic(d)) {
    return false;
  }
  std::size_t pos = 0;
  while (pos + 12 <= d.size()) {
    const auto length = be32(d, pos + 4);
    if (length < 12 || pos + static_cast<std::size_t>(length) > d.size()) {
      return false;
    }
    if (is_type(d, pos, type)) {
      return true;
    }
    std::size_t advance = static_cast<std::size_t>(length);
    // a DATA record's extra block follows it, outside its length
    if (is_type(d, pos, "DATA") && pos + 16 <= d.size()) {
      const auto extra = be32(d, pos + 12);
      if (extra < 0 || pos + advance + static_cast<std::size_t>(extra) > d.size()) {
        return false;
      }
      advance += static_cast<std::size_t>(extra);
    }
    pos += advance;
  }
  return false;
}

// The CAPS container holds IPF (INFO and IMGE records) and CT Raw (TRCK records) alike: the magic
// alone does not say which.
bool is_ipf(std::span<const std::uint8_t> d) { return caps_has_record(d, "INFO"); }

FluxDisk flux_from_ipf(std::span<const std::uint8_t> d) {
  if (!is_ipf(d)) {
    throw DiskFormatError("not an IPF image");
  }
  std::vector<Image> images;
  std::map<int, std::vector<Block>> data;
  std::size_t pos = 0;
  while (pos + 12 <= d.size()) {
    const auto length = be32(d, pos + 4);
    if (length < 12 || pos + static_cast<std::size_t>(length) > d.size()) {
      break;
    }
    if (is_type(d, pos, "IMGE") && pos + 12 + 56 <= d.size()) {
      const std::size_t o = pos + 12;
      images.push_back({be32(d, o), be32(d, o + 4), be32(d, o + 28), be32(d, o + 40), be32(d, o + 52)});
    } else if (is_type(d, pos, "DATA") && pos + 28 <= d.size()) {
      const std::size_t o = pos + 12;
      const auto extra_len = be32(d, o);
      const int key = be32(d, o + 12);
      const std::size_t extra = pos + static_cast<std::size_t>(length);
      const std::size_t next = extra + static_cast<std::size_t>(std::max(extra_len, 0));
      if (extra_len <= 0 || next > d.size()) {
        pos += static_cast<std::size_t>(length);
        continue;
      }
      int block_count = 0;
      for (const auto& img : images) {
        if (img.data_key == key) {
          block_count = img.block_count;
          break;
        }
      }
      auto& blocks = data[key];
      for (int b = 0; b < block_count; ++b) {
        const std::size_t bd = extra + static_cast<std::size_t>(b) * 32;
        if (bd + 32 > d.size()) {
          break;
        }
        Block block;
        block.data_bits = be32(d, bd);
        block.gap_bits = be32(d, bd + 4);
        block.cells_as_stored = be32(d, bd + 16) == 2;
        block.flags = be32(d, bd + 20);
        block.data_offset = be32(d, bd + 28);
        if (block.data_bits > 0 && block.data_offset > 0) {
          read_elements(d, extra + static_cast<std::size_t>(block.data_offset), next, block);
        }
        blocks.push_back(std::move(block));
      }
      pos = next;
      continue;
    }
    pos += static_cast<std::size_t>(length);
  }

  FluxDisk disk;
  for (const auto& img : images) {
    const auto it = data.find(img.data_key);
    if (it == data.end() || img.block_count == 0 || img.data_bits == 0) {
      continue;
    }
    MfmTrackWriter w;
    for (const auto& block : it->second) {
      for (const auto& e : block.elements) {
        switch (e.type) {
        case DataType::Sync:
        case DataType::Raw: w.write_raw_cells(e.sample, e.size_in_bits ? e.size : e.size * 8); break;
        case DataType::Data:
        case DataType::Gap:
          if (e.size_in_bits || block.cells_as_stored) {
            w.write_raw_cells(e.sample, e.size_in_bits ? e.size : e.size * 8);
          } else {
            w.write_bytes(e.sample);
          }
          break;
        case DataType::Fuzzy:
          w.write_weak_cells(e.size_in_bits ? e.size : e.size * (block.cells_as_stored ? 8 : 16));
          break;
        default: break;
        }
      }
      emit_gap(w, block.gap_bits);
    }
    disk.set_track(img.track, img.side, w.build());
  }
  return disk;
}

} // namespace vitrine::devices
