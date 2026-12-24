// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/laser_nic/laser_nic.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kByteMark = 0x80; // set in every byte on a disk
constexpr std::uint8_t kGap = 0xFF;
constexpr std::uint8_t kMark = 0xD5;
constexpr std::size_t kByteCells = 8;
constexpr std::size_t kSyncCells = 10;
constexpr std::size_t kLeastSync = 4; // the &FF before a mark that are a gap
constexpr std::size_t kLeastGap = 6;  // what padding leaves

struct DiskByte {
  std::uint8_t value;
  bool sync;
  [[nodiscard]] std::size_t cells() const { return sync ? kSyncCells : kByteCells; }
};

std::vector<DiskByte> track_bytes(std::span<const std::uint8_t> image) {
  std::vector<DiskByte> bytes;
  for (const std::uint8_t value : image) {
    if ((value & kByteMark) != 0) {
      bytes.push_back({value, false});
    }
  }
  std::size_t run = 0;
  for (std::size_t at = 0; at <= bytes.size(); ++at) {
    const bool end = at == bytes.size();
    if (!end && bytes[at].value == kGap) {
      ++run;
      continue;
    }
    if (end || (bytes[at].value == kMark && run >= kLeastSync)) {
      for (std::size_t back = 1; back <= run; ++back) {
        bytes[at - back].sync = true;
      }
    }
    run = 0;
  }
  return bytes;
}

// Takes padding out of the longest gap, a byte at a time, until the track fits on the disk.
void fit(std::vector<DiskByte>& bytes) {
  std::size_t cells = 0;
  for (const DiskByte& byte : bytes) {
    cells += byte.cells();
  }
  while (cells > NibbleDisk::kCells) {
    std::size_t longest = 0;
    std::size_t longest_end = 0;
    std::size_t run = 0;
    for (std::size_t at = 0; at < bytes.size(); ++at) {
      run = bytes[at].sync ? run + 1 : 0;
      if (run > longest) {
        longest = run;
        longest_end = at;
      }
    }
    if (longest < kLeastGap) {
      return; // the rest is cut off
    }
    bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(longest_end));
    cells -= kSyncCells;
  }
}

} // namespace

bool is_laser_nic(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() % NibbleDisk::kImageTrack != 0 ||
      image.size() / NibbleDisk::kImageTrack < NibbleDisk::kSideTracks) {
    return false;
  }
  // the directory's tracks may be damaged, the marks are everywhere
  constexpr std::size_t kLeastSectors = 100;
  std::size_t sectors = 0;
  for (std::size_t at = 0; at + 2 < image.size(); ++at) {
    if (image[at] == kMark && image[at + 1] == 0xAA && image[at + 2] == 0xAD) {
      ++sectors;
    }
  }
  return sectors >= kLeastSectors;
}

NibbleDisk NibbleDisk::from_nic(std::span<const std::uint8_t> image) {
  if (!is_laser_nic(image)) {
    throw std::runtime_error("Not a Laser 500 disk image (.nic): 8192 bytes a track with the disk's own marks in them");
  }
  NibbleDisk disk;
  for (std::size_t start = 0; start < image.size(); start += kImageTrack) {
    auto bytes = track_bytes(image.subspan(start, kImageTrack));
    fit(bytes);
    Cells cells;
    cells.reserve(kCells);
    const auto add = [&](DiskByte byte) {
      for (std::size_t cell = 0; cell < byte.cells() && cells.size() < kCells; ++cell) {
        const int bit = cell < kByteCells ? (byte.value >> (kByteCells - 1 - cell)) & 1 : 0;
        cells.push_back(static_cast<std::uint8_t>(bit));
      }
    };
    for (const DiskByte byte : bytes) {
      add(byte);
    }
    while (cells.size() < kCells) {
      add({kGap, true});
    }
    disk.tracks_.push_back(std::move(cells));
  }
  return disk;
}

std::vector<std::uint8_t> NibbleDisk::to_nic() const {
  std::vector<std::uint8_t> image;
  image.reserve(tracks_.size() * kImageTrack);
  for (const Cells& cells : tracks_) {
    // From a gap's start, so that no sector is torn in two: two of its bytes, which no data can look like.
    const auto gap_at = [&](std::size_t at) {
      for (std::size_t cell = 0; cell < 2 * kSyncCells; ++cell) {
        const bool one = cells[(at + cell) % kCells] != 0;
        if (one != (cell % kSyncCells < kByteCells)) {
          return false;
        }
      }
      return true;
    };
    std::size_t start = 0;
    while (start < kCells && !gap_at(start)) {
      ++start;
    }
    std::vector<std::uint8_t> bytes;
    unsigned shifter = 0;
    for (std::size_t count = 0; count < kCells; ++count) {
      shifter = (shifter << 1) | cells[(start + count) % kCells];
      if ((shifter & kByteMark) != 0) {
        bytes.push_back(static_cast<std::uint8_t>(shifter));
        shifter = 0;
      }
    }
    bytes.resize(kImageTrack, 0);
    image.insert(image.end(), bytes.begin(), bytes.end());
  }
  return image;
}

std::size_t NibbleDisk::track_at(int cylinder, int side) const {
  const auto wanted = static_cast<std::size_t>(std::max(cylinder, 0));
  if (sides() == 2) {
    return std::min(wanted, kSideTracks - 1) + (side != 0 ? kSideTracks : 0);
  }
  return std::min(wanted, tracks_.size() - 1);
}

void NibbleDisk::begin_write(std::size_t track) { originals_.try_emplace(track, tracks_[track]); }

void NibbleDisk::sync_writes(emu::StateArchive& archive) {
  archive.section("written", 1, [&] {
    auto count = static_cast<std::uint32_t>(originals_.size());
    archive.sync("count", count);
    if (archive.is_reading()) {
      for (auto& [track, cells] : originals_) {
        tracks_[track] = std::move(cells);
      }
      originals_.clear();
    }
    auto next = originals_.begin();
    for (std::uint32_t index = 0; index < count; ++index) {
      std::uint32_t track = archive.is_reading() ? 0 : static_cast<std::uint32_t>(next->first);
      archive.sync("track", track);
      std::vector<std::uint8_t> packed(kCells / 8);
      if (!archive.is_reading()) {
        const Cells& cells = tracks_[track];
        for (std::size_t cell = 0; cell < kCells; ++cell) {
          packed[cell / 8] = static_cast<std::uint8_t>(packed[cell / 8] | (cells[cell] << (cell % 8)));
        }
        ++next;
      }
      archive.sync_array("cells", std::span(packed));
      if (archive.is_reading()) {
        if (track >= tracks_.size()) {
          throw std::runtime_error("The savestate has a track this disk doesn't");
        }
        begin_write(track);
        for (std::size_t cell = 0; cell < kCells; ++cell) {
          tracks_[track][cell] = static_cast<std::uint8_t>((packed[cell / 8] >> (cell % 8)) & 1);
        }
      }
    }
  });
}

} // namespace vitrine::devices
