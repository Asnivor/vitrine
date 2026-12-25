// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

HardSectorDisk::HardSectorDisk(const Layout& layout)
    : layout_(layout),
      bytes_(static_cast<std::size_t>(layout.cylinders) * static_cast<std::size_t>(layout.sides) * track_size(), 0),
      original_(bytes_),
      written_(static_cast<std::size_t>(layout.cylinders) * static_cast<std::size_t>(layout.sides), 0) {}

HardSectorDisk::HardSectorDisk(const Layout& layout, std::span<const std::uint8_t> image) : HardSectorDisk(layout) {
  std::copy_n(image.begin(), std::min(image.size(), bytes_.size()), bytes_.begin());
  finish_loading();
}

void HardSectorDisk::write_bit(int cylinder, int side, int position, bool value) {
  if (!has_track(cylinder, side)) {
    return;
  }
  std::uint8_t& byte = bytes_[start(cylinder, side) + static_cast<std::size_t>(position / 8)];
  const int mask = 1 << (position % 8);
  byte = static_cast<std::uint8_t>(value ? byte | mask : byte & ~mask);
  written_[track_index(cylinder, side)] = 1;
}

void HardSectorDisk::write_byte(int cylinder, int side, int number, int offset, std::uint8_t value) {
  if (!has_track(cylinder, side) || number >= layout_.sectors || offset >= layout_.sector_bytes) {
    return;
  }
  bytes_[sector_start(cylinder, side, number) + static_cast<std::size_t>(offset)] = value;
  written_[track_index(cylinder, side)] = 1;
}

std::span<const std::uint8_t> HardSectorDisk::sector(int cylinder, int side, int number) const {
  return std::span(bytes_).subspan(sector_start(cylinder, side, number),
                                   static_cast<std::size_t>(layout_.sector_bytes));
}

std::span<std::uint8_t> HardSectorDisk::sector_to_fill(int cylinder, int side, int number) {
  return std::span(bytes_).subspan(sector_start(cylinder, side, number),
                                   static_cast<std::size_t>(layout_.sector_bytes));
}

bool HardSectorDisk::has_writes() const {
  return std::ranges::any_of(written_, [](std::uint8_t written) { return written != 0; });
}

void HardSectorDisk::sync_writes(emu::StateArchive& archive) {
  archive.section("hard_sector_writes", 1, [&] {
    archive.sync_array("written", std::span(written_));
    if (archive.is_reading()) {
      bytes_ = original_;
    }
    for (std::size_t track = 0; track < written_.size(); ++track) {
      if (written_[track] != 0) {
        archive.sync_array("track" + std::to_string(track),
                           std::span(bytes_).subspan(track * track_size(), track_size()));
      }
    }
  });
}

} // namespace vitrine::devices
