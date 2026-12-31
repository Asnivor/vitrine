// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/convert/disk_convert.h"

#include "devices/storage/harddisk/chd/chd_writer.h"
#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <ostream>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::media {
namespace {

namespace optical = devices::optical;

constexpr std::size_t kPiece = 65536; // of a hard disk, at a time

constexpr auto kHardDiskTargets = std::to_array<Target>({
    {"hdf", "hdf", "plain hard disk", "every sector in its order, for any emulator or a real drive"},
    {"chd", "chd", "CHD", "MAME's compressed hard disk"},
    {"chd-plain", "chd", "CHD, not compressed", "the kind that MAME can write to"},
});
constexpr auto kCdTargets = std::to_array<Target>({
    {"iso", "iso", "ISO", "the first data track's files; no music"},
    {"cue", "cue", "CUE and BIN", "the whole disc: a sheet that lists its tracks, and one file with all of them"},
});

Conversion iso(const optical::CdImage& disc) {
  const auto& first = disc.tracks().front();
  if (first.kind == optical::TrackKind::Audio) {
    throw std::runtime_error("this CD begins with music, so it has no files for an ISO");
  }
  Conversion result;
  result.image.resize(static_cast<std::size_t>(first.end - first.start) * optical::kDataSectorBytes);
  std::array<std::uint8_t, optical::kDataSectorBytes> sector = {};
  int unread = 0;
  for (auto lba = first.start; lba < first.end; ++lba) {
    if (!disc.read_data(lba, sector)) {
      sector.fill(0);
      ++unread;
    }
    std::ranges::copy(sector, result.image.begin() + static_cast<std::ptrdiff_t>(
                                                         static_cast<std::size_t>(lba - first.start) * sector.size()));
  }
  if (unread != 0) {
    result.losses.push_back(std::format("{} sectors that can't be read, which would be zeros", unread));
  }
  const auto rest = disc.tracks().size() - 1;
  const auto music = std::ranges::count(disc.tracks(), optical::TrackKind::Audio, &optical::CdTrack::kind);
  if (rest != 0) {
    result.losses.push_back(static_cast<std::size_t>(music) == rest ? std::format("its {} tracks of music", rest)
                                                                    : std::format("its {} other tracks", rest));
  }
  return result;
}

std::string time(std::int32_t frames) {
  return std::format("{:02}:{:02}:{:02}", frames / 75 / 60, frames / 75 % 60, frames % 75);
}

Conversion cue(const optical::CdImage& disc) {
  Conversion result;
  const auto start = disc.tracks().front().start;
  for (const auto& t : disc.tracks()) {
    result.cue_tracks += std::format("  TRACK {:02} {}\r\n", t.number,
                                     t.kind == optical::TrackKind::Audio   ? "AUDIO"
                                     : t.kind == optical::TrackKind::Mode1 ? "MODE1/2352"
                                                                           : "MODE2/2352");
    if (t.pregap_start < t.start && t.pregap_start >= start) {
      result.cue_tracks += std::format("    INDEX 00 {}\r\n", time(t.pregap_start - start));
    }
    result.cue_tracks += std::format("    INDEX 01 {}\r\n", time(t.start - start));
  }
  result.image.resize(static_cast<std::size_t>(disc.leadout() - start) * optical::kRawSectorBytes);
  int unread = 0;
  for (auto lba = start; lba < disc.leadout(); ++lba) {
    const auto at = static_cast<std::size_t>(lba - start) * optical::kRawSectorBytes;
    unread += disc.read_raw(lba, std::span(result.image).subspan(at).first<optical::kRawSectorBytes>()) ? 0 : 1;
  }
  if (unread != 0) {
    result.losses.push_back(std::format("{} sectors that can't be read, which would be zeros", unread));
  }
  return result;
}

} // namespace

std::span<const Target> hard_disk_targets() { return kHardDiskTargets; }
std::span<const Target> cd_targets() { return kCdTargets; }

Conversion convert_hard_disk(const Medium& medium, std::string_view target) {
  Conversion result;
  // A plain file reads or it doesn't; a CHD can have a piece that no longer decodes.
  const auto size = medium.sectors->size();
  if (medium.format() != nullptr && medium.format()->id == "chd") {
    std::vector<std::uint8_t> piece(kPiece);
    std::size_t unread = 0;
    for (std::uint64_t at = 0; at < size; at += kPiece) {
      unread += medium.sectors->read(
                    at, std::span(piece).first(static_cast<std::size_t>(std::min<std::uint64_t>(kPiece, size - at))))
                    ? 0
                    : 1;
    }
    if (unread != 0) {
      result.losses.push_back(std::format("{} pieces of 64 KB with something in them that can't be read", unread));
    }
  }
  const auto read = [sectors = medium.sectors, known = !result.losses.empty()](std::uint64_t at,
                                                                               std::span<std::uint8_t> out) {
    if (!sectors->read(at, out) && !known) {
      throw std::runtime_error("the disk can't be read to its end");
    }
  };
  if (target == "hdf") {
    result.write = [read, size](std::ostream& out) {
      std::vector<std::uint8_t> piece(kPiece);
      for (std::uint64_t at = 0; at < size && out; at += kPiece) {
        const auto part = std::span(piece).first(static_cast<std::size_t>(std::min<std::uint64_t>(kPiece, size - at)));
        read(at, part);
        out.write(reinterpret_cast<const char*>(part.data()), static_cast<std::streamsize>(part.size()));
      }
    };
  } else if (target == "chd" || target == "chd-plain") {
    result.write = [read, size, compressed = target == "chd"](std::ostream& out) {
      devices::write_chd(out, {size, read}, devices::chd_geometry(size), compressed);
    };
  } else {
    throw std::runtime_error("a hard disk can only be written as a plain one, .hdf, or as a .chd");
  }
  return result;
}

Conversion convert_cd(const Medium& medium, std::string_view target) {
  if (target != "iso" && target != "cue") {
    throw std::runtime_error("a CD can only be written as an ISO or as a cue sheet and its file");
  }
  if (medium.disc != nullptr) {
    return target == "iso" ? iso(*medium.disc) : cue(*medium.disc);
  }
  if (medium.sectors == nullptr) {
    throw std::runtime_error(medium.problem.empty() ? "its sectors can't be read" : medium.problem);
  }
  const auto disc =
      optical::CdImage::from_iso(medium.sectors->bytes(0, static_cast<std::size_t>(medium.sectors->size())));
  return target == "iso" ? iso(disc) : cue(disc);
}

} // namespace vitrine::media
