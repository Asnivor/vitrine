// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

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
