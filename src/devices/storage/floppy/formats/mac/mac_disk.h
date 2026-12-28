// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert, R. Belmont
// Derived from: MAME @ db241df3f0 src/lib/formats/ap_dsk35.cpp, as_dsk.cpp and flopimg.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/floppy/media/sony_disk.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

class MacDiskError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// What an image was, so that a written disk goes back as the same thing.
enum class MacDiskFormat : std::uint8_t { kRaw, kDiskCopy, kMoof };

struct MacDisk {
  SonyDisk disk;
  MacDiskFormat format = MacDiskFormat::kRaw;
  std::vector<std::uint8_t> header;  // a DiskCopy image's 84 bytes (its name, encoding and format)
};

// A sector's 12 tag bytes, then its 512 data bytes.
inline constexpr std::size_t kMacTagBytes = 12;
inline constexpr std::size_t kMacDataBytes = 512;
using MacSector = std::array<std::uint8_t, kMacTagBytes + kMacDataBytes>;

// A disk image by its content: DiskCopy 4.2 (with or without tags), the raw sectors of a 400K, 800K, 720K or 1.44 MB
// disk, a MOOF bitstream or an A2R's flux. Throws MacDiskError with the reason if it is none of them, or if it is an MFM
// disk and there is no `superdrive` to read it.
[[nodiscard]] MacDisk load_mac_disk(std::span<const std::uint8_t> image, bool superdrive = false);

// A blank disk, unformatted.
[[nodiscard]] MacDisk blank_mac_disk(bool double_sided);

// A GCR track's sectors as the Macintosh's driver would read them; a sector with no good header and data is empty.
[[nodiscard]] std::vector<std::optional<MacSector>> read_mac_track(const SonyDisk& disk, int cylinder, int side);

// The disk as it now is, in its image's own format. A disk whose sectors can't all be read back (a protected or a
// half-formatted one) can't be a sector image, so it is written as a MOOF: `extension` says which it is.
struct WrittenMacDisk {
  std::vector<std::uint8_t> bytes;
  std::string extension;
};
[[nodiscard]] WrittenMacDisk write_mac_disk(const MacDisk& disk);
[[nodiscard]] std::vector<std::uint8_t> write_moof(const SonyDisk& disk);

// The parts that the first Lisa's disks share with the Macintosh's: a header's five codes, a data field's (the sector's
// number, its 524 bytes and their checksums), the sectors that a track holds, and a DiskCopy 4.2 image around sectors
// and tags (`header` gives its name and format).
[[nodiscard]] std::vector<std::uint8_t> encode_mac_header(unsigned cylinder, unsigned sector, unsigned high,
                                                          unsigned format);
[[nodiscard]] std::vector<std::uint8_t> encode_mac_data(unsigned sector, std::span<const std::uint8_t> contents);
[[nodiscard]] std::vector<std::optional<MacSector>> read_mac_sectors(const SonyDisk::Track& track, std::size_t count);
[[nodiscard]] std::vector<std::uint8_t> write_disk_copy(std::span<const std::uint8_t> header,
                                                        std::span<const std::uint8_t> data,
                                                        std::span<const std::uint8_t> tags, std::uint8_t encoding);

} // namespace vitrine::devices
