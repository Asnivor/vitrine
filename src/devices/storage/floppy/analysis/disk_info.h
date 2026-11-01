// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/analysis/disk_protection.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::devices {

// What a disk holds, read off its tracks as a drive would (the disk information panel and
// vitrine-cli disk-info). Read-only: nothing here changes the disk.

struct SectorReport {
  std::uint8_t c = 0, h = 0, r = 0, n = 0;
  int data_bytes = 0;     // what the data field actually holds
  bool deleted = false;   // a Deleted Data address mark
  bool id_crc_ok = true;
  bool data_crc_ok = true;
  bool has_data = true;   // an ID without a data field
  bool weak = false;      // reads differently from one pass to the next
};

struct TrackReport {
  int cylinder = 0;
  int side = 0;
  bool present = false;  // the image has the track at all
  std::vector<SectorReport> sectors;
};

// A file in the disk's catalogue.
struct CatalogueEntry {
  std::string name;       // "ROBOCOP.BIN", "boot<B>" (TR-DOS shows its type letter)
  int user = 0;           // +3DOS user area
  int size = 0;           // bytes on the disk
  bool read_only = false;
  bool system = false;    // hidden from CAT
  // The +3DOS header, if the file has one (or TR-DOS's own fields).
  std::string kind;       // "BASIC", "CODE", "Number array", "Character array", "SCREEN$"..., or empty
  int length = 0;         // as the header gives it
  std::optional<int> autostart;  // BASIC: the line it runs from
  std::optional<int> address;    // CODE: where it loads
};

struct DiskReport {
  int cylinders = 0;
  int sides = 0;
  std::vector<TrackReport> tracks;  // by cylinder, then side
  // The layout most tracks share (nine 512-byte sectors on a +3 disk, sixteen of 256 on TR-DOS).
  int usual_sectors = 0;
  int usual_n = 0;
  DiskProtection protection = DiskProtection::None;
  // The +3 boots a disk whose first sector is a boot sector (its bytes add up to 3, modulo 256): the
  // Loader runs it instead of looking for a DISK program. Protected games mostly boot this way.
  bool boot_sector = false;
  std::string filesystem;           // "+3DOS", "+3DOS (CPC data format)", "TR-DOS", "SAMDOS", "G+DOS", "UNI-DOS", or empty
  std::string label;                // TR-DOS's disk label
  std::vector<CatalogueEntry> files;
  int free_bytes = -1;              // -1 if unknown
};

[[nodiscard]] DiskReport analyse_disk(const FluxDisk& disk);
// The track differs from the disk's usual layout, or has a sector that is deleted, damaged or weak.
[[nodiscard]] bool unusual(const DiskReport& report, const TrackReport& track);
// The report as a core's DiskInfo service gives it (the disk panel's view); `name` is the medium's.
[[nodiscard]] emu::DiskInfo::Report disk_info_report(const DiskReport& report, std::string name);

} // namespace vitrine::devices
