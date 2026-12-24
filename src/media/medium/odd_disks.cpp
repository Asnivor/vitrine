// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/odd_disks.h"

#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/ccvf/ccvf.h"
#include "devices/storage/floppy/formats/cgd/cgd.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/dti/dti.h"
#include "devices/storage/floppy/formats/larken/larken.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/formats/vtech/vtech_disk.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "media/contents/parts.h"
#include "media/filesystems/tape/tape_list.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

constexpr const char* kDamaged = "some of its sectors can't be read; they are shown as zeros";

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string out(dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1));
  for (auto& c : out) {
    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
  }
  return out;
}

// ---- sectors with nothing before them: the name and the size say how they lie

struct Plain {
  std::string_view format, extension;
  std::size_t size;
  FluxLayout layout;
};
constexpr auto kPlain = std::to_array<Plain>({
    {"microbeedisk", "ss80", 409600, {80, 1, 10, 512, 1}},
    {"microbeedisk", "ds40", 409600, {40, 2, 10, 512, 1}},
    {"microbeedisk", "ds80", 819200, {80, 2, 10, 512, 1}},
    {"hectordisk", "he2", 204800, {40, 1, 10, 512, 0}},
    {"hectordisk", "he7", 737280, {80, 2, 9, 512, 0}},
    {"hectordisk", "he8", 819200, {80, 2, 10, 512, 0}},
    {"hectordisk", "hmd", 645120, {70, 2, 9, 512, 1}},
    {"hectordisk", "hmd", 737280, {80, 2, 9, 512, 1}},
    {"mtxdisk", "", 163840, {40, 1, 16, 256, 1}},
    {"mtxdisk", "", 327680, {40, 2, 16, 256, 1}},
    {"mtxdisk", "", 655360, {80, 2, 16, 256, 1}},
    {"x12d", "", 327680, {40, 2, 16, 256, 1}},
    {"juk", "", 819200, {80, 2, 10, 512, 1}},
    {"iqd", "", 256256, {77, 1, 26, 128, 1}},
    {"odi", "", 819200, {80, 2, 5, 1024, 1}},
    {"odi", "", 829440, {81, 2, 5, 1024, 1}},
    {"odi", "", 839680, {82, 2, 5, 1024, 1}},
    {"odi", "", 849920, {83, 2, 5, 1024, 1}},
    {"thomsonqd", "", 51200, {25, 1, 16, 128, 1}},
});

OddDisk plain(std::string_view format, View data, std::string_view name) {
  OddDisk disk;
  disk.sectors = std::make_shared<MemorySource>(Bytes(data.begin(), data.end()));
  const auto extension = extension_of(name);
  for (const auto& p : kPlain) {
    if (p.format == format && p.size == data.size() && (p.extension.empty() || p.extension == extension)) {
      disk.layout = p.layout;
    }
  }
  if (!disk.layout) {
    disk.problem = "its size isn't one that the machine's disks have";
  }
  return disk;
}

// ---- disks read back from their tracks

OddDisk from_flux(const devices::FluxDisk& flux) {
  auto image = flat_image(flux);
  if (image.source == nullptr) {
    throw std::runtime_error("no sector on it can be read");
  }
  OddDisk disk;
  disk.sectors = image.source;
  disk.layout = image.layout;
  return disk;
}

// A stream has one track, whatever its number in the set it belongs to.
OddDisk one_track(std::shared_ptr<const devices::MfmTrack> track) {
  if (track == nullptr) {
    throw std::runtime_error("this flux stream is damaged");
  }
  devices::FluxDisk flux;
  flux.set_track(0, 0, std::move(track));
  auto disk = from_flux(flux);
  disk.facts.push_back({"holds", "one track of a disk, whose other tracks are in files beside it"});
  return disk;
}

// A Macintosh's 400K or 800K: the outer tracks hold more sectors than the inner ones. A SuperDrive's 720K or 1.44 MB has
// a PC's sectors.
OddDisk macintosh(View data) {
  auto image = devices::load_mac_disk(data, true);
  if (image.disk.kind() != devices::SonyDisk::Kind::kGcr) {
    image.format = devices::MacDiskFormat::kRaw;
    auto written = devices::write_mac_disk(image);
    if (written.extension != "dsk") {
      throw std::runtime_error("some of its sectors can't be read");
    }
    OddDisk disk;
    disk.sectors = std::make_shared<MemorySource>(std::move(written.bytes));
    return disk;
  }
  Bytes bytes;
  std::vector<Range> bad;
  bool second_side = false;
  for (int cylinder = 0; cylinder < devices::SonyDisk::kCylinders && !second_side; ++cylinder) {
    second_side = std::ranges::any_of(devices::read_mac_track(image.disk, cylinder, 1),
                                      [](const auto& s) { return s.has_value(); });
  }
  bool any = false;
  for (int cylinder = 0; cylinder < devices::SonyDisk::kCylinders; ++cylinder) {
    for (int side = 0; side < (second_side ? 2 : 1); ++side) {
      for (const auto& sector : devices::read_mac_track(image.disk, cylinder, side)) {
        if (sector) {
          bytes.insert(bytes.end(), sector->begin() + devices::kMacTagBytes, sector->end());
          any = true;
        } else {
          bad.push_back({bytes.size(), devices::kMacDataBytes});
          bytes.resize(bytes.size() + devices::kMacDataBytes);
        }
      }
    }
  }
  if (!any) {
    throw std::runtime_error("no sector on it can be read");
  }
  OddDisk disk;
  if (!bad.empty()) {
    disk.problem = kDamaged;
  }
  disk.sectors = std::make_shared<MemorySource>(std::move(bytes), std::move(bad));
  return disk;
}

OddDisk vtech(View data) {
  constexpr std::size_t kSize = devices::kVtechSectorBytes;
  constexpr std::size_t kCount = std::size_t{devices::kVtechTracks} * devices::kVtechSectors;
  Bytes bytes(kCount * kSize);
  std::vector<bool> there(kCount);
  for (const auto& s : devices::read_vtech_disk(data)) {
    const auto n = static_cast<std::size_t>(s.track) * devices::kVtechSectors + static_cast<std::size_t>(s.sector);
    std::ranges::copy(s.data, bytes.begin() + static_cast<std::ptrdiff_t>(n * kSize));
    there[n] = true;
  }
  std::vector<Range> bad;
  for (std::size_t n = 0; n < kCount; ++n) {
    if (!there[n]) {
      bad.push_back({n * kSize, kSize});
    }
  }
  if (bad.size() == kCount) {
    throw std::runtime_error("no sector on it can be read");
  }
  OddDisk disk;
  if (!bad.empty()) {
    disk.problem = kDamaged;
  }
  disk.sectors = std::make_shared<MemorySource>(std::move(bytes), std::move(bad));
  disk.layout = FluxLayout{devices::kVtechTracks, 1, devices::kVtechSectors, devices::kVtechSectorBytes, 0};
  return disk;
}

// ---- disks whose tracks a DOS uses whole

OddDisk deep_thought(View data) {
  const auto image = devices::read_dti(data);
  OddDisk disk;
  disk.facts.push_back(
      {"tracks", std::format("{} on {}", image.tracks_per_side, image.sides == 1 ? "one side" : "each of two sides")});
  const auto catalogue = devices::dti_catalogue(image);
  if (!catalogue) {
    disk.problem = "it isn't formatted by the Deep Thought's DOS";
    return disk;
  }
  disk.facts.push_back({"free", std::format("{} bytes", catalogue->free_bytes)});
  auto files = std::make_unique<TapeFiles>("Deep Thought DOS");
  for (const auto& f : catalogue->files) {
    FileData contents;
    for (std::size_t i = 0; i < catalogue->track_files.size(); ++i) {
      const int track = static_cast<int>(i) + 2;
      const auto* t = image.find(track % image.tracks_per_side, track / image.tracks_per_side);
      if (catalogue->track_files[i] != f.number || t == nullptr) {
        continue;
      }
      const auto block = devices::dti_block_data(*t);
      const auto count = std::min(block.size(), static_cast<std::size_t>(std::max(catalogue->block_length, 0)));
      contents.bytes.insert(contents.bytes.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(count));
      if (t->flags != 0) {
        contents.problem = "one of its tracks was read with an error";
      }
    }
    if (contents.bytes.size() < f.length) {
      contents.problem = std::format("cut short: {} bytes of {} are there", contents.bytes.size(), f.length);
    }
    contents.bytes.resize(std::min<std::size_t>(contents.bytes.size(), f.length));
    FileEntry entry;
    entry.name = f.name;
    entry.kind = f.address == 0 ? "dictionary" : "bytes " + address(f.address);
    files->add(std::move(entry), std::move(contents));
  }
  disk.files = std::move(files);
  return disk;
}

// A Compucolor II's: the File Control System's files. Without its directory, the sectors.
OddDisk compucolor(View data) {
  constexpr std::size_t kSize = devices::kFcsSectorBytes;
  auto sectors = devices::read_fcs_sectors(devices::read_ccvf(data));
  OddDisk disk;
  if (const auto directory = devices::read_fcs_directory(sectors)) {
    auto files = std::make_unique<TapeFiles>(directory->volume);
    for (const auto& f : directory->files) {
      FileData contents;
      const auto body = View(sectors.bytes).subspan(f.first_block * kSize, std::min(f.bytes, f.blocks * kSize));
      contents.bytes.assign(body.begin(), body.end());
      for (std::size_t block = 0; block < f.blocks; ++block) {
        if (!sectors.good[f.first_block + block]) {
          contents.bad.push_back({block * kSize, kSize});
          contents.problem = "some of its sectors can't be read";
        }
      }
      FileEntry entry;
      entry.name = f.name;
      entry.kind = "loads at " + address(f.load_address);
      files->add(std::move(entry), std::move(contents));
    }
    disk.files = std::move(files);
    return disk;
  }
  std::vector<Range> bad;
  for (std::size_t block = 0; block < devices::kFcsBlocks; ++block) {
    if (!sectors.good[block]) {
      bad.push_back({block * kSize, kSize});
    }
  }
  if (bad.size() == devices::kFcsBlocks) {
    throw std::runtime_error("no sector on it can be read");
  }
  if (!bad.empty()) {
    disk.problem = kDamaged;
  }
  disk.sectors = std::make_shared<MemorySource>(std::move(sectors.bytes), std::move(bad));
  constexpr int kTracks = static_cast<int>(devices::kCcvfTracks) - 1;
  disk.layout =
      FluxLayout{kTracks, 1, static_cast<int>(devices::kFcsSectorsPerTrack), static_cast<int>(kSize), 0};
  return disk;
}

OddDisk larken(View data) {
  constexpr std::size_t kTrack = devices::kLarkenTrackBytes, kHeading = 24, kLengthAt = 14;
  if (!devices::is_larken_image(data)) {
    throw std::runtime_error("a Larken disk has 80 tracks of 1,984 bytes");
  }
  const auto directory = devices::read_larken_directory(data);
  OddDisk disk;
  disk.facts.push_back({"free", std::format("{} tracks", directory.free_tracks)});
  auto files = std::make_unique<TapeFiles>("Larken LDOS");
  for (const auto& f : directory.files) {
    FileData contents;
    for (const int track : f.tracks) {
      const auto t = data.subspan(static_cast<std::size_t>(track) * kTrack, kTrack);
      const auto count = std::min<std::size_t>(le16(t, kLengthAt), kTrack - kHeading);
      const auto body = t.subspan(kHeading, count);
      contents.bytes.insert(contents.bytes.end(), body.begin(), body.end());
    }
    FileEntry entry;
    entry.name = f.name;
    files->add(std::move(entry), std::move(contents));
  }
  disk.files = std::move(files);
  return disk;
}

// ---- the Heathkit's and the IMSAI's: sectors as they lie on the disk, which their CP/Ms number in another order

// The sectors of each track from `reserved` on put into CP/M's order, `apart` sectors from one to the next.
Bytes in_cpm_order(View data, std::size_t sectors, std::size_t sector_size, std::size_t apart, std::size_t reserved) {
  Bytes ordered(data.begin(), data.end());
  const std::size_t track_size = sectors * sector_size;
  for (std::size_t track = reserved; (track + 1) * track_size <= data.size(); ++track) {
    std::vector<bool> taken(sectors);
    std::size_t place = 0;
    for (std::size_t number = 0; number < sectors; ++number) {
      while (taken[place]) {
        place = (place + 1) % sectors;
      }
      taken[place] = true;
      const auto from = data.subspan(track * track_size + place * sector_size, sector_size);
      std::ranges::copy(from, ordered.begin() + static_cast<std::ptrdiff_t>(track * track_size + number * sector_size));
      place = (place + apart) % sectors;
    }
  }
  return ordered;
}

OddDisk heathkit(View data) {
  constexpr std::size_t kSectors = 10;
  constexpr std::size_t kSectorSize = 256;
  constexpr std::size_t kApart = 4;
  constexpr std::size_t kReserved = 3;
  OddDisk disk;
  auto sectors = std::make_shared<MemorySource>(Bytes(data.begin(), data.end()));
  disk.files = open_hdos(sectors);
  constexpr std::size_t kOneSide = std::size_t{40} * 10 * 256;
  if (disk.files == nullptr && data.size() == kOneSide) {
    disk.files = open_cpm_copy(
        std::make_shared<MemorySource>(in_cpm_order(data, kSectors, kSectorSize, kApart, kReserved)),
        kReserved * kSectors * kSectorSize);
  }
  if (disk.files == nullptr) {
    disk.sectors = std::move(sectors);
    disk.problem = "it has no files that Vitrine can read";
  }
  return disk;
}

OddDisk imsai(View data) {
  constexpr std::size_t kSectors = 26;
  constexpr std::size_t kSectorSize = 128;
  constexpr std::size_t kApart = 6;
  constexpr std::size_t kReserved = 2;
  OddDisk disk;
  disk.files = open_cpm_copy(
      std::make_shared<MemorySource>(in_cpm_order(data, kSectors, kSectorSize, kApart, kReserved)),
      kReserved * kSectors * kSectorSize);
  if (disk.files == nullptr) {
    // others have disks of this size too, such as a DVK-2's, and the sectors are looked at for their systems next
    disk.sectors = std::make_shared<MemorySource>(Bytes(data.begin(), data.end()));
  }
  return disk;
}

// ---- the Sharp MZ's Quick Disk: blocks after a sync and a mark, each a file's heading or its bytes, with a CRC

OddDisk quick_disk(View data, std::string_view name) {
  const auto image = devices::read_quick_disk(data, extension_of(name));
  if (!image) {
    throw std::runtime_error("this Quick Disk image is damaged");
  }
  const auto& bits = image->bits;
  OddDisk disk;
  auto files = std::make_unique<TapeFiles>("Sharp MZ Quick Disk");
  std::size_t at = 0;
  std::uint16_t crc = 0;
  const auto next = [&] {
    unsigned value = 0;
    for (unsigned i = 0; i < 8 && at < bits.size(); ++i, ++at) {
      value |= static_cast<unsigned>(bits[at] & 1) << i;
      crc = static_cast<std::uint16_t>(crc >> 1 ^ (((crc ^ bits[at]) & 1) != 0 ? 0xA001 : 0));
    }
    return static_cast<std::uint8_t>(value);
  };
  const auto to_mark = [&] {
    constexpr std::uint32_t kMark = 0xA51616;
    for (std::uint32_t last = 0; at < bits.size();) {
      last = last >> 1 | static_cast<std::uint32_t>(bits[at++] & 1) << 23;
      if (last == kMark) {
        at -= 8; // the mark is in the sum
        crc = 0;
        next();
        return true;
      }
    }
    return false;
  };
  constexpr std::size_t kHeading = 64;
  int blocks = -1;
  std::optional<FileEntry> entry;
  std::size_t size = 0;
  std::string problem;
  while (to_mark()) {
    if (blocks < 0) { // the first says how many there are
      blocks = next();
      continue;
    }
    const auto kind = next();
    std::size_t length = next();
    length |= std::size_t{next()} << 8;
    if (at + (length + 2) * 8 > bits.size()) {
      break;
    }
    Bytes block(length);
    std::ranges::generate(block, next);
    next();
    next();
    const bool good = crc == 0; // the block's own CRC takes it there
    if (kind == 0 && length == kHeading) {
      entry.emplace();
      const auto title = View(block).subspan(1, 17);
      entry->name = tape_text(
          title.first(static_cast<std::size_t>(std::ranges::find(title, std::uint8_t{0x0D}) - title.begin())));
      size = le16(block, 20);
      const auto load = le16(block, 22), start = le16(block, 24);
      entry->kind = block[0] == 1   ? "code " + address(load) + ", entry " + address(start)
                    : block[0] == 2 ? "BASIC"
                    : block[0] == 5 ? "BASIC (MZ-700)"
                                    : std::format("type {}", block[0]);
      problem = good ? "" : "a check on the disk is wrong";
    } else if (entry) {
      if (!good) {
        problem = "a check on the disk is wrong";
      } else if (length < size) {
        problem = std::format("cut short: {} bytes of {} are there", length, size);
      }
      block.resize(std::min(length, size));
      files->add(std::move(*entry), {std::move(block), {}, std::move(problem)});
      entry.reset();
    }
  }
  if (files->empty()) {
    disk.problem = blocks < 0    ? "it isn't formatted"
                   : blocks == 0 ? "it is empty"
                                 : "it has no files that Vitrine can read";
    return disk;
  }
  disk.files = std::move(files);
  return disk;
}

} // namespace

bool is_odd_disk(std::string_view format) {
  static constexpr std::array<std::string_view, 13> kOthers = {"fsd",         "moof",     "cgd",       "vtechdsk",
                                                               "sorcererdsk", "dti",      "lark",      "hxcstream",
                                                               "kfstream",    "pc98disk", "quickdisk", "odi",
                                                               "ccvf"};
  static constexpr std::array<std::string_view, 14> kOthers = {"fsd",         "moof",     "cgd",       "vtechdsk",
                                                               "sorcererdsk", "dti",      "lark",      "hxcstream",
                                                               "kfstream",    "pc98disk", "quickdisk", "odi", "h8d",
                                                               "imsaidsk"};
                                                               "a2r"};
  return std::ranges::find(kOthers, format) != kOthers.end() ||
         std::ranges::find(kPlain, format, &Plain::format) != kPlain.end();
}

OddDisk open_odd_disk(std::string_view format, View data, std::string_view name) {
  if (format == "fsd") {
    return from_flux(devices::load_acorn_disc("disk.fsd", data));
  }
  if (format == "moof" || format == "a2r") {
    return macintosh(data);
  }
  if (format == "cgd") {
    return from_flux(devices::flux_from_cgd(data));
  }
  if (format == "vtechdsk") {
    return vtech(data);
  }
  if (format == "sorcererdsk") {
    return from_flux(devices::flux_from_sorcerer_disk(data));
  }
  if (format == "ccvf") {
    return compucolor(data);
  }
  if (format == "dti") {
    return deep_thought(data);
  }
  if (format == "lark") {
    return larken(data);
  }
  if (format == "h8d") {
    return heathkit(data);
  }
  if (format == "imsaidsk") {
    return imsai(data);
  }
  if (format == "hxcstream") {
    return one_track(devices::decode_hxc_stream_track(data));
  }
  if (format == "kfstream") {
    return one_track(devices::decode_kryoflux_track(data));
  }
  if (format == "pc98disk") {
    return from_flux(devices::read_pc98_disk(data, extension_of(name)).disk);
  }
  if (format == "quickdisk") {
    return quick_disk(data, name);
  }
  return plain(format, data, name);
}

} // namespace vitrine::media
