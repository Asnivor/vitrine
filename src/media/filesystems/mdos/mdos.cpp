// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <set>

// MDOS, the Didaktik 40 and 80's: sectors of 512 bytes, the first about the disk (its cylinders and sectors a track at
// B2h and B3h). Sectors 1 to 5 say which sector follows which, 12 bits each and 341 to a sector: 0 is free, C00h ends
// an empty file, E00h and up end one and say how many bytes of the last sector count, DDDh and DFFh are not for files.
// The directory is sectors 6 to 13. Worked out from TOSEC's disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 512, kEntry = 32, kPerTable = 341;
constexpr std::string_view kTypes = "PNCBSQ";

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
    for (std::size_t n = 14; n < std::min<std::uint64_t>(source_->size() / kSector, kPerTable * 5); ++n) {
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

private:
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
