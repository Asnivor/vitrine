// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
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

// A name as the drive has it: letters are the unshifted ones, shown as capitals, unless `exact`, when small letters are
// the shifted ones as petscii() gives them.
std::vector<std::uint8_t> to_petscii(std::string_view name, bool exact) {
  std::vector<std::uint8_t> out;
  for (std::size_t i = 0; i < name.size() && out.size() < 16; ++i) {
    const auto c = static_cast<std::uint8_t>(name[i]);
    const auto rest = name.substr(i);
    const auto hex = [](char x) { return x >= '0' && x <= '9' ? x - '0' : x >= 'A' && x <= 'F' ? x - 'A' + 10 : -1; };
    if (rest.size() >= 4 && c == '{' && rest[3] == '}' && hex(rest[1]) >= 0 && hex(rest[2]) >= 0) {
      out.push_back(static_cast<std::uint8_t>(hex(rest[1]) * 16 + hex(rest[2])));
      i += 3;
    } else if (rest.starts_with("\xC2\xA3")) {
      out.push_back(0x5C);
      ++i;
    } else if (rest.starts_with("\xE2\x86\x91") || rest.starts_with("\xE2\x86\x90")) {
      out.push_back(rest[2] == '\x91' ? 0x5E : 0x5F);
      i += 2;
    } else if (c >= 'a' && c <= 'z') {
      out.push_back(static_cast<std::uint8_t>(exact ? c - 'a' + 0xC1 : c - 32));
    } else if (c >= 0x80 && c < 0xC0) {
      continue; // the rest of a letter the machine doesn't have
    } else {
      out.push_back(c >= 0x20 && c <= 0x5D && c != ',' && c != ':' && c != '"' && c != '*' && c != '?' ? c : '-');
    }
  }
  if (out.empty()) {
    throw std::runtime_error("a file needs a name");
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

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    auto wanted = file.name;
    std::uint8_t type = file.kind == "SEQ" ? 1 : file.kind == "USR" ? 3 : 2;
    if (file.kind == "REL") {
      throw std::runtime_error("a relative file can't be added");
    }
    if (file.kind.empty()) {
      const auto [stem, extension] = split_name(wanted);
      const auto e = upper(extension);
      if (e == "PRG" || e == "SEQ" || e == "USR") {
        type = e == "SEQ" ? 1 : e == "USR" ? 3 : 2;
        wanted = stem;
      }
    }
    const auto name = to_petscii(wanted, !file.kind.empty());
    require_new(name);
    auto maps = load_maps();
    std::vector<std::pair<int, int>> chain;
    const auto blocks = std::max<std::size_t>(1, (file.bytes.size() + 253) / 254);
    while (chain.size() < blocks) {
      chain.push_back(chain.empty() ? take_first(maps) : take_next(maps, chain.back()));
    }
    for (std::size_t i = 0; i < blocks; ++i) {
      std::array<std::uint8_t, kSector> x{};
      const auto from = i * 254;
      const auto count = std::min<std::size_t>(254, file.bytes.size() - from);
      const bool last = i + 1 == blocks;
      x[0] = static_cast<std::uint8_t>(last ? 0 : chain[i + 1].first);
      x[1] = static_cast<std::uint8_t>(last ? count + 1 : static_cast<std::size_t>(chain[i + 1].second));
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(from), count, x.begin() + 2);
      put(disk, chain[i], 0, x);
    }
    const auto slot = free_slot(disk, maps);
    std::array<std::uint8_t, 30> e{};
    e[0] = 0x80 | type;
    e[1] = static_cast<std::uint8_t>(chain[0].first);
    e[2] = static_cast<std::uint8_t>(chain[0].second);
    std::fill_n(e.begin() + 3, 16, std::uint8_t{0xA0});
    std::ranges::copy(name, e.begin() + 3);
    e[28] = static_cast<std::uint8_t>(blocks & 0xFF);
    e[29] = static_cast<std::uint8_t>(blocks >> 8);
    put(disk, slot.first, slot.second + 2, e);
    save_maps(disk, maps);
    return petscii(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto [at, offset] = find_slot(file);
    const auto e = source_->bytes(static_cast<std::uint64_t>(index(at.first, at.second)) * kSector + offset, 32);
    auto maps = load_maps();
    const auto free = [&](int track, int s) {
      if (auto it = maps.find(track); it != maps.end() && s < static_cast<int>(it->second.size())) {
        it->second[static_cast<std::size_t>(s)] = true;
      }
    };
    if (file.kind == "CBM") {
      auto first = index(e[3], e[4]);
      for (int t = e[3], s = e[4]; first >= 0 && first < index(e[3], e[4]) + static_cast<std::int64_t>(file.more);
           ++first) {
        free(t, s);
        if (index(t, ++s) < 0) {
          ++t;
          s = 0;
        }
      }
    } else {
      for (const std::size_t start : {3, 21}) { // the file; a relative one's side sectors
        if (start == 21 && file.kind != "REL") {
          break;
        }
        std::set<std::int64_t> seen;
        for (int t = e[start], s = e[start + 1]; t != 0 && index(t, s) >= 0 && seen.insert(index(t, s)).second;) {
          free(t, s);
          const auto x = sector(t, s);
          t = x ? (*x)[0] : 0;
          s = x ? (*x)[1] : 0;
        }
      }
    }
    put(disk, at, offset + 2, std::array<std::uint8_t, 1>{0});
    save_maps(disk, maps);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view name) const override {
    const auto wanted = to_petscii(name, false);
    if (petscii(wanted) == file.name) {
      return file.name;
    }
    require_new(wanted);
    const auto [at, offset] = find_slot(file);
    std::array<std::uint8_t, 16> padded{};
    padded.fill(0xA0);
    std::ranges::copy(wanted, padded.begin());
    put(disk, at, offset + 5, padded);
    return petscii(wanted);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  // As the drive's own VALIDATE, but nothing is thrown away that can be read.
  void check(Faults& faults) const override {
    BlockUse use(drive_.sectors, "sector");
    reserve_own(use);
    for (const bool closed : {true, false}) { // one that was never closed gets what the others leave
      walk_slots([&](Place at, std::size_t offset, std::span<const std::uint8_t> e) {
        if (e[2] != 0 && ((e[2] & 0x80) != 0) == closed) {
          check_file(faults, use, at, offset, e);
        }
        return true;
      });
    }
    use.note_shared(faults, true);
    if (!faults.mended()) {
      check_map(faults, use);
    }
  }

private:
  using Place = std::pair<int, int>;             // a track and a sector
  using Maps = std::map<int, std::vector<bool>>; // by track: which sectors are free; the directory's own among them
  struct Entry {
    Place map;            // the sector it is in
    std::size_t count_at; // the byte with how many are free
    Place bits;
    std::size_t bits_at;
  };

  // Where a track's part of the map of free sectors is.
  [[nodiscard]] std::optional<Entry> map_of(int track) const {
    const auto n = static_cast<std::size_t>(track - 1);
    if (drive_.name == "1581") {
      const Place at{40, track <= 40 ? 1 : 2};
      return Entry{at, 16 + n % 40 * 6, at, 17 + n % 40 * 6};
    }
    if (drive_.tracks == 77) {
      const Place at{38, static_cast<int>(n / 50) * 3};
      return Entry{at, 6 + n % 50 * 5, at, 7 + n % 50 * 5};
    }
    if (track <= 35) {
      return Entry{{18, 0}, 4 * n + 4, {18, 0}, 4 * n + 5};
    }
    if (drive_.sides == 2) {
      return Entry{{18, 0}, 0xDD + n - 35, {53, 0}, 3 * (n - 35)};
    }
    return std::nullopt; // the 1541's DOS knows nothing of tracks 36 on
  }
  [[nodiscard]] int sectors_on(int track) const {
    int n = 0;
    while (index(track, n) >= 0) {
      ++n;
    }
    return n;
  }
  [[nodiscard]] Maps load_maps() const {
    Maps maps;
    for (int t = 1; t <= drive_.tracks * drive_.sides; ++t) {
      if (const auto m = map_of(t)) {
        const auto x = sector(m->bits.first, m->bits.second);
        auto& free = maps[t];
        for (int s = 0; s < sectors_on(t); ++s) {
          const auto n = static_cast<std::size_t>(s);
          free.push_back(x && ((*x)[m->bits_at + n / 8] >> (n % 8) & 1) != 0);
        }
      }
    }
    return maps;
  }
  void save_maps(EditSource& disk, const Maps& maps) const {
    for (const auto& [t, free] : maps) {
      const auto m = *map_of(t);
      std::vector<std::uint8_t> bits((free.size() + 7) / 8);
      for (std::size_t s = 0; s < free.size(); ++s) {
        bits[s / 8] = static_cast<std::uint8_t>(bits[s / 8] | (free[s] ? 1 << (s % 8) : 0));
      }
      put(disk, m.bits, m.bits_at, bits);
      put(disk, m.map, m.count_at, std::array{static_cast<std::uint8_t>(std::ranges::count(free, true))});
    }
  }
  [[nodiscard]] bool reserved(int track) const {
    return track == drive_.directory_track || (drive_.tracks == 77 && track == 38) ||
           (drive_.sides == 2 && track == drive_.directory_track + drive_.tracks && drive_.tracks == 35);
  }
  [[nodiscard]] int interleave() const { return drive_.name == "1581" ? 1 : drive_.name == "1571" ? 6 : 10; }
  // As the drive does it: near the directory first, and outwards from there.
  Place take_first(Maps& maps) const {
    std::vector<int> order;
    for (const auto& [t, free] : maps) {
      if (!reserved(t)) {
        order.push_back(t);
      }
    }
    std::ranges::stable_sort(order, {}, [&](int t) {
      const int side = (t - 1) / drive_.tracks, on_side = (t - 1) % drive_.tracks + 1;
      return side * 1000 + std::abs(on_side - drive_.directory_track);
    });
    for (const int t : order) {
      if (const auto s = std::ranges::find(maps[t], true); s != maps[t].end()) {
        *s = false;
        return {t, static_cast<int>(s - maps[t].begin())};
      }
    }
    throw std::runtime_error("there isn't enough room on the disk");
  }
  Place take_next(Maps& maps, Place from) const {
    auto& free = maps[from.first];
    for (std::size_t i = 0; i < free.size(); ++i) {
      const auto s = (static_cast<std::size_t>(from.second + interleave()) + i) % free.size();
      if (free[s]) {
        free[s] = false;
        return {from.first, static_cast<int>(s)};
      }
    }
    return take_first(maps);
  }

  // ---- checking ----

  void reserve_own(BlockUse& use) const {
    const auto reserve = [&](int track, int s) {
      if (const auto at = index(track, s); at >= 0) {
        use.reserve(static_cast<std::uint64_t>(at));
      }
    };
    reserve(drive_.directory_track, 0);
    for (int t = 1; t <= drive_.tracks * drive_.sides; ++t) {
      if (const auto m = map_of(t)) {
        reserve(m->map.first, m->map.second);
        reserve(m->bits.first, m->bits.second);
      }
    }
    if (drive_.name == "1571") { // the DOS keeps the whole track to itself
      for (int s = 0; s < sectors_on(53); ++s) {
        reserve(53, s);
      }
    }
    Place last{};
    walk_slots([&](Place at, std::size_t, std::span<const std::uint8_t>) {
      if (at != last) {
        reserve(at.first, at.second);
        last = at;
      }
      return true;
    });
    const auto header = sector(drive_.directory_track, 0);
    constexpr std::string_view kGeos = "GEOS format";
    if (header && std::equal(kGeos.begin(), kGeos.end(), header->begin() + 0xAD)) { // its icons that are off the disk
      reserve((*header)[0xAB], (*header)[0xAC]);
    }
  }

  struct Chain {
    std::vector<Place> sectors;
    std::string problem; // why it stops, if that isn't its end
  };
  [[nodiscard]] Chain follow(Place at) const {
    Chain out;
    std::set<Place> seen;
    while (at.first != 0) {
      const auto n = index(at.first, at.second);
      if (n < 0) {
        out.problem = "its chain of sectors leads off the disk";
        break;
      }
      if (!seen.insert(at).second) {
        out.problem = "its chain of sectors loops";
        break;
      }
      out.sectors.push_back(at);
      const auto link = source_->bytes(static_cast<std::uint64_t>(n) * kSector, 2);
      at = {link[0], link[1]};
    }
    return out;
  }

  void check_file(Faults& faults, BlockUse& use, Place slot, std::size_t offset,
                  std::span<const std::uint8_t> e) const {
    const auto path = petscii(e.subspan(5, 16));
    const int type = e[2] & 0x0F;
    const Place start{e[3], e[4]};
    const auto forget = [&] { put(faults.disk(), slot, offset + 2, std::array<std::uint8_t, 1>{0}); };
    const auto claim = [&](Place at) {
      return use.claim(static_cast<std::uint64_t>(index(at.first, at.second)), path);
    };
    if (type == 0 && index(start.first, start.second) < 0) {
      return; // a line drawn in the directory, not a file
    }
    if (index(start.first, start.second) < 0) {
      if (faults.add(path, "it starts outside the disk", "it is deleted, as there is nothing of it")) {
        forget();
      }
      return;
    }
    if (use.is_own(static_cast<std::uint64_t>(index(start.first, start.second)))) {
      (void)faults.add_minor(path, "it has nothing of its own: it was put in the directory for show", {});
      return;
    }
    if (type == 5) { // a 1581 partition: sectors in a row
      const auto first = static_cast<std::uint64_t>(index(start.first, start.second));
      for (std::uint64_t n = 0; n < le16(e, 30); ++n) {
        (void)use.claim(first + n, path);
      }
      return;
    }
    const auto chain = follow(start);
    if ((e[2] & 0x80) == 0) {
      const bool good = chain.problem.empty() && std::ranges::none_of(chain.sectors, [&](Place at) {
                          return use.taken(static_cast<std::uint64_t>(index(at.first, at.second)));
                        });
      if (faults.add(path, "it was never closed: the drive stopped while it was being saved",
                     good ? "it is closed, as all of it can be read" : "it is deleted, as VALIDATE does")) {
        good ? put(faults.disk(), slot, offset + 2, std::array{static_cast<std::uint8_t>(e[2] | 0x80)}) : forget();
      }
      if (!good) {
        return;
      }
    }
    std::ranges::for_each(chain.sectors, claim);
    if (!chain.problem.empty() && faults.add(path, chain.problem, "it ends there")) {
      put(faults.disk(), chain.sectors.back(), 0, std::array<std::uint8_t, 2>{0, 0xFF});
    }
    if (type == 4) { // a relative file's list of its sectors
      std::ranges::for_each(follow({e[21], e[22]}).sectors, claim);
    } else if (e[24] != 0) { // GEOS's: a sector about the file, and one with the starts of its parts
      if (index(e[21], e[22]) >= 0 && e[21] != 0) {
        claim({e[21], e[22]});
      }
      const auto parts = e[23] == 1 ? sector(start.first, start.second) : std::nullopt;
      for (std::size_t i = 2; parts && i + 1 < kSector; i += 2) {
        if ((*parts)[i] != 0) {
          std::ranges::for_each(follow({(*parts)[i], (*parts)[i + 1]}).sectors, claim);
        }
      }
    }
  }

  void check_map(Faults& faults, const BlockUse& use) const {
    const auto old = load_maps();
    std::vector<bool> free(static_cast<std::size_t>(drive_.sectors));
    bool counts = true;
    std::uint64_t last = 0; // the DOS knows nothing of what is after its map
    for (const auto& [t, map] : old) {
      const auto first = static_cast<std::size_t>(index(t, 0));
      std::copy(map.begin(), map.end(), free.begin() + static_cast<std::ptrdiff_t>(first)); // vector<bool>: not std::ranges
      last = first + map.size();
      const auto m = *map_of(t);
      const auto x = sector(m.map.first, m.map.second);
      counts = counts && x && (*x)[m.count_at] == std::ranges::count(map, true);
    }
    const auto is_free = [&](std::uint64_t n) { return free[static_cast<std::size_t>(n)]; };
    bool write = use.compare_map(faults, 0, last, is_free);
    if (!counts) {
      write =
          faults.add({}, "its counts of free sectors don't go with its map of them", "they are counted again") || write;
    }
    if (!write) {
      return;
    }
    auto fresh = old;
    for (auto& [t, map] : fresh) {
      for (std::size_t s = 0; s < map.size(); ++s) {
        map[s] = !use.taken(static_cast<std::uint64_t>(index(t, static_cast<int>(s))));
      }
    }
    save_maps(faults.disk(), fresh);
  }

  void put(EditSource& disk, Place at, std::size_t offset, std::span<const std::uint8_t> bytes) const {
    const auto n = index(at.first, at.second);
    if (n < 0) {
      throw std::runtime_error("the disk's directory leads off it");
    }
    disk.write(*source_, static_cast<std::uint64_t>(n) * kSector + offset, bytes);
  }
  template <typename F>
  void walk_slots(F&& each) const {
    Place at{drive_.directory_track, drive_.first_entry_sector};
    std::set<std::int64_t> seen;
    while (at.first != 0 && seen.insert(index(at.first, at.second)).second) {
      const auto x = sector(at.first, at.second);
      if (!x) {
        return;
      }
      for (std::size_t i = 0; i < 8; ++i) {
        if (!each(at, i * 32, std::span(*x).subspan(i * 32, 32))) {
          return;
        }
      }
      at = {(*x)[0], (*x)[1]};
    }
  }
  [[nodiscard]] std::pair<Place, std::size_t> find_slot(const FileEntry& file) const {
    std::optional<std::pair<Place, std::size_t>> found;
    walk_slots([&](Place at, std::size_t offset, std::span<const std::uint8_t> e) {
      if (e[2] != 0 && petscii(e.subspan(5, 16)) == file.name &&
          (static_cast<std::uint64_t>(e[3]) << 8 | e[4]) == file.where) {
        found = {at, offset};
      }
      return !found;
    });
    if (!found) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    return *found;
  }
  void require_new(std::span<const std::uint8_t> name) const {
    const auto shown = petscii(name);
    walk_slots([&](Place, std::size_t, std::span<const std::uint8_t> e) {
      if (e[2] != 0 && petscii(e.subspan(5, 16)) == shown) {
        throw std::runtime_error("there is a file called \"" + shown + "\" on it already");
      }
      return true;
    });
  }
  // A place in the directory, which grows by a sector if it is full.
  std::pair<Place, std::size_t> free_slot(EditSource& disk, Maps& maps) const {
    std::optional<std::pair<Place, std::size_t>> found;
    Place last{};
    walk_slots([&](Place at, std::size_t offset, std::span<const std::uint8_t> e) {
      last = at;
      if (e[2] == 0) {
        found = {at, offset};
      }
      return !found;
    });
    if (found) {
      return *found;
    }
    auto& free = maps[drive_.directory_track];
    const int step = drive_.name == "1581" ? 1 : 3;
    for (std::size_t i = 0; i < free.size(); ++i) {
      const auto s = (static_cast<std::size_t>(last.second + step) + i) % free.size();
      if (free[s]) {
        free[s] = false;
        const Place fresh{drive_.directory_track, static_cast<int>(s)};
        std::array<std::uint8_t, kSector> x{};
        x[1] = 0xFF;
        put(disk, fresh, 0, x);
        put(disk, last, 0, std::array{static_cast<std::uint8_t>(fresh.first), static_cast<std::uint8_t>(fresh.second)});
        return {fresh, 0};
      }
    }
    throw std::runtime_error("the disk's directory is full");
  }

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
