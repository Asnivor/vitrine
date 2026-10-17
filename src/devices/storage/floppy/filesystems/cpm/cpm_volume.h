// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::devices {

// A disk read as the CP/M 2.2 filing system on it, as AMSDOS and ParaDOS lay it out: the format from the
// first sector ID on track 0, files from the directory, sectors by track and ID. Reads and writes go
// through the FluxDisk, so writes are the disk's like any drive's.
class CpmVolume {
public:
  struct Entry {
    std::string name, ext;
    int size = 0;
    bool read_only = false;
  };

  // The formats by their first sector ID: &C1 AMSDOS data, &41 AMSDOS system (two reserved tracks), &01
  // IBM (one reserved track, 8 sectors), &91 ParaDOS 80. Nullopt when none is recognised.
  [[nodiscard]] static std::optional<CpmVolume> open(FluxDisk* disk);

  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read_sector(int track, int id) const;
  bool write_sector(int track, int id, const std::vector<std::uint8_t>& data);
  // The visible files (users 0-15, not marked system), one per name.
  [[nodiscard]] std::vector<Entry> list() const;
  // A file by "NAME.EXT" (upper case), or nullopt.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> read_file(const std::string& name) const;
  [[nodiscard]] int free_kilobytes() const;

private:
  CpmVolume(FluxDisk* disk, int spt, int first_id, int reserved, int block_size, int dir_entries, int blocks)
      : disk_(disk), sectors_per_track_(spt), first_id_(first_id), reserved_tracks_(reserved), block_size_(block_size),
        dir_entries_(dir_entries), blocks_(blocks) {}
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> logical_sector(int n) const;
  [[nodiscard]] std::vector<std::uint8_t> block(int b) const;
  [[nodiscard]] std::vector<std::vector<std::uint8_t>> directory() const;
  [[nodiscard]] int records(const std::vector<std::uint8_t>& e) const;

  FluxDisk* disk_;
  int sectors_per_track_, first_id_, reserved_tracks_, block_size_, dir_entries_, blocks_;
};

} // namespace vitrine::devices
