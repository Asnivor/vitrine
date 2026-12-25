// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// How a CP/M machine lays its disks out: the sectors on a track, and the filing system on the sectors. Every maker had
// its own (README.md says where each of these was read from).
struct CpmDiskFormat {
  std::string_view id;      // "osborne-dd"
  std::string_view name;    // "Osborne, double density"
  std::string_view machines; // the cores that have it, between spaces: "osborne"
  int cylinders = 40;
  int sides = 1;
  int sectors = 10; // on a track of the data area
  int sector_size = 512;
  int first_sector = 1;       // the lowest number on side 0
  int boot_mark = -1;         // the number of the first track's last sector, where the ROM looks for another there
  int second_side_first = -1; // the lowest number on side 1; -1: as side 0
  bool second_side_head_0 = false; // the IDs of side 1 say side 0
  bool fm = false;                 // single density
  bool eight_inch = false;         // twice the data rate, at 360 turns a minute
  std::span<const std::uint8_t> order = {}; // the sectors as they pass the head, from 0
  // the boot tracks' own shape, where they have one (the QX-10's 16 sectors of 256)
  int boot_cylinders = 0;
  int boot_sides = 2; // how many sides of them
  int boot_sectors = 0;
  int boot_sector_size = 0;
  bool boot_fm = false; // single density on side 0 of them, and double with twice the bytes on side 1 (Regnecentralen)
  [[nodiscard]] int boot_tracks() const { return boot_cylinders * (boot_sides < sides ? boot_sides : sides); }
  // the filing system
  int reserved_tracks = 1;  // before the directory, both sides counted
  int skew = 1;             // logical sectors to physical ones
  bool side_0_first = false; // the filing system has all of side 0's tracks before side 1's; images don't
  std::uint32_t block = 1024;
  std::uint32_t directory_blocks = 2; // kept for the directory
  std::uint32_t entries = 64;         // it uses
  bool tpm_dates = false;  // TPM-III's: each fourth directory entry may hold the dates of the three before it (E1)
  bool wide = false;       // block numbers of two bytes, however few there are
  bool hc_basic = false;   // names of eleven letters of any case, and the Interface 1's header before each file

  [[nodiscard]] std::size_t track_bytes() const {
    return static_cast<std::size_t>(sectors) * static_cast<std::size_t>(sector_size);
  }
  [[nodiscard]] std::size_t data_bytes() const; // of the data area
  [[nodiscard]] std::size_t boot_bytes() const; // before it
  [[nodiscard]] std::size_t image_bytes() const { return boot_bytes() + data_bytes(); }
};

[[nodiscard]] std::span<const CpmDiskFormat> cpm_disk_formats();
[[nodiscard]] const CpmDiskFormat& cpm_disk_format(std::string_view id); // throws std::out_of_range

// The disk of an image that has only its sectors, a cylinder at a time, in the order of their numbers. A shorter image
// is one whose end was never written: the rest is filled with &E5.
[[nodiscard]] FluxDisk flux_from_cpm_sectors(std::span<const std::uint8_t> image, const CpmDiskFormat& format);
// The same image back from the disk's tracks; nothing if a track isn't of that shape. `damaged`: sectors that can't be
// read are taken as &E5, as long as most of the disk is there.
[[nodiscard]] std::optional<std::vector<std::uint8_t>>
cpm_sectors_from_flux(const FluxDisk& disk, const CpmDiskFormat& format, bool damaged = false);
// The image to save a disk in that the machine wrote to: the sectors alone if its file had only those, and still can;
// else what write_disk_image gives. `extensions`: those of the files with sectors alone, between spaces.
[[nodiscard]] std::optional<WrittenDisk> write_cpm_disk(const FluxDisk& disk, std::string_view name,
                                                        std::string_view machine, std::string_view extensions);
// The data area with its sectors in the filing system's order, from such an image.
[[nodiscard]] std::vector<std::uint8_t> cpm_data_area(std::span<const std::uint8_t> image, const CpmDiskFormat& format);
// Where that area starts in the image, and the physical sector (from 0) of each of a track's logical ones
// (with `side_0_first`, how many bytes the reserved tracks hold).
[[nodiscard]] std::size_t cpm_data_start(const CpmDiskFormat& format);
[[nodiscard]] std::vector<std::size_t> cpm_sector_order(const CpmDiskFormat& format);
// Where in the image a sector of the data area is, both counted from 0; `order` is cpm_sector_order's.
[[nodiscard]] std::size_t cpm_sector_place(const CpmDiskFormat& format, std::span<const std::size_t> order,
                                           std::size_t sector);
// Whether the data area starts with a directory: entries as CP/M writes them, with at least one file.
[[nodiscard]] bool is_cpm_directory(std::span<const std::uint8_t> data_area, const CpmDiskFormat& format);

struct CpmDisk {
  const CpmDiskFormat* format = nullptr;
  std::vector<std::uint8_t> data; // the data area (cpm_data_area)
};
// What a disk is, by its tracks and its directory; nothing if it is none of these formats.
[[nodiscard]] std::optional<CpmDisk> read_cpm_disk(const FluxDisk& disk);
// The same of an image of sectors, among the formats of these machines (between spaces; empty for any machine's).
[[nodiscard]] const CpmDiskFormat* identify_cpm_sectors(std::span<const std::uint8_t> image,
                                                        std::string_view machines = {});

// How long a file cpm_disk_with_file has room for.
[[nodiscard]] std::size_t cpm_file_room(const CpmDiskFormat& format);

// A formatted disk with one file on it (a .COM program from this computer). Throws DiskFormatError if it doesn't fit.
[[nodiscard]] FluxDisk cpm_disk_with_file(const CpmDiskFormat& format, std::string_view file_name,
                                          std::span<const std::uint8_t> file);

// What a machine's drive takes: any flux or sector format Vitrine reads, a plain image of its sectors, or a .COM
// program, which goes on a disk of the format `program_format`. Throws DiskFormatError.
[[nodiscard]] FluxDisk load_cpm_disk(std::span<const std::uint8_t> file, std::string_view name,
                                     std::string_view machine, std::string_view program_format);

} // namespace vitrine::devices
