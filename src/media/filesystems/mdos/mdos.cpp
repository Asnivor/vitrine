// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <set>
#include <stdexcept>

// MDOS, the Didaktik 40 and 80's: sectors of 512 bytes, the first about the disk (its cylinders and sectors a track at
// B2h and B3h). Sectors 1 to 5 say which sector follows which, 12 bits each and 341 to a sector: 0 is free, C00h ends
// an empty file, E00h and up end one and say how many bytes of the last sector count, DDDh and DFFh are not for files.
// The directory is sectors 6 to 13. Worked out from TOSEC's disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 512, kEntry = 32, kPerTable = 341;
constexpr std::string_view kTypes = "PNCBSQ";
constexpr std::size_t kFirst = 14; // the first sector for files
constexpr unsigned kEmpty = 0xC00, kEnd = 0xE00, kDDD = 0xDDD;

class Mdos : public FilingSystem {
public:
  explicit Mdos(std::shared_ptr<const Source> source)
      : source_(std::move(source)), boot_(source_->bytes(0, kSector)), table_(source_->bytes(kSector, 5 * kSector)),
        directory_(source_->bytes(6 * kSector, 8 * kSector)) {}

  [[nodiscard]] bool plausible() const {
    const auto total = std::uint64_t{boot_[0xB2]} * boot_[0xB3];
    const auto sectors = source_->size() / kSector;
    if (total == 0 || boot_[0xB3] < 8 || boot_[0xB3] > 18 || (sectors != total && sectors != total * 2)) {
      return false;
    }
    for (std::size_t n = 0; n < 13; ++n) { // its own sectors
      if (next(n) != 0xDDD) {
        return false;
      }
    }
    std::size_t good = 0, bad = 0;
    for (std::size_t at = 0; at < directory_.size(); at += kEntry) {
      if (taken(at)) {
        ++(kTypes.find(static_cast<char>(directory_[at])) != kTypes.npos ? good : bad);
      }
    }
    return bad <= good / 4;
  }

  [[nodiscard]] std::string name() const override { return "MDOS (Didaktik)"; }
  [[nodiscard]] std::string label() const override {
    std::string out;
    for (std::size_t n = 0; n < 10 && boot_[0xC0 + n] >= 0x20 && boot_[0xC0 + n] < 0x7F; ++n) {
      out += static_cast<char>(boot_[0xC0 + n]);
    }
    return out.erase(out.find_last_not_of(' ') + 1);
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t n = kFirst; n < sectors(); ++n) {
      free += next(n) == 0 ? 1 : 0;
    }
    return free * kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = 0; at < directory_.size(); at += kEntry) {
      if (!taken(at)) {
        continue;
      }
      FileEntry f;
      for (std::size_t i = 1; i <= 10 && directory_[at + i] != 0; ++i) {
        const auto c = directory_[at + i];
        f.name += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
      }
      f.name.erase(f.name.find_last_not_of(' ') + 1);
      f.size = le16(directory_, at + 11) |
               std::uint64_t{directory_[at + 21] == 0xE5 ? std::uint8_t{0} : directory_[at + 21]} << 16;
      const unsigned first = le16(directory_, at + 13);
      switch (directory_[at]) {
      case 'P':
        f.kind = first < 10000 ? std::format("BASIC LINE {}", first) : "BASIC";
        break;
      case 'B':
        f.kind = f.size == 0 ? "a line in the catalogue" : std::format("CODE {},{}", first, f.size);
        break;
      case 'N':
        f.kind = "number array";
        break;
      case 'C':
        f.kind = "character array";
        break;
      case 'S':
        f.kind = "snapshot";
        break;
      default:
        f.kind = "sequential";
        break;
      }
      f.where = le16(directory_, at + 17);
      f.more = at;
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData out;
    std::set<std::uint64_t> seen;
    auto at = file.where;
    while (out.bytes.size() < file.size) {
      if (at < 13 || (at + 1) * kSector > source_->size()) {
        out.problem = "its chain of sectors leads off the disk";
        break;
      }
      if (!seen.insert(at).second) {
        out.problem = "its chain of sectors loops";
        break;
      }
      const auto from = out.bytes.size();
      out.bytes.resize(from + kSector);
      if (!source_->read(at * kSector, std::span(out.bytes).subspan(from))) {
        out.bad.push_back({from, kSector});
      }
      at = next(at);
      if (at >= 0xC00) {
        break;
      }
    }
    if (out.bytes.size() < file.size && out.problem.empty()) {
      out.problem = "its chain of sectors is shorter than it is";
    }
    out.bytes.resize(std::min<std::size_t>(out.bytes.size(), static_cast<std::size_t>(file.size)));
    return out;
  }

  [[nodiscard]] bool can_change() const override { return true; }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto sectors = source_->size() / kSector;
    BlockUse use(sectors, "sector");
    use.reserve(0, 14);

    struct Chain {
      std::string path;
      std::vector<std::uint64_t> sectors;
      unsigned end;
    };
    std::vector<Chain> chains;
    for (const auto& file : list(nullptr)) {
      if (file.size == 0) {
        continue;
      }
      std::set<std::uint64_t> seen;
      std::vector<std::uint64_t> chain;
      bool valid = true;
      unsigned end = kEmpty;
      auto at = file.where;
      std::uint64_t bytes = 0;
      while (bytes < file.size) {
        if (at < 13 || (at + 1) * kSector > source_->size()) {
          faults.add(file.name, "its chain of sectors leads off the disk");
          valid = false;
          break;
        }
        if (!seen.insert(at).second) {
          faults.add(file.name, "its chain of sectors loops");
          valid = false;
          break;
        }
        chain.push_back(at);
        (void)use.claim(at, file.name);
        bytes += kSector;
        at = next(at);
        end = static_cast<unsigned>(at);
        if (at >= kEmpty) {
          break;
        }
      }
      if (valid && bytes < file.size) {
        faults.add(file.name, "its chain of sectors is shorter than it is");
        valid = false;
      }
      if (valid) {
        chains.push_back({file.name, std::move(chain), end});
      }
    }

    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    // &DDD is a sector that isn't to be used, a bad one for example: no file's, and it stays so.
    const auto is_barred = [&](std::uint64_t sector) { return next(sector) == kDDD && !use.taken(sector); };
    if (use.compare_map(faults, kFirst, sectors,
                        [&](std::uint64_t sector) { return next(sector) == 0 || is_barred(sector); })) {
      auto table = table_;
      for (std::size_t sector = kFirst; sector < sectors; ++sector) {
        put_next(table, sector, use.taken(sector) || is_barred(sector) ? kDDD : 0);
      }
      for (const auto& chain : chains) {
        for (std::size_t n = 0; n < chain.sectors.size(); ++n) {
          const auto next_sector =
              n + 1 < chain.sectors.size() ? static_cast<unsigned>(chain.sectors[n + 1]) : chain.end;
          put_next(table, chain.sectors[n], next_sector);
        }
      }
      faults.disk().write(*source_, kSector, table);
    }
  }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    const auto size = file.bytes.size();
    if (size > 0xFFFFFF) {
      throw std::runtime_error("it is too large for a file of this machine's");
    }
    auto d = directory_;
    std::size_t at = 0;
    while (at < d.size() && taken(at)) {
      at += kEntry;
    }
    if (at >= d.size()) {
      throw std::runtime_error("the disk holds 128 files, and it has them");
    }
    // where a program starts by itself, and how long it is without its variables; or where bytes go
    char type = 'B';
    unsigned first = 32768, second = 32768;
    if (file.kind.starts_with("BASIC")) {
      type = 'P';
      (void)std::sscanf(file.kind.c_str(), "BASIC LINE %u", &first);
      second = static_cast<unsigned>(size);
    } else if (file.kind == "number array" || file.kind == "character array") {
      type = file.kind[0] == 'n' ? 'N' : 'C';
    } else if (file.kind == "snapshot" || file.kind == "sequential") {
      type = file.kind == "snapshot" ? 'S' : 'Q';
    } else {
      (void)std::sscanf(file.kind.c_str(), "CODE %u", &first);
    }
    const auto e = std::span(d).subspan(at, kEntry);
    std::ranges::fill(e, std::uint8_t{0xE5});
    std::ranges::fill(e.first(22), std::uint8_t{0});
    e[0] = static_cast<std::uint8_t>(type);
    std::ranges::copy(name, e.begin() + 1);
    put_le16(e, 11, size);
    put_le16(e, 13, first);
    put_le16(e, 15, second);
    e[20] = 0x0F; // it may be read, written, run and deleted
    e[21] = static_cast<std::uint8_t>(size >> 16);

    auto table = table_;
    std::size_t before = 0;
    for (std::size_t done = 0, n = kFirst; done == 0 || done < size; ++n) {
      while (n < sectors() && next(n) != 0) {
        ++n;
      }
      if (n >= sectors()) {
        throw std::runtime_error("there isn't enough room on the disk");
      }
      if (before == 0) {
        put_le16(e, 17, n);
      } else {
        put_next(table, before, static_cast<unsigned>(n));
      }
      before = n;
      std::vector<std::uint8_t> sector(kSector);
      const auto count = std::min(size - done, kSector);
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(done), count, sector.begin());
      disk.write(*source_, n * kSector, sector);
      done += kSector;
    }
    // a last sector that is full is written as one with no bytes over
    put_next(table, before, size == 0 ? kEmpty : kEnd + static_cast<unsigned>(size % kSector));
    disk.write(*source_, kSector, table);
    disk.write(*source_, 6 * kSector, d);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto table = table_;
    std::set<std::uint64_t> seen;
    for (auto n = file.where; n != 0 && n < kEmpty;) { // what is only a line in the catalogue has no sectors
      if (n < kFirst || n >= sectors() || !seen.insert(n).second) {
        throw std::runtime_error("the file's chain of sectors is damaged, so deleting it isn't safe");
      }
      put_next(table, n, 0);
      n = next(n);
    }
    disk.write(*source_, kSector, table);
    disk.write(*source_, 6 * kSector + file.more, std::array<std::uint8_t, 1>{0xE5});
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    std::array<std::uint8_t, kName> letters{};
    std::ranges::copy(name, letters.begin());
    disk.write(*source_, 6 * kSector + file.more + 1, letters);
    return name;
  }

private:
  static constexpr std::size_t kName = 10;

  [[nodiscard]] std::size_t sectors() const {
    return static_cast<std::size_t>(std::min<std::uint64_t>(source_->size() / kSector, kPerTable * 5));
  }
  static void put_next(std::span<std::uint8_t> table, std::uint64_t n, unsigned value) {
    const auto at = static_cast<std::size_t>(n / kPerTable * kSector + n % kPerTable / 2 * 3);
    auto& shared = table[at + 1];
    if (n % kPerTable % 2 == 0) {
      table[at] = static_cast<std::uint8_t>(value);
      shared = static_cast<std::uint8_t>((shared & 0x0F) | (value >> 8) << 4);
    } else {
      table[at + 2] = static_cast<std::uint8_t>(value);
      shared = static_cast<std::uint8_t>((shared & 0xF0) | value >> 8);
    }
  }
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    const auto shown = plain_letters(wanted, "\"").substr(0, kName);
    if (shown.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return shown;
  }

  [[nodiscard]] bool taken(std::size_t at) const { return directory_[at] != 0xE5 && directory_[at] != 0; }
  [[nodiscard]] unsigned next(std::uint64_t n) const {
    const auto at = static_cast<std::size_t>(n / kPerTable * kSector + n % kPerTable / 2 * 3);
    if (at + 2 >= table_.size()) {
      return 0xDDD;
    }
    return n % kPerTable % 2 == 0 ? table_[at] | (table_[at + 1] >> 4) << 8
                                  : table_[at + 2] | (table_[at + 1] & 15) << 8;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> boot_, table_, directory_;
};

} // namespace

std::unique_ptr<FilingSystem> open_mdos(std::shared_ptr<const Source> source) {
  if (source->size() < 14 * kSector || source->size() > 4 * 1024 * 1024) {
    return nullptr;
  }
  auto files = std::make_unique<Mdos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
