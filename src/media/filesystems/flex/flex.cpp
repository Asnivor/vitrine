// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// FLEX for the 6800/6809: 256-byte sectors, tracks numbered from zero and sectors from one. Track zero sector three is
// the system record and sector five starts the directory; directory and file sectors link with track/sector pairs.

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <set>
#include <stdexcept>

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;
constexpr std::size_t kLink = 4, kData = kSector - kLink; // the next sector's place and a record's number come first
constexpr std::size_t kInformation = 2 * kSector;         // the system record: 29 the free chain's ends, 33 its length
constexpr std::size_t kFirstEntry = 16, kEntry = 24, kEntries = 10; // of a directory's sector

class Flex : public FilingSystem {
public:
  explicit Flex(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    const auto system = source_->bytes(2 * kSector, kSector);
    const auto last_track = system[38];
    const auto last_sector = system[39];
    sectors_per_track_ = last_sector;
    const std::uint64_t sectors = (std::uint64_t{last_track} + 1) * last_sector;
    max_track_ = last_track;
    max_tracks_ = last_track + 1;
    if (last_track == 0 || last_sector == 0 || source_->size() + kSector < sectors * kSector ||
        !printable(16, 11, system) || !free_or_place(system[29], system[30]) ||
        !free_or_place(system[31], system[32])) {
      return;
    }
    volume_name_ = padded(system, 16, 11, 0);
    free_sectors_ = be16(system, 33);
    if (system[35] > 12 || system[36] > 31 || free_sectors_ > sectors) {
      return;
    }

    std::set<std::uint64_t> seen_directory;
    std::uint64_t track = 0, sector = 5;
    for (unsigned step = 0; step < sectors; ++step) {
      if (track >= last_track + 1 || sector == 0 || sector > sectors_per_track_) {
        return;
      }
      const auto offset = sector_offset(track, sector);
      if (offset >= source_->size() || !seen_directory.insert(offset).second) {
        return;
      }
      const auto directory = source_->bytes(offset, kSector);
      for (std::size_t n = 0; n < 10; ++n) {
        const auto at = 16 + n * 24;
        const auto status = directory[at];
        if (status == 0) {
          good_ = true;
          return;
        }
        if (status == 0xFF) {
          continue;
        }
        if (!printable(at, 8, directory) || !printable(at + 8, 3, directory)) {
          return;
        }
        const auto first_track = directory[at + 13];
        const auto first_sector = directory[at + 14];
        // a file with nothing in it is nowhere
        if (!free_or_place(first_track, first_sector) || !free_or_place(directory[at + 15], directory[at + 16])) {
          return;
        }
        const auto count = be16(directory, at + 17);
        if (count > sectors) {
          return;
        }
      }
      const auto next_track = directory[0];
      const auto next_sector = directory[1];
      if (next_track == 0 && next_sector == 0) {
        good_ = true;
        return;
      }
      track = next_track;
      sector = next_sector;
    }
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "FLEX"; }
  [[nodiscard]] std::string label() const override { return volume_name_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_sectors_ * kSector; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    std::uint64_t track = 0, sector = 5;
    std::set<std::uint64_t> seen_directory;
    for (unsigned step = 0; good_ && step < max_tracks_ * sectors_per_track_; ++step) {
      const auto offset = sector_offset(track, sector);
      if (offset >= source_->size() || !seen_directory.insert(offset).second) {
        break;
      }
      const auto directory = source_->bytes(offset, kSector);
      for (std::size_t n = 0; n < 10; ++n) {
        const auto at = 16 + n * 24;
        const auto status = directory[at];
        if (status == 0) {
          return out;
        }
        if (status == 0xFF) {
          continue;
        }
        FileEntry file;
        file.name = padded(directory, at, 8, 0);
        const auto extension = padded(directory, at + 8, 3, 0);
        if (!extension.empty()) {
          file.name += "." + extension;
        }
        file.where = directory[at + 14] == 0 ? 0 : sector_offset(directory[at + 13], directory[at + 14]);
        file.more = be16(directory, at + 17);
        file.size = file.more * 252;
        const auto attributes = directory[at + 11];
        if ((attributes & 0x80) != 0) {
          file.attributes = "write-protected";
        }
        if ((attributes & 0x40) != 0) {
          file.attributes += file.attributes.empty() ? "delete-protected" : ", delete-protected";
        }
        if ((attributes & 0x10) != 0) {
          file.attributes += file.attributes.empty() ? "hidden" : ", hidden";
        }
        const auto month = directory[at + 21], day = directory[at + 22], year = directory[at + 23];
        if (month != 0 && day != 0 && month <= 12 && day <= 31) {
          file.date = std::format("{}-{:02}-{:02}", (year < 70 ? 2000 : 1900) + year, month, day);
        }
        out.push_back(std::move(file));
      }
      const auto next_track = directory[0];
      const auto next_sector = directory[1];
      if (next_track == 0 && next_sector == 0) {
        break;
      }
      track = next_track;
      sector = next_sector;
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    std::set<std::uint64_t> seen;
    std::uint64_t track = 0, sector = 0;
    sector_offset_to_track_sector(file.where, track, sector);
    std::uint64_t count = 0;
    for (unsigned step = 0; step < file.more + 1 && count < file.more; ++step) {
      if (track > max_track_ || sector == 0 || sector > sectors_per_track_) {
        data.problem = "a file sector is outside the disk";
        break;
      }
      const auto offset = sector_offset(track, sector);
      if (!seen.insert(offset).second) {
        data.problem = "the chain of blocks loops";
        break;
      }
      const auto bytes = source_->bytes(offset, kSector);
      if (bytes.size() != kSector) {
        data.problem = "a file sector is outside the disk";
        break;
      }
      std::array<std::uint8_t, kSector> sector_bytes{};
      if (!source_->read(offset, sector_bytes)) {
        data.bad.push_back({data.bytes.size(), 252});
      }
      data.bytes.insert(data.bytes.end(), sector_bytes.begin() + 4, sector_bytes.begin() + 256);
      ++count;
      const auto next_track = sector_bytes[0], next_sector = sector_bytes[1];
      if (next_track == 0 && next_sector == 0) {
        break;
      }
      track = next_track;
      sector = next_sector;
    }
    if (count < file.more) {
      data.problem = data.problem.empty() ? "its chain is shorter than its length" : data.problem;
    }
    if (count > file.more) {
      data.problem = data.problem.empty() ? "its chain is longer than its length" : data.problem;
    }
    if (data.bytes.size() != file.size && data.problem.empty()) {
      data.problem = "its chain is shorter than its length";
    }
    return data;
  }

  [[nodiscard]] bool can_change() const override { return true; }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto sectors = (max_track_ + 1) * sectors_per_track_;
    BlockUse use(sectors, "sector");
    use.reserve(0, sectors_per_track_); // track zero: the loader, system record and directory

    std::set<std::uint64_t> directory_sectors;
    for (const auto at : entries()) {
      const auto sector = at / kSector;
      if (directory_sectors.insert(sector).second) {
        use.reserve(sector);
      }
    }

    for (const auto& file : list(nullptr)) {
      if (file.more == 0) {
        continue;
      }
      std::uint64_t track = 0, sector = 0;
      sector_offset_to_track_sector(file.where, track, sector);
      std::uint64_t count = 0;
      std::set<std::uint64_t> seen;
      for (unsigned step = 0; step < file.more + 1 && count < file.more; ++step) {
        if (!valid_track_sector(track, sector)) {
          faults.add(file.name, "a file sector is outside the disk");
          break;
        }
        const auto offset = sector_offset(track, sector);
        if (!seen.insert(offset).second) {
          faults.add(file.name, "the chain of blocks loops");
          break;
        }
        const auto bytes = source_->bytes(offset, kSector);
        if (bytes.size() != kSector) {
          faults.add(file.name, "a file sector is outside the disk");
          break;
        }
        (void)use.claim(offset / kSector, file.name);
        ++count;
        track = bytes[0];
        sector = bytes[1];
        if (track == 0 && sector == 0) {
          break;
        }
      }
      if (count < file.more) {
        if (faults.found().empty() ||
            !std::ranges::any_of(faults.found(), [&](const Fault& fault) { return fault.path == file.name; })) {
          faults.add(file.name, "its chain is shorter than its length");
        }
      }
    }

    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    auto system = source_->bytes(kInformation, kSector);
    Link first{system[29], system[30]};
    Link last{system[31], system[32]};
    std::vector<std::uint64_t> free;
    std::set<Link> seen_free;
    bool free_valid = true;
    Link at = first;
    for (unsigned step = 0; at != Link{} && step < sectors; ++step) {
      if (!valid_track_sector(at[0], at[1]) || !seen_free.insert(at).second) {
        free_valid = false;
        if (!valid_track_sector(at[0], at[1])) {
          faults.add({}, "the chain of free sectors leads off the disk", "the free-sector chain is made anew");
        } else {
          faults.add({}, "the chain of free sectors loops", "the free-sector chain is made anew");
        }
        break;
      }
      const auto sector = place(at) / kSector;
      if (use.is_own(sector) || use.taken(sector)) {
        free_valid = false;
        faults.add({}, "the chain of free sectors runs into a file or the disk's own",
                   "the free-sector chain is made anew");
      }
      free.push_back(sector);
      const auto link = source_->bytes(place(at), 2);
      at = {link[0], link[1]};
    }
    if (at != Link{} && free_valid) {
      free_valid = false;
      faults.add({}, "the chain of free sectors is longer than the disk", "the free-sector chain is made anew");
    }

    std::uint64_t own_and_used = 0;
    for (std::uint64_t sector = 0; sector < sectors; ++sector) {
      own_and_used += use.taken(sector) ? 1 : 0;
    }
    const auto expected = sectors - own_and_used;
    const auto found = free.size();
    if (free_valid && found != expected) {
      faults.add({}, std::format("the chain of free sectors and the sectors with no file do not agree"),
                 "the free-sector chain is made anew");
    }
    if (free_sectors_ != found) {
      faults.add({}, std::format("it says it has {} free sectors, but the chain has {}", free_sectors_, found),
                 "the free-sector count is counted again");
    }
    if (last != (free.empty() ? Link{}
                              : Link{static_cast<std::uint8_t>(free.back() / sectors_per_track_),
                                     static_cast<std::uint8_t>(free.back() % sectors_per_track_ + 1)})) {
      faults.add({}, "it remembers the wrong last sector of the free chain", "the free-sector chain is made anew");
    }

    if (faults.mended()) {
      free.clear();
      for (std::uint64_t sector = 0; sector < sectors; ++sector) {
        if (!use.taken(sector)) {
          const auto track = sector / sectors_per_track_;
          if (track != 0) {
            free.push_back(sector);
          }
        }
      }
      for (std::size_t n = 0; n < free.size(); ++n) {
        const auto next_sector = n + 1 < free.size() ? free[n + 1] : ~std::uint64_t{};
        std::array<std::uint8_t, 2> link{};
        if (next_sector != ~std::uint64_t{}) {
          link[0] = static_cast<std::uint8_t>(next_sector / sectors_per_track_);
          link[1] = static_cast<std::uint8_t>(next_sector % sectors_per_track_ + 1);
        }
        faults.disk().write(*source_, free[n] * kSector, link);
      }
      if (free.empty()) {
        std::ranges::fill(system.begin() + 29, system.begin() + 33, std::uint8_t{0});
      } else {
        system[29] = static_cast<std::uint8_t>(free.front() / sectors_per_track_);
        system[30] = static_cast<std::uint8_t>(free.front() % sectors_per_track_ + 1);
        system[31] = static_cast<std::uint8_t>(free.back() / sectors_per_track_);
        system[32] = static_cast<std::uint8_t>(free.back() % sectors_per_track_ + 1);
      }
      put_be16(system, 33, static_cast<unsigned>(free.size()));
      faults.disk().write(*source_, kInformation, system);
    }
  }

  // The free sectors are a chain like a file's: a new file takes its first ones.
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    auto system = source_->bytes(kInformation, kSector);
    auto slot = std::uint64_t{0};
    std::uint64_t directory = 0; // its last sector
    for (const auto at : entries()) {
      const auto status = source_->bytes(at, 1)[0];
      directory = at / kSector * kSector;
      if (status == 0 || status == 0xFF) {
        slot = at;
        break;
      }
    }
    if (slot == 0) { // the directory grows by a sector
      const auto more = take(system);
      disk.write(*source_, place(more), std::vector<std::uint8_t>(kSector));
      disk.write(*source_, directory, more);
      slot = place(more) + kFirstEntry;
    }
    std::vector<std::uint8_t> e(kEntry);
    std::ranges::copy(name, e.begin());
    const auto need = (file.bytes.size() + kData - 1) / kData;
    Link last{};
    for (std::size_t n = 0; n < need; ++n) {
      const auto here = take(system);
      std::vector<std::uint8_t> sector(kSector);
      if (n + 1 < need) {
        std::ranges::copy(Link{system[29], system[30]}, sector.begin());
      }
      put_be16(sector, 2, n + 1);
      const auto part = std::span(file.bytes).subspan(n * kData);
      std::ranges::copy(part.first(std::min(part.size(), kData)), sector.begin() + kLink);
      if (n == 0) {
        std::ranges::copy(here, e.begin() + 13);
      }
      last = here;
      disk.write(*source_, place(here), sector);
    }
    std::ranges::copy(last, e.begin() + 15);
    put_be16(e, 17, need);
    unsigned year = 0, month = 0, day = 0;
    if (std::sscanf(file.date.c_str(), "%4u-%2u-%2u", &year, &month, &day) != 3) {
      year = system[37]; // the disk's own date
      month = system[35];
      day = system[36];
    }
    e[21] = static_cast<std::uint8_t>(month);
    e[22] = static_cast<std::uint8_t>(day);
    e[23] = static_cast<std::uint8_t>(year % 100);
    disk.write(*source_, slot, e);
    disk.write(*source_, kInformation, system);
    return shown(e);
  }

  // Its sectors go to the end of the free ones.
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto at = find(file);
    const auto e = source_->bytes(at, kEntry);
    if (const Link first{e[13], e[14]}, none{}; first != none) {
      std::uint64_t count = 0;
      std::set<Link> seen;
      Link last = first;
      for (auto next = first; next != none; ++count) {
        if (!valid_track_sector(next[0], next[1]) || !seen.insert(next).second) {
          throw std::runtime_error("the file's chain of sectors is damaged, so deleting it isn't safe");
        }
        last = next;
        const auto link = source_->bytes(place(next), 2);
        next = {link[0], link[1]};
      }
      auto system = source_->bytes(kInformation, kSector);
      if (const Link end{system[31], system[32]}; end != none && be16(system, 33) != 0) {
        disk.write(*source_, place(end), first);
      } else {
        std::ranges::copy(first, system.begin() + 29);
      }
      std::ranges::copy(last, system.begin() + 31);
      put_be16(system, 33, be16(system, 33) + count);
      disk.write(*source_, kInformation, system);
    }
    disk.write(*source_, at, std::array<std::uint8_t, 1>{0xFF});
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    disk.write(*source_, find(file), name);
    return shown(name);
  }

private:
  using Link = std::array<std::uint8_t, 2>; // a track and a sector; none: both 0
  using Name = std::array<std::uint8_t, 11>;

  [[nodiscard]] std::uint64_t place(const Link& link) const { return sector_offset(link[0], link[1]); }
  // Where the directory's entries are, used or not.
  [[nodiscard]] std::vector<std::uint64_t> entries() const {
    std::vector<std::uint64_t> out;
    std::set<std::uint64_t> seen;
    for (Link link{0, 5}; valid_track_sector(link[0], link[1]) && seen.insert(place(link)).second;) {
      for (std::size_t n = 0; n < kEntries; ++n) {
        out.push_back(place(link) + kFirstEntry + n * kEntry);
      }
      const auto next = source_->bytes(place(link), 2);
      link = {next[0], next[1]};
    }
    return out;
  }
  [[nodiscard]] static std::string shown(std::span<const std::uint8_t> entry) {
    const auto ending = padded(entry, 8, 3, 0);
    return padded(entry, 0, 8, 0) + (ending.empty() ? "" : "." + ending);
  }
  [[nodiscard]] std::uint64_t find(const FileEntry& file) const {
    for (const auto at : entries()) {
      const auto e = source_->bytes(at, kEntry);
      if (e[0] == 0) {
        break;
      }
      if (e[0] != 0xFF && shown(e) == file.name) {
        return at;
      }
    }
    throw std::runtime_error("that file isn't on the disk");
  }
  // The first free sector, which the next one then is.
  [[nodiscard]] Link take(std::span<std::uint8_t> system) const {
    const Link here{system[29], system[30]};
    const auto count = be16(system, 33);
    if (count == 0 || here == Link{}) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    if (!valid_track_sector(here[0], here[1])) {
      throw std::runtime_error("the disk's chain of free sectors is damaged");
    }
    const auto next = source_->bytes(place(here), 2);
    system[29] = next[0];
    system[30] = next[1];
    if (count == 1) {
      std::ranges::fill(system.subspan(29, 4), std::uint8_t{0});
    }
    put_be16(system, 33, count - 1);
    return here;
  }
  // Eight letters, digits, '-' and '_', the first a letter, and an ending of three.
  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    auto [stem, ending] = split_name(upper(plain_letters(wanted, "")));
    for (auto* part : {&stem, &ending}) {
      for (auto& c : *part) {
        c = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ? c : '_';
      }
    }
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (stem.front() < 'A' || stem.front() > 'Z') {
      stem.insert(stem.begin(), 'X');
    }
    Name name{};
    std::copy_n(stem.begin(), std::min<std::size_t>(stem.size(), 8), name.begin());
    ending = ending.empty() ? "DAT" : ending; // FLEX's own programs all want one
    std::copy_n(ending.begin(), std::min<std::size_t>(ending.size(), 3), name.begin() + 8);
    const auto shown = Flex::shown(name);
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }

  [[nodiscard]] std::uint64_t sector_offset(std::uint64_t track, std::uint64_t sector) const {
    return (track * sectors_per_track_ + sector - 1) * kSector;
  }
  [[nodiscard]] bool valid_track_sector(std::uint64_t track, std::uint64_t sector) const {
    return track <= max_track_ && sector != 0 && sector <= sectors_per_track_;
  }
  [[nodiscard]] static bool printable(std::size_t at, std::size_t count, std::span<const std::uint8_t> data) {
    if (at + count > data.size()) {
      return false;
    }
    for (std::size_t i = at; i < at + count; ++i) {
      const auto c = data[i];
      if (c != 0 && c != ' ' && (c < 0x20 || c >= 0x7F)) {
        return false;
      }
    }
    return true;
  }
  [[nodiscard]] static std::string padded(std::span<const std::uint8_t> data, std::size_t at, std::size_t count,
                                          unsigned char padding) {
    std::string out;
    for (std::size_t i = at; i < at + count; ++i) {
      const auto c = data[i];
      if (c != padding && c != 0) {
        out += static_cast<char>(c);
      }
    }
    while (!out.empty() && out.back() == ' ') {
      out.pop_back();
    }
    return out;
  }
  [[nodiscard]] bool free_or_place(std::uint64_t track, std::uint64_t sector) const { // 0/0 is none
    return (track == 0 && sector == 0) || valid_track_sector(track, sector);
  }
  void sector_offset_to_track_sector(std::uint64_t offset, std::uint64_t& track, std::uint64_t& sector) const {
    if (offset >= kSector && offset % kSector == 0) {
      const auto linear_sector = offset / kSector;
      track = linear_sector / sectors_per_track_;
      sector = linear_sector % sectors_per_track_ + 1;
    }
  }

  std::shared_ptr<const Source> source_;
  std::uint64_t sectors_per_track_ = 0;
  std::uint64_t max_track_ = 0;
  std::uint64_t max_tracks_ = 0;
  std::uint64_t free_sectors_ = 0;
  std::string volume_name_;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_flex(std::shared_ptr<const Source> source) {
  if (source->size() < 5 * kSector) {
    return nullptr;
  }
  auto files = std::make_unique<Flex>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
