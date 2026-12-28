// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <set>
#include <stdexcept>
#include <string>

// The TRS-80's: TRSDOS 2.3 and 6, LDOS and the systems like them, and the Model III's TRSDOS 1.3. Sectors of 256 bytes,
// given out in granules of a few. The boot sector says which cylinder has the directory: its first sector is a map of
// the granules, with the disk's name and date, its second the names' hashes, and the rest the entries, of 32 bytes (48
// in TRSDOS 1.3). An entry has the file's attributes, the bytes used in its last sector, its name, how many sectors it
// has, and its parts: a cylinder, the granule it starts at and how many there are. More parts go in a second entry.
// NEWDOS/80 counts in units of ten sectors or more in place of cylinders. Worked out from the disks in the TOSEC
// collection.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256, kParts = 22, kDiskName = 0xD0;

struct Run {
  std::uint64_t sector = 0, count = 0;
};

class TrsDos : public FilingSystem {
public:
  // `unit`: the sectors of what the directory calls a cylinder.
  TrsDos(std::shared_ptr<const Source> source, unsigned unit, unsigned granule, bool old)
      : source_(std::move(source)), sectors_(unit), cylinders_(static_cast<unsigned>(source_->size() / kSector / unit)),
        granule_(granule), old_(old) {
    const auto boot = source_->bytes(0, 3);
    const unsigned cylinder = old_ ? boot[1] : boot[2] & 0x7F; // some set the top bit for double density
    directory_cylinder_ = cylinder;
    if (cylinder == 0 || cylinder >= cylinders_ || sectors_ % granule_ != 0 || sectors_ / granule_ > 8) {
      return;
    }
    directory_ = source_->bytes(std::uint64_t{cylinder} * sectors_ * kSector, std::max(sectors_, 10u) * kSector);
    // Most have an entry for the boot sector, and one for the directory itself, which says how long it is.
    const auto named = [&](std::size_t at, std::string_view name) {
      return std::ranges::equal(std::span(directory_).subspan(at + 5, name.size()), name, {},
                                [](std::uint8_t c) { return static_cast<char>(c); });
    };
    good_ = old_ || named(2 * kSector, "BOOT    SYS");
    for (const std::size_t at : {2 * kSector, 3 * kSector}) {
      if (!old_ && named(at, "DIR     SYS")) {
        good_ = true;
        if (const auto count = le16(directory_, at + 20); count >= 10 && count <= 34) {
          directory_ = source_->bytes(std::uint64_t{cylinder} * sectors_ * kSector, count * kSector);
        }
      }
    }
    if (!good_) { // or each has its name's hash
      good_ = true;
      for (std::size_t at = 2 * kSector; at < directory_.size(); at += 32) {
        good_ = good_ && (!is_file(at) || directory_[kSector + at % kSector + at / kSector - 2] != 0);
      }
    }
    std::size_t files = 0, wrong = 0;
    for (std::size_t at = 2 * kSector; good_ && at < directory_.size(); at = next(at)) {
      if (is_file(at)) {
        ++files;
        const bool letters = std::ranges::all_of(std::span(directory_).subspan(at + 5, 11),
                                                 [](auto c) { return c >= 0x20 && c < 0x7F; });
        wrong += letters && parts(at).has_value() ? 0 : 1;
      }
    }
    good_ = good_ && files != 0 && wrong * 8 <= files;
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return old_ ? "TRSDOS 1.3" : "TRSDOS"; }
  [[nodiscard]] std::string label() const override { return plain(kDiskName, 8); }
  [[nodiscard]] std::string startup_command() const override { // AUTO's, up to a carriage return
    constexpr std::size_t kAuto = 0xE0;
    const auto field = std::span(directory_).subspan(kAuto, kSector - kAuto);
    const std::string command(field.begin(), std::ranges::find(field, 0x0D));
    const bool text = std::ranges::all_of(command, [](char c) { return c >= 0x20 && c < 0x7F; });
    return text && command.size() < field.size() && !command.starts_with(' ') ? command : std::string{};
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t c = 0; c < std::min(cylinders_, 96u); ++c) {
      for (unsigned g = 0; g < sectors_ / granule_; ++g) {
        free += (directory_[c] >> g & 1) == 0 ? 1 : 0;
      }
    }
    return free * granule_ * kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = 2 * kSector; at < directory_.size(); at = next(at)) {
      if (!is_file(at)) {
        continue;
      }
      FileEntry f;
      const auto extension = plain(at + 13, 3);
      f.name = plain(at + 5, 8) + (extension.empty() ? "" : "/" + extension);
      f.where = at;
      const auto runs = parts(at);
      f.directory = runs && !runs->empty() && runs->front().sector == std::uint64_t{directory_cylinder_} * sectors_;
      const std::uint64_t used = directory_[at + 3], sectors = le16(directory_, at + 20);
      // the last sector counts as one, but in TRSDOS 1.3 only if it is full
      f.size = sectors * kSector + used - (!old_ && used != 0 && sectors != 0 ? kSector : 0);
      const auto attributes = directory_[at];
      f.attributes = (attributes & 0x40) != 0 ? "system" : "";
      if ((attributes & 8) != 0) {
        f.attributes += f.attributes.empty() ? "invisible" : ", invisible";
      }
      if (old_ && directory_[at + 1] >= 1 && directory_[at + 1] <= 12) {
        f.date = std::format("{}-{:02}", 1900 + directory_[at + 2], directory_[at + 1]);
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto runs = parts(static_cast<std::size_t>(file.where));
    for (const auto& run : runs.value_or(std::vector<Run>{})) {
      for (std::uint64_t s = run.sector; s < run.sector + run.count && data.bytes.size() < file.size; ++s) {
        std::array<std::uint8_t, kSector> sector{};
        const auto count = std::min<std::uint64_t>(kSector, file.size - data.bytes.size());
        if (!source_->read(s * kSector, sector)) {
          data.bad.push_back({data.bytes.size(), count});
        }
        data.bytes.insert(data.bytes.end(), sector.begin(), sector.begin() + static_cast<std::ptrdiff_t>(count));
      }
    }
    if (data.bytes.size() < file.size) {
      data.problem = "its parts are shorter than its length";
    }
    return data;
  }

  // TRSDOS 1.3 has entries and a map of its own.
  [[nodiscard]] bool can_change() const override { return !old_; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    constexpr std::size_t kMostSectors = 0xFFFF;
    const Name name = new_name(file.name, {});
    const std::size_t sectors = (file.bytes.size() + kSector - 1) / kSector;
    if (sectors > kMostSectors) {
      throw std::runtime_error("it is too large for a file of this machine's");
    }
    auto d = directory_;
    const auto at = free_entry();
    const auto entry = std::span(d).subspan(at, this->entry());
    std::ranges::fill(entry, std::uint8_t{0});
    entry[0] = 0x10; // in use, for everyone, to be seen
    entry[3] = static_cast<std::uint8_t>(file.bytes.size());
    std::ranges::copy(name, entry.begin() + 5);
    constexpr std::array<std::uint8_t, 4> kNoPasswords = {0x96, 0x42, 0x96, 0x42};
    std::ranges::copy(kNoPasswords, entry.begin() + 16);
    put_le16(entry, 20, sectors);
    std::fill(entry.begin() + kParts, entry.end(), std::uint8_t{0xFF});

    std::size_t done = 0, pair = kParts;
    for (const Run& run : take(d, (sectors + granule_ - 1) / granule_)) { // in granules
      const auto each = sectors_ / granule_;
      entry[pair] = static_cast<std::uint8_t>(run.sector / each);
      entry[pair + 1] = static_cast<std::uint8_t>(run.sector % each << 5U | (run.count - 1));
      pair += 2;
      for (std::uint64_t n = run.sector * granule_; n < (run.sector + run.count) * granule_ && done < sectors;
           ++n, ++done) {
        std::vector<std::uint8_t> sector(kSector);
        const auto from = std::span(file.bytes).subspan(done * kSector);
        std::ranges::copy(from.first(std::min(from.size(), kSector)), sector.begin());
        disk.write(*source_, n * kSector, sector);
      }
    }
    d[hash_place(at)] = hash_of(name);
    write_directory(disk, d);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto d = directory_;
    const auto at = static_cast<std::size_t>(file.where);
    const auto runs = parts(at);
    for (const Run& run : runs.value_or(std::vector<Run>{})) {
      for (std::uint64_t sector = run.sector; sector < run.sector + run.count; sector += granule_) {
        d[static_cast<std::size_t>(sector / sectors_)] &=
            static_cast<std::uint8_t>(~(1U << (sector % sectors_ / granule_)));
      }
    }
    std::set<std::size_t> seen;
    for (std::optional<std::size_t> each = at; each && seen.insert(*each).second; each = next_entry(*each)) {
      d[*each] = 0; // the rest stays, as the systems leave it
      d[hash_place(*each)] = 0;
    }
    write_directory(disk, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const Name name = new_name(wanted, file.name);
    auto d = directory_;
    std::set<std::size_t> seen;
    for (std::optional<std::size_t> each = static_cast<std::size_t>(file.where); each && seen.insert(*each).second;
         each = next_entry(*each)) {
      std::ranges::copy(name, d.begin() + static_cast<std::ptrdiff_t>(*each + 5));
      d[hash_place(*each)] = hash_of(name);
    }
    write_directory(disk, d);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto granules_per_cylinder = sectors_ / granule_;
    const auto granules = std::uint64_t{cylinders_} * granules_per_cylinder;
    BlockUse use(granules, "granule");
    use.reserve(0, 1);
    if (directory_cylinder_ < cylinders_) {
      use.reserve(std::uint64_t{directory_cylinder_} * granules_per_cylinder, granules_per_cylinder);
    }

    for (std::size_t at = 2 * kSector; at < directory_.size(); at = next(at)) {
      if (!is_file(at)) {
        continue;
      }
      const auto path = plain(at + 5, 8) + "/" + plain(at + 13, 3);
      const auto shown = plain(at + 13, 3).empty() ? plain(at + 5, 8) : path;
      if (shown == "BOOT/SYS" || shown == "DIR/SYS") { // the parts of the disk that are set aside above
        continue;
      }
      const auto runs = parts(at);
      if (!runs) {
        const auto what = chain_loops(at) ? "its chain of granules loops" : "its chain of granules leads off the disk";
        faults.add(shown, what);
        continue;
      }
      for (const auto& run : *runs) {
        for (std::uint64_t sector = run.sector; sector < run.sector + run.count; sector += granule_) {
          const auto cylinder = sector / sectors_;
          const auto within = (sector % sectors_) / granule_;
          (void)use.claim(cylinder * granules_per_cylinder + within, shown);
        }
      }
    }
    use.note_shared(faults, false);
    if (!faults.mended() && faults.found().empty()) {
      std::uint64_t in_danger = 0;
      for (std::uint64_t n = 0; n < granules; ++n) {
        const auto cylinder = static_cast<std::size_t>(n / granules_per_cylinder);
        const auto g = static_cast<unsigned>(n % granules_per_cylinder);
        const bool free = cylinder < std::min(cylinders_, 96u) && (directory_[cylinder] >> g & 1) == 0;
        in_danger += free && use.taken(n) ? 1 : 0;
      }
      if (in_danger != 0) {
        (void)faults.add({},
                         std::format("{} marked as free but in use by files: the next file saved could overwrite {}",
                                     use.count(in_danger), in_danger == 1 ? "it" : "them"));
      }
    }
  }

private:
  // ---- changing ----
  using Name = std::array<std::uint8_t, 11>; // eight characters and three, with spaces

  static std::uint8_t hash_of(const Name& name) {
    unsigned hash = 0;
    for (const std::uint8_t c : name) {
      hash ^= c;
      hash = (hash << 1U | hash >> 7U) & 0xFF;
    }
    return static_cast<std::uint8_t>(hash != 0 ? hash : 1);
  }
  // Where the second sector has an entry's hash.
  [[nodiscard]] static std::size_t hash_place(std::size_t at) { return kSector + at % kSector + at / kSector - 2; }
  // The entry in which this one's parts go on.
  [[nodiscard]] std::optional<std::size_t> next_entry(std::size_t at) const {
    const std::size_t link = at + entry() - 2;
    if (directory_[link] != 0xFE) {
      return std::nullopt;
    }
    const unsigned where = directory_[link + 1];
    const std::size_t other = (2 + (where & 31)) * kSector + (where >> 5U) * entry();
    return other + entry() <= directory_.size() ? std::optional(other) : std::nullopt;
  }

  // Not one of the first two of a sector, which are the system's own even while nothing is in them.
  [[nodiscard]] std::size_t free_entry() const {
    const std::size_t sectors = std::min<std::size_t>(directory_.size() / kSector, 34);
    for (std::size_t in_sector = 2 * entry(); in_sector < kSector; in_sector += entry()) {
      for (std::size_t sector = 2; sector < sectors; ++sector) {
        const std::size_t at = sector * kSector + in_sector;
        if ((directory_[at] & 0x10) == 0 && directory_[hash_place(at)] == 0) {
          return at;
        }
      }
    }
    throw std::runtime_error("the disk's directory is full");
  }

  // Granules for a file, marked in the map: one piece if there is one, or else as few as an entry has room for.
  [[nodiscard]] std::vector<Run> take(std::vector<std::uint8_t>& d, std::size_t count) const {
    constexpr std::size_t kMostPieces = 4, kMostInPiece = 32;
    const auto each = sectors_ / granule_;
    std::vector<bool> used(std::size_t{std::min(cylinders_, 96U)} * each);
    for (std::size_t n = 0; n < used.size(); ++n) {
      used[n] = (d[n / each] >> (n % each) & 1) != 0;
    }
    if (static_cast<std::size_t>(std::ranges::count(used, false)) < count) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    std::vector<Run> runs;
    while (count > 0) {
      std::size_t length = std::min(count, kMostInPiece);
      auto start = free_run(used, length);
      while (!start) {
        start = free_run(used, --length);
      }
      if (runs.size() == kMostPieces) {
        throw std::runtime_error("the disk's free space is in too many pieces for it");
      }
      for (std::size_t n = *start; n < *start + length; ++n) {
        used[n] = true;
        d[n / each] |= static_cast<std::uint8_t>(1U << (n % each));
      }
      runs.push_back({*start, length});
      count -= length;
    }
    return runs;
  }

  void write_directory(EditSource& disk, std::span<const std::uint8_t> d) const {
    const std::uint64_t start = std::uint64_t{directory_cylinder_} * sectors_ * kSector;
    for (std::size_t at = 0; at < d.size(); at += kSector) { // only what changed
      if (!std::ranges::equal(d.subspan(at, kSector), std::span(directory_).subspan(at, kSector))) {
        disk.write(*source_, start + at, d.subspan(at, kSector));
      }
    }
  }

  [[nodiscard]] static std::string shown(const Name& name) {
    std::string stem(name.begin(), name.begin() + 8), extension(name.begin() + 8, name.end());
    stem.erase(stem.find_last_not_of(' ') + 1);
    extension.erase(extension.find_last_not_of(' ') + 1);
    return extension.empty() ? stem : stem + "/" + extension;
  }
  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    const auto mark = wanted.find_last_of("./");
    std::string stem, extension;
    for (std::size_t i = 0; i < wanted.size(); ++i) {
      const auto c = static_cast<unsigned char>(wanted[i]);
      auto& part = mark != std::string_view::npos && i > mark ? extension : stem;
      if (c < 0x80 && (std::isalpha(c) != 0 || (std::isdigit(c) != 0 && !part.empty()))) { // each begins with a letter
        part.push_back(static_cast<char>(std::toupper(c)));
      }
    }
    constexpr std::size_t kStem = 8, kExtension = 3;
    if (stem.empty()) {
      throw std::runtime_error("a name here needs a letter");
    }
    stem.resize(std::min(stem.size(), kStem));
    extension.resize(std::min(extension.size(), kExtension));
    const auto make = [&extension](const std::string& start) {
      Name name;
      name.fill(' ');
      std::ranges::copy(start, name.begin());
      std::ranges::copy(extension, name.begin() + kStem);
      return name;
    };
    const auto files = list(nullptr);
    Name name = make(stem);
    for (int n = 2; shown(name) != but &&
                    std::ranges::any_of(files, [&](const FileEntry& file) { return file.name == shown(name); });
         ++n) {
      const std::string number = std::to_string(n);
      name = make(stem.substr(0, kStem - number.size()) + number);
    }
    return name;
  }

  [[nodiscard]] std::size_t entry() const { return old_ ? 48 : 32; }
  [[nodiscard]] std::size_t next(std::size_t at) const {
    at += entry();
    return at % kSector + entry() > kSector ? (at / kSector + 1) * kSector : at;
  }
  // In use, and not the second entry of another.
  [[nodiscard]] bool is_file(std::size_t at) const { return (directory_[at] & 0x90) == 0x10; }

  // The pieces of the disk a file has; nothing if they can't be right.
  [[nodiscard]] std::optional<std::vector<Run>> parts(std::size_t at) const {
    std::vector<Run> out;
    std::set<std::size_t> seen;
    for (std::size_t p = at + kParts; p + 2 <= at + entry(); p += 2) {
      const unsigned cylinder = directory_[p], where = directory_[p + 1];
      if (cylinder == 0xFF) {
        break;
      }
      if (cylinder == 0xFE && !old_) { // goes on in another entry
        const std::size_t other = (2 + (where & 31)) * kSector + (where >> 5) * entry();
        if (other + entry() > directory_.size() || !seen.insert(other).second) {
          return std::nullopt;
        }
        at = other;
        p = at + kParts - 2;
        continue;
      }
      const std::uint64_t granules = (where & 31) + (old_ ? 0 : 1);
      const auto start = std::uint64_t{cylinder} * sectors_ + (where >> 5) * granule_;
      if (cylinder >= cylinders_ || start + granules * granule_ > std::uint64_t{cylinders_} * sectors_) {
        return std::nullopt;
      }
      out.push_back({start, granules * granule_});
    }
    return out;
  }

  [[nodiscard]] bool chain_loops(std::size_t at) const {
    std::set<std::size_t> seen;
    for (std::size_t p = at + kParts; p + 2 <= at + entry(); p += 2) {
      const unsigned cylinder = directory_[p], where = directory_[p + 1];
      if (cylinder == 0xFF) {
        return false;
      }
      if (cylinder == 0xFE && !old_) {
        const std::size_t other = (2 + (where & 31)) * kSector + (where >> 5) * entry();
        if (other + entry() > directory_.size()) {
          return false;
        }
        if (!seen.insert(other).second) {
          return true;
        }
        at = other;
        p = at + kParts - 2;
        continue;
      }
      const std::uint64_t granules = (where & 31) + (old_ ? 0 : 1);
      const auto start = std::uint64_t{cylinder} * sectors_ + (where >> 5) * granule_;
      if (cylinder >= cylinders_ || start + granules * granule_ > std::uint64_t{cylinders_} * sectors_) {
        return false;
      }
    }
    return false;
  }

  [[nodiscard]] std::string plain(std::size_t at, std::size_t count) const {
    std::string out;
    for (std::size_t i = at; i < at + count; ++i) {
      const auto c = directory_[i];
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  std::shared_ptr<const Source> source_;
  unsigned sectors_, cylinders_;
  unsigned granule_; // sectors
  bool old_;         // the Model III's TRSDOS 1.3
  bool good_ = false;
  unsigned directory_cylinder_ = 0;
  std::vector<std::uint8_t> directory_;
};

} // namespace

std::unique_ptr<FilingSystem> open_trs_dos(std::shared_ptr<const Source> source, const FluxLayout& layout) {
  if (layout.sector_size != kSector || (layout.sectors != 10 && layout.sectors != 18) || layout.cylinders < 18) {
    return nullptr;
  }
  const auto cylinder = static_cast<unsigned>(layout.sectors * layout.sides);
  const unsigned granule = layout.sectors == 10 ? 5 : 6;
  const auto attempt = [&](unsigned unit, unsigned each, bool old) -> std::unique_ptr<FilingSystem> {
    auto files = std::make_unique<TrsDos>(source, unit, each, old);
    return files->plausible() ? std::move(files) : nullptr;
  };
  if (source->bytes(0, 1)[0] == 0xFE) {
    return attempt(cylinder, 3, true);
  }
  if (auto files = attempt(cylinder, granule, false)) {
    return files;
  }
  // NEWDOS/80: units of so many granules of five sectors, whatever a track has; mostly two
  for (unsigned unit = 10; unit <= 40; unit += 5) {
    if (auto files = attempt(unit, 5, false)) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
