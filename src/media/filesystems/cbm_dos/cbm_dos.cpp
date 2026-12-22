// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>

// Commodore DOS on the 1541's, 1571's, 1581's, 8050's and 8250's disks, from the drives' user's guides: a disk is
// tracks of 256-byte sectors; a file is a chain of sectors, each starting with the track and sector of the next (or 0
// and how much of this one counts); the directory is such a chain.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;

struct Zone {
  int last_track, sectors;
};
struct Drive {
  std::string_view name;
  std::uint64_t sectors; // on the disk
  int tracks;            // on a side
  int sides;
  std::array<Zone, 4> zones; // by track, on a side
  int directory_track;
  int first_entry_sector; // the directory's first sector
  std::size_t name_at;    // the disk's name in the header sector
};
constexpr std::array kDrives = {
    Drive{"1541", 683, 35, 1, {{{17, 21}, {24, 19}, {30, 18}, {42, 17}}}, 18, 1, 0x90},
    Drive{"1541, 40 tracks", 768, 40, 1, {{{17, 21}, {24, 19}, {30, 18}, {42, 17}}}, 18, 1, 0x90},
    Drive{"1541, 42 tracks", 802, 42, 1, {{{17, 21}, {24, 19}, {30, 18}, {42, 17}}}, 18, 1, 0x90},
    Drive{"1571", 1366, 35, 2, {{{17, 21}, {24, 19}, {30, 18}, {35, 17}}}, 18, 1, 0x90},
    Drive{"1581", 3200, 80, 1, {{{80, 40}, {80, 40}, {80, 40}, {80, 40}}}, 40, 3, 0x04},
    Drive{"8050", 2083, 77, 1, {{{39, 29}, {53, 27}, {64, 25}, {77, 23}}}, 39, 1, 0x06},
    Drive{"8250", 4166, 77, 2, {{{39, 29}, {53, 27}, {64, 25}, {77, 23}}}, 39, 1, 0x06},
};

std::string petscii(std::span<const std::uint8_t> text) {
  std::string out;
  for (const std::uint8_t c : text) {
    if (c == 0xA0) {
      break; // the padding
    }
    if (c >= 0xC1 && c <= 0xDA) {
      out += static_cast<char>(c - 0xC1 + 'a');
    } else if (c == 0x5C) {
      out += "\xC2\xA3";
    } else if (c == 0x5E) {
      out += "\xE2\x86\x91";
    } else if (c == 0x5F) {
      out += "\xE2\x86\x90";
    } else if (c >= 0x20 && c <= 0x5D) {
      out += static_cast<char>(c);
    } else {
      constexpr std::string_view kHex = "0123456789ABCDEF";
      out += '{';
      out += kHex[c >> 4];
      out += kHex[c & 15];
      out += '}';
    }
  }
  return out;
}

class CbmDos : public FilingSystem {
public:
  CbmDos(std::shared_ptr<const Source> source, const Drive& drive) : source_(std::move(source)), drive_(drive) {}

  // The directory's start and the header must be what the DOS writes.
  [[nodiscard]] bool plausible() const {
    const auto header = sector(drive_.directory_track, 0);
    if (!header) {
      return false;
    }
    const auto& h = *header;
    const bool version = drive_.name == "1581" ? h[2] == 'D' : drive_.tracks == 77 ? h[2] == 'C' : h[2] == 'A';
    int entries = 0;
    int wrong = 0;
    walk_directory([&](std::span<const std::uint8_t> e) {
      if ((e[2] & 0x0F) > 6 || (e[2] & 0x70) != 0 || (e[3] != 0 && index(e[3], e[4]) < 0)) {
        ++wrong;
      }
      ++entries;
      return entries < 64;
    });
    return entries > 0 ? wrong * 8 <= entries && (version || wrong == 0) : version;
  }

  [[nodiscard]] std::string name() const override { return "Commodore DOS (" + std::string(drive_.name) + ")"; }
  [[nodiscard]] std::string label() const override {
    const auto header = sector(drive_.directory_track, 0);
    return header ? petscii(std::span(*header).subspan(drive_.name_at, 16)) : std::string();
  }

  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t blocks = 0;
    const auto count = [&](int track, int s, std::size_t at) {
      const auto bam = sector(track, s);
      return bam ? std::uint64_t{(*bam)[at]} : 0;
    };
    for (int t = 1; t <= drive_.tracks * drive_.sides; ++t) {
      if (drive_.name == "1581") {
        blocks += t == 40 ? 0 : count(40, t <= 40 ? 1 : 2, static_cast<std::size_t>(16 + (t - 1) % 40 * 6));
      } else if (drive_.tracks == 77) {
        blocks += t == 39 ? 0 : count(38, (t - 1) / 50 * 3, static_cast<std::size_t>(6 + (t - 1) % 50 * 5));
      } else if (t <= 35) {
        blocks += t == 18 ? 0 : count(18, 0, static_cast<std::size_t>(4 * t));
      } else if (drive_.sides == 2) {
        blocks += t == 53 ? 0 : count(18, 0, static_cast<std::size_t>(0xDD + t - 36));
      }
    }
    return blocks * 254;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> files;
    walk_directory([&](std::span<const std::uint8_t> e) {
      if (e[2] == 0) {
        return true; // scratched, or never used
      }
      static constexpr std::array<std::string_view, 7> kKinds = {"DEL", "SEQ", "PRG", "USR", "REL", "CBM", "DIR"};
      FileEntry f;
      f.name = petscii(e.subspan(5, 16));
      f.kind = (e[2] & 0x0F) < kKinds.size() ? kKinds[e[2] & 0x0F] : "?";
      if ((e[2] & 0x40) != 0) {
        f.attributes = "locked";
      }
      if ((e[2] & 0x80) == 0) {
        f.attributes += f.attributes.empty() ? "never closed" : ", never closed";
      }
      f.where = static_cast<std::uint64_t>(e[3]) << 8 | e[4];
      f.more = static_cast<std::uint64_t>(e[30]) | static_cast<std::uint64_t>(e[31]) << 8;
      f.size = f.kind == "CBM" ? f.more * kSector : read(f).bytes.size();
      files.push_back(std::move(f));
      return files.size() < 1000;
    });
    return files;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    int track = static_cast<int>(file.where >> 8), s = static_cast<int>(file.where & 0xFF);
    if (file.kind == "CBM") { // a 1581 partition: sectors in a row
      const auto first = index(track, s);
      if (first < 0) {
        data.problem = "it starts outside the disk";
        return data;
      }
      data.bytes.resize(static_cast<std::size_t>(file.more * kSector));
      if (!source_->read(static_cast<std::uint64_t>(first) * kSector, data.bytes)) {
        data.bad.push_back({0, data.bytes.size()});
      }
      return data;
    }
    std::set<std::int64_t> seen;
    while (track != 0) {
      const auto at = index(track, s);
      if (at < 0) {
        data.problem = "its chain of sectors leads off the disk";
        break;
      }
      if (!seen.insert(at).second) {
        data.problem = "its chain of sectors loops";
        break;
      }
      std::array<std::uint8_t, kSector> x{};
      const bool good = source_->read(static_cast<std::uint64_t>(at) * kSector, x);
      const std::size_t count = x[0] == 0 ? (x[1] >= 1 ? x[1] - 1u : 0u) : 254u;
      if (!good) {
        data.bad.push_back({data.bytes.size(), count});
      }
      data.bytes.insert(data.bytes.end(), x.begin() + 2, x.begin() + 2 + static_cast<std::ptrdiff_t>(count));
      track = x[0];
      s = x[1];
    }
    return data;
  }

private:
  // A sector's place on the disk, or -1.
  [[nodiscard]] std::int64_t index(int track, int s) const {
    if (track < 1 || track > drive_.tracks * drive_.sides || s < 0) {
      return -1;
    }
    std::int64_t at = 0;
    const auto sectors = [&](int t) {
      const int on_side = (t - 1) % drive_.tracks + 1;
      for (const auto& z : drive_.zones) {
        if (on_side <= z.last_track) {
          return z.sectors;
        }
      }
      return 0;
    };
    for (int t = 1; t < track; ++t) {
      at += sectors(t);
    }
    return s < sectors(track) ? at + s : -1;
  }
  [[nodiscard]] std::optional<std::array<std::uint8_t, kSector>> sector(int track, int s) const {
    const auto at = index(track, s);
    std::array<std::uint8_t, kSector> out{};
    if (at < 0 || !source_->read(static_cast<std::uint64_t>(at) * kSector, out)) {
      return std::nullopt;
    }
    return out;
  }
  template <typename F>
  void walk_directory(F&& each) const {
    int track = drive_.directory_track, s = drive_.first_entry_sector;
    std::set<std::int64_t> seen;
    while (track != 0 && seen.insert(index(track, s)).second) {
      const auto x = sector(track, s);
      if (!x) {
        return;
      }
      for (std::size_t i = 0; i < 8; ++i) {
        const auto e = std::span(*x).subspan(i * 32, 32);
        if ((e[2] != 0 || e[3] != 0) && !each(e)) {
          return;
        }
      }
      track = (*x)[0];
      s = (*x)[1];
    }
  }

  std::shared_ptr<const Source> source_;
  const Drive& drive_;
};

} // namespace

std::unique_ptr<FilingSystem> open_cbm_dos(std::shared_ptr<const Source> source) {
  for (const auto& drive : kDrives) {
    // a D64, D71 or D81 may have a byte for each sector's error after them
    if (source->size() != drive.sectors * kSector && source->size() != drive.sectors * (kSector + 1)) {
      continue;
    }
    if (auto dos = std::make_unique<CbmDos>(source, drive); dos->plausible()) {
      return dos;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
