// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layouts are from SimCoupe's Disk.cpp (SAD) and SAMdisk's types/sdf.cpp and sbt.cpp (SDF and SBT,
// MIT): read for the formats, not ported.

#include "devices/storage/floppy/formats/sam/sam_formats.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <miniz.h>

#include <algorithm>
#include <cstring>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::string_view kSadSignature = "Aley's disk backup";
constexpr std::size_t kSadHeader = 22;

constexpr int kSdfTrack = 512 * 12;
constexpr int kSdfSides = 2;
constexpr std::uint8_t kSdfCrcError = 0x08, kSdfNotFound = 0x10, kSdfDeleted = 0x20;

// A gap 3 that fits `count` sectors of `size` bytes in one revolution (6250 bytes of MFM at 250
// kbit/s): each sector costs 62 bytes of ID, gaps and sync besides its data, and the track's start
// about 146.
int fitting_gap3(int count, int size) {
  if (count <= 0) {
    return 78;
  }
  return std::clamp((6250 - 146 - count * (62 + size)) / count, 1, 78);
}

bool sad_header_ok(std::span<const std::uint8_t> d) {
  if (d.size() < kSadHeader || std::memcmp(d.data(), kSadSignature.data(), kSadSignature.size()) != 0) {
    return false;
  }
  const int heads = d[18], cyls = d[19], sectors = d[20], size = d[21] << 6;
  return heads >= 1 && heads <= 2 && cyls >= 1 && cyls <= 127 && sectors >= 1 && sectors <= 255 && size >= 128 &&
         size <= 4096 && (size & (size - 1)) == 0;
}

bool is_gzip(std::span<const std::uint8_t> d) { return d.size() > 18 && d[0] == 0x1F && d[1] == 0x8B && d[2] == 8; }

} // namespace

std::vector<std::uint8_t> gunzip(std::span<const std::uint8_t> d) {
  if (!is_gzip(d)) {
    return {};
  }
  // the member header: 10 bytes, then the optional extra field, name, comment and header CRC
  const std::uint8_t flags = d[3];
  std::size_t at = 10;
  if ((flags & 0x04) != 0) {
    if (at + 2 > d.size()) {
      return {};
    }
    at += 2 + static_cast<std::size_t>(d[at] | (d[at + 1] << 8));
  }
  for (const std::uint8_t field : {std::uint8_t{0x08}, std::uint8_t{0x10}}) {  // name, comment: NUL-ended
    if ((flags & field) != 0) {
      while (at < d.size() && d[at] != 0) {
        ++at;
      }
      ++at;
    }
  }
  if ((flags & 0x02) != 0) {
    at += 2;
  }
  if (at >= d.size()) {
    return {};
  }
  std::size_t out_size = 0;
  void* p = tinfl_decompress_mem_to_heap(d.data() + at, d.size() - at, &out_size, 0);
  if (p == nullptr) {
    return {};
  }
  std::vector<std::uint8_t> out(static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + out_size);
  mz_free(p);
  return out;
}

bool is_sad(std::span<const std::uint8_t> d) {
  if (sad_header_ok(d)) {
    return true;
  }
  if (!is_gzip(d)) {
    return false;
  }
  const auto inner = gunzip(d);
  return sad_header_ok(inner);
}

FluxDisk flux_from_sad(std::span<const std::uint8_t> d) {
  std::vector<std::uint8_t> inflated;
  if (!sad_header_ok(d)) {
    inflated = gunzip(d);
    d = inflated;
    if (!sad_header_ok(d)) {
      throw DiskFormatError("not a SAD disk image");
    }
  }
  const int heads = d[18], cyls = d[19], sectors = d[20], size = d[21] << 6;
  const auto track_bytes = static_cast<std::size_t>(sectors) * static_cast<std::size_t>(size);
  const auto data = d.subspan(kSadHeader);
  std::uint8_t n = 0;
  while ((128 << n) < size) {
    ++n;
  }
  // MGT's own gap 3 for its 10 x 512 format (as the +D's DiskGeometry::mgt()); otherwise one that fits
  const int gap3 = sectors == 10 && size == 512 ? 24 : fitting_gap3(sectors, size);
  FluxDisk disk;
  for (int h = 0; h < heads; ++h) {
    for (int c = 0; c < cyls; ++c) {
      // side by side: all of side 0, then side 1 (a part-written image reads the rest as zeros)
      const auto base = (static_cast<std::size_t>(h) * static_cast<std::size_t>(cyls) + static_cast<std::size_t>(c)) * track_bytes;
      std::vector<TrackSector> track;
      for (int s = 0; s < sectors; ++s) {
        TrackSector sec;
        sec.c = static_cast<std::uint8_t>(c);
        sec.h = static_cast<std::uint8_t>(h);
        sec.r = static_cast<std::uint8_t>(s + 1);
        sec.n = n;
        sec.data.assign(static_cast<std::size_t>(size), 0);
        const auto at = base + static_cast<std::size_t>(s) * static_cast<std::size_t>(size);
        if (at < data.size()) {
          std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(at), std::min<std::size_t>(static_cast<std::size_t>(size), data.size() - at),
                      sec.data.begin());
        }
        track.push_back(std::move(sec));
      }
      disk.set_track(c, h, mfm_format::build_standard_track(track, gap3));
    }
  }
  return disk;
}

bool is_sdf_size(std::span<const std::uint8_t> d) {
  for (int cyls = 80; cyls <= 83; ++cyls) {
    if (d.size() == static_cast<std::size_t>(cyls) * kSdfSides * kSdfTrack) {
      return true;
    }
  }
  return false;
}

FluxDisk flux_from_sdf(std::span<const std::uint8_t> d) {
  if (!is_sdf_size(d)) {
    throw DiskFormatError("an SDF disk image is 80 to 83 cylinders of two 6144-byte tracks");
  }
  const int cyls = static_cast<int>(d.size() / (kSdfSides * kSdfTrack));
  FluxDisk disk;
  for (int c = 0; c < cyls; ++c) {
    for (int h = 0; h < kSdfSides; ++h) {
      const auto t = d.subspan((static_cast<std::size_t>(c) * kSdfSides + static_cast<std::size_t>(h)) * kSdfTrack, kSdfTrack);
      std::vector<TrackSector> track;
      std::size_t at = 1;
      int largest = 128;
      for (int i = 0; i < t[0]; ++i) {
        if (at + 8 > t.size()) {
          throw DiskFormatError("an SDF track's sectors run past its end");
        }
        const std::uint8_t id_status = t[at], data_status = t[at + 1];
        TrackSector sec;
        sec.c = t[at + 2];
        sec.h = t[at + 3];
        sec.r = t[at + 4];
        sec.n = t[at + 5];
        at += 8;
        const auto bytes = static_cast<std::size_t>(sec.size_bytes());
        largest = std::max(largest, sec.size_bytes());
        sec.id_crc_error = (id_status & kSdfCrcError) != 0;
        if (!sec.id_crc_error && (data_status & kSdfNotFound) == 0) {
          if (at + bytes > t.size()) {
            throw DiskFormatError("an SDF sector's data runs past its track");
          }
          sec.data.assign(t.begin() + static_cast<std::ptrdiff_t>(at), t.begin() + static_cast<std::ptrdiff_t>(at + bytes));
          sec.deleted = (data_status & kSdfDeleted) != 0;
          sec.data_crc_error = (data_status & kSdfCrcError) != 0;
        } else if (!sec.id_crc_error) {
          sec.no_data = true;
        }
        at += bytes;  // the record always holds the data's room
        track.push_back(std::move(sec));
      }
      disk.set_track(c, h, mfm_format::build_standard_track(track, fitting_gap3(static_cast<int>(track.size()), largest)));
    }
  }
  return disk;
}

FluxDisk flux_from_sbt(std::span<const std::uint8_t> file) {
  constexpr std::size_t kSector = 512, kSectors = 10, kTracks = 80, kDirTracks = 4, kHeader = 9;
  constexpr std::size_t kMaxFile = (kTracks * 2 - kDirTracks) * kSectors * (kSector - 2) - kHeader;
  if (file.empty() || file.size() > kMaxFile) {
    throw DiskFormatError("an SBT file must fit on an MGT disk (at most 795,591 bytes)");
  }
  std::vector<std::uint8_t> mgt(kTracks * 2 * kSectors * kSector, 0);
  // .mgt order: each cylinder's side 0, then its side 1
  const auto at = [&](std::size_t cyl, std::size_t head, std::size_t sector) {
    return ((cyl * 2 + head) * kSectors + sector - 1) * kSector;
  };
  // the file's sectors in turn from track 4 sector 1, on to side 1 after track 79
  const std::size_t size = file.size();
  const std::size_t sectors = (size + kHeader + kSector - 3) / (kSector - 2);
  struct Place {
    std::size_t cyl, head, sector;
  };
  std::vector<Place> places;
  for (std::size_t cyl = kDirTracks, head = 0, sector = 1; places.size() < sectors;) {
    places.push_back({cyl, head, sector});
    if (++sector > kSectors) {
      sector = 1;
      if (++cyl == kTracks) {
        cyl = 0;
        ++head;
      }
    }
  }
  // each: 510 bytes of the file (the first starts with its 9-byte header), then the next sector's
  // track (bit 7 the side) and number; the last links to 0, 0
  std::size_t done = 0;
  for (std::size_t n = 0; n < sectors; ++n) {
    auto* p = mgt.data() + at(places[n].cyl, places[n].head, places[n].sector);
    std::size_t room = kSector - 2, offset = 0;
    if (n == 0) {
      const std::uint8_t header[kHeader] = {19,  // CODE
                                            static_cast<std::uint8_t>(size), static_cast<std::uint8_t>((size >> 8) & 0x3F),
                                            0x00, 0x80,                             // at offset &8000
                                            0xFF, 0xFF,
                                            static_cast<std::uint8_t>(size >> 14),  // whole pages
                                            0x01};                                  // from page 1
      std::copy(std::begin(header), std::end(header), p);
      offset = kHeader;
      room -= kHeader;
    }
    const auto take = std::min(room, size - done);
    std::copy(file.begin() + static_cast<std::ptrdiff_t>(done), file.begin() + static_cast<std::ptrdiff_t>(done + take), p + offset);
    done += take;
    if (n + 1 < sectors) {
      p[kSector - 2] = static_cast<std::uint8_t>(places[n + 1].cyl | (places[n + 1].head != 0 ? 0x80 : 0));
      p[kSector - 1] = static_cast<std::uint8_t>(places[n + 1].sector);
    }
  }
  // the directory's first entry (track 0 sector 1)
  auto* e = mgt.data() + at(0, 0, 1);
  e[0] = 19;
  const char name[] = "autoExec  ";
  std::copy(name, name + 10, e + 1);
  e[11] = static_cast<std::uint8_t>(sectors >> 8);  // sectors used, MSB first
  e[12] = static_cast<std::uint8_t>(sectors);
  e[13] = kDirTracks;
  e[14] = 1;
  for (std::size_t n = 0; n < sectors; ++n) {  // the sector address map, from track 4 sector 1
    e[15 + n / 8] = static_cast<std::uint8_t>(e[15 + n / 8] | (1u << (n % 8)));
  }
  e[236] = 0x01;  // page, offset, pages and length mod 16K, as the file's header
  e[237] = 0x00;
  e[238] = 0x80;
  e[239] = static_cast<std::uint8_t>(size >> 14);
  e[240] = static_cast<std::uint8_t>(size);
  e[241] = static_cast<std::uint8_t>((size >> 8) & 0x3F);
  e[242] = 2;  // auto-run: normal paging, at the load address
  e[243] = 0x00;
  e[244] = 0x80;
  return flux_from_mgt(mgt);
}

namespace {

bool sbt_name(std::string_view name) {
  if (name.size() < 4 || name[name.size() - 4] != '.') {
    return false;
  }
  const auto lower = [&](std::size_t from_end) { return static_cast<char>(name[name.size() - from_end] | 0x20); };
  return lower(3) == 's' && lower(2) == 'b' && lower(1) == 't';
}

} // namespace

bool is_sam_disk(std::span<const std::uint8_t> d, std::string_view name) {
  return sbt_name(name) || is_sad(d) || is_sdf_size(d) || (is_mgt_size(d) && !is_known_disk_image(d));
}

FluxDisk load_sam_disk(std::span<const std::uint8_t> d, std::string_view name) {
  if (sbt_name(name)) {
    return flux_from_sbt(d);  // a bootable file, put on a disk
  }
  if (is_sad(d)) {
    return flux_from_sad(d);
  }
  if (is_sdf_size(d)) {
    return flux_from_sdf(d);
  }
  if (is_mgt_size(d) && !is_known_disk_image(d)) {
    return flux_from_mgt(d);  // .mgt, and TOSEC's SAM .dsk: an MGT dump
  }
  const auto mgt = DiskGeometry::mgt();
  return load_disk_image(d, &mgt);
}

} // namespace vitrine::devices
