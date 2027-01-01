// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

// PolyMorphic's System 88, the Poly-8813's (its System Programmer's Guide, section 2). The directory is the first four
// sectors; each file is one piece of the disk, and its length is known only to the sector. A file "DX" is a directory
// of the same form.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256, kDirectory = 4 * kSector;
constexpr std::size_t kDirectorySectors = 4;
// In a directory: its entries, deleted ones included; where the last ends, as the machine has it in memory from 2800;
// and the first sector after all files, which folders leave at 0. (So on all of 36 disks looked at.)
constexpr std::size_t kCount = 9, kEnd = 11, kNextFree = 13, kPage = 0x28;
constexpr std::size_t kName = 1, kNameSize = 8, kFirstEntry = 15;
// An entry: a byte of flags and the name's length, the name, two letters that say what it is, and four words
constexpr std::uint8_t kDeleted = 0x80, kSystem = 0x40, kNew = 0x20, kLength = 0x1F;
constexpr std::size_t kKindSize = 2, kWords = 8;

class PolymorphicFiles : public FilingSystem {
public:
  explicit PolymorphicFiles(std::shared_ptr<const Source> source)
      : source_(std::move(source)), top_(source_->bytes(0, kDirectory)) {}

  [[nodiscard]] bool plausible() const { return devices::looks_like_pm(top_, source_->size()); }
  [[nodiscard]] std::string name() const override { return "PolyMorphic System 88"; }
  [[nodiscard]] std::string label() const override { return text(std::span(top_).subspan(kName, kNameSize)); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    const auto sectors = static_cast<std::size_t>(source_->size() / kSector);
    std::vector<bool> used(sectors, false);
    for (std::size_t sector = 0; sector < 4 && sector < used.size(); ++sector) {
      used[sector] = true;
    }
    claim_sectors(used, nullptr, 0);
    return static_cast<std::uint64_t>(std::ranges::count(used, false)) * kSector;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder = nullptr) const override {
    const auto directory = folder == nullptr ? top_ : source_->bytes(folder->where * kSector, kDirectory);
    std::vector<FileEntry> out;
    for (std::size_t at = kFirstEntry; at < directory.size();) {
      const std::uint8_t flags = directory[at];
      const std::size_t entry_at = at;
      const std::size_t length = flags & kLength;
      const std::size_t end = at + 1 + length + kKindSize + kWords;
      if (length == 0 || end > directory.size()) {
        break;
      }
      const auto entry = std::span(directory).subspan(at + 1, end - at - 1);
      at = end;
      if ((flags & kDeleted) != 0) {
        continue;
      }
      const auto word = [&](std::size_t number) {
        const std::size_t from = length + kKindSize + number * 2;
        return static_cast<unsigned>(entry[from] | entry[from + 1] << 8);
      };
      FileEntry f;
      const std::string kind = text(entry.subspan(length, kKindSize));
      f.name = text(entry.first(length)) + "." + kind;
      f.folder = kind == "DX";
      f.where = word(0);
      f.size = std::uint64_t{word(1)} * kSector;
      f.more = entry_at;
      if (word(2) != 0 && !f.folder) {
        f.kind = std::format("load &{:04X}, start &{:04X}", word(2), word(3));
      }
      f.attributes = (flags & kSystem) != 0 ? "system" : "";
      f.attributes += (flags & kNew) != 0 ? f.attributes.empty() ? "new" : ", new" : "";
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where * kSector, file.size);
  }

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    auto [base, kind] = split_name(file.name);
    base = upper(plain_letters(base, "/\\:*?\"<>|"));
    if (base.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (base.size() > kLength) {
      throw std::runtime_error("a System 88 name has 31 letters at most");
    }
    kind = upper(plain_letters(kind, "/\\:*?\"<>|"));
    if (kind.empty() && file.kind.size() == 2) {
      kind = upper(file.kind);
    }
    if (kind.size() > kKindSize) {
      throw std::runtime_error("a System 88 kind has two letters at most");
    }
    kind.resize(kKindSize, ' ');

    const bool duplicate =
        std::ranges::any_of(list(folder), [&](const FileEntry& f) { return f.name == base + "." + kind; });
    if (duplicate) {
      throw std::runtime_error("there is a file called \"" + base + "." + kind + "\" there already");
    }

    const std::uint64_t sectors = (file.bytes.size() + kSector - 1) / kSector;
    if (sectors > 0xFFFFu) {
      throw std::runtime_error("it is too large for a System 88 file");
    }

    const auto sectors_size = static_cast<std::size_t>(source_->size() / kSector);
    std::vector<bool> used(sectors_size, false);
    for (std::size_t sector = 0; sector < 4 && sector < used.size(); ++sector) {
      used[sector] = true;
    }
    claim_sectors(used, nullptr, 0);

    std::size_t start = 0;
    if (sectors != 0) {
      // after the last file, as the machine does it; the sectors of deleted files only when there is no room there
      start = word(top_, kNextFree);
      if (start < kDirectorySectors || start + sectors > sectors_size ||
          std::ranges::count(used.begin() + static_cast<std::ptrdiff_t>(start),
                             used.begin() + static_cast<std::ptrdiff_t>(start + sectors), true) != 0) {
        start = free_run(used, static_cast<std::size_t>(sectors), sectors_size);
      }
      if (start == sectors_size) {
        throw std::runtime_error("there isn't enough room on the disk");
      }
      std::vector<std::uint8_t> padded(static_cast<std::size_t>(sectors) * kSector, 0);
      std::ranges::copy(file.bytes, padded.begin());
      disk.write(disk, static_cast<std::uint64_t>(start) * kSector, padded);
      for (std::size_t sector = start; sector < start + static_cast<std::size_t>(sectors); ++sector) {
        used[sector] = true;
      }
    }

    auto directory = folder == nullptr ? disk.bytes(0, kDirectory) : disk.bytes(folder->where * kSector, kDirectory);
    Entries entries;
    scan(directory, entries);
    std::vector<std::uint8_t> entry(1 + base.size() + kKindSize + kWords);
    entry[0] = kNew | static_cast<std::uint8_t>(base.size());
    std::ranges::copy(base, entry.begin() + 1);
    std::ranges::copy(kind, entry.begin() + 1 + static_cast<std::ptrdiff_t>(base.size()));
    put_word(entry, base.size(), 0, start);
    put_word(entry, base.size(), 1, static_cast<unsigned>(sectors));
    entries.emplace_back(kDirectory, std::move(entry));
    put_entries(directory, entries);
    if (sectors != 0) {
      auto top = folder == nullptr ? std::span<std::uint8_t>(directory) : std::span<std::uint8_t>();
      std::vector<std::uint8_t> first;
      if (folder != nullptr) {
        first = disk.bytes(0, kDirectory);
        top = first;
      }
      // the next free sector, which only the top directory has
      const auto next = std::max<std::size_t>(word(top, kNextFree), start + static_cast<std::size_t>(sectors));
      top[kNextFree] = static_cast<std::uint8_t>(next);
      top[kNextFree + 1] = static_cast<std::uint8_t>(next >> 8);
      if (folder != nullptr) {
        disk.write(disk, 0, first);
      }
    }
    disk.write(disk, folder == nullptr ? 0 : folder->where * kSector, directory);
    return base + "." + kind;
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    auto directory = folder == nullptr ? disk.bytes(0, kDirectory) : disk.bytes(folder->where * kSector, kDirectory);
    const auto at = static_cast<std::size_t>(file.more);
    if (at < kFirstEntry || at >= directory.size() || !match(directory, at, file.name)) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    const std::size_t length = directory[at] & kLength;
    const std::size_t end = at + 1 + length + kKindSize + kWords;
    if (end > directory.size()) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    directory[at] = static_cast<std::uint8_t>(directory[at] | kDeleted);
    // (the machine keeps the entry and the sectors until the disk is packed: the next free sector stays)
    disk.write(disk, folder == nullptr ? 0 : folder->where * kSector, directory);
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view wanted) const override {
    auto directory = folder == nullptr ? disk.bytes(0, kDirectory) : disk.bytes(folder->where * kSector, kDirectory);
    const auto at = static_cast<std::size_t>(file.more);
    if (at < kFirstEntry || at >= directory.size() || !match(directory, at, file.name)) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    auto [base, extension] = split_name(wanted);
    base = upper(plain_letters(base, "/\\:*?\"<>|"));
    if (base.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (base.size() > kLength) {
      throw std::runtime_error("a System 88 name has 31 letters at most");
    }
    std::string kind;
    if (!extension.empty()) {
      kind = upper(plain_letters(extension, "/\\:*?\"<>|"));
      if (kind.size() > kKindSize) {
        throw std::runtime_error("a System 88 kind has two letters at most");
      }
    } else {
      const std::size_t length = directory[at] & kLength;
      kind = text(std::span(directory).subspan(at + 1 + length, kKindSize));
    }
    kind.resize(kKindSize, ' ');
    const std::string name = base + "." + kind;
    for (const auto& f : list(folder)) {
      if (f.name == name && f.name != file.name) {
        throw std::runtime_error("there is a file called \"" + name + "\" on it already");
      }
    }

    Entries entries;
    scan(directory, entries);
    for (auto& [entry_at, old] : entries) {
      if (entry_at == at) {
        std::vector<std::uint8_t> changed(1 + base.size() + kKindSize + kWords);
        changed[0] = old[0] & ~kLength;
        changed[0] = static_cast<std::uint8_t>(changed[0] | base.size());
        std::ranges::copy(base, changed.begin() + 1);
        std::ranges::copy(kind, changed.begin() + 1 + static_cast<std::ptrdiff_t>(base.size()));
        std::ranges::copy(std::span(old).subspan(1 + (old[0] & kLength) + kKindSize),
                          changed.begin() + 1 + static_cast<std::ptrdiff_t>(base.size()) + kKindSize);
        old = std::move(changed);
        break;
      }
    }
    put_entries(directory, entries);
    disk.write(disk, folder == nullptr ? 0 : folder->where * kSector, directory);
    return name;
  }

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(static_cast<std::size_t>(source_->size() / kSector), "sector");
    claim(use, nullptr, 0);
    use.note_shared(faults, false);
  }

private:
  static void put_word(std::vector<std::uint8_t>& entry, std::size_t base, std::size_t number, std::size_t value) {
    const std::size_t at = 1 + base + kKindSize + number * 2;
    entry[at] = static_cast<std::uint8_t>(value);
    entry[at + 1] = static_cast<std::uint8_t>(value >> 8);
  }

  static std::size_t word(std::span<const std::uint8_t> bytes, std::size_t at) {
    return std::size_t{bytes[at]} | std::size_t{bytes[at + 1]} << 8;
  }

  using Entries = std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>>;

  // The directory with these entries: how many there are, and where in memory the last one ends.
  static void put_entries(std::vector<std::uint8_t>& directory, const Entries& entries) {
    std::size_t needed = kFirstEntry;
    for (const auto& [offset, entry] : entries) {
      needed += entry.size();
    }
    if (needed > kDirectory || entries.size() > 255) {
      throw std::runtime_error("the disk's directory is full");
    }
    std::ranges::fill(directory.begin() + kFirstEntry, directory.end(), std::uint8_t{0});
    auto out = directory.begin() + kFirstEntry;
    for (const auto& [offset, entry] : entries) {
      out = std::ranges::copy(entry, out).out;
    }
    directory[kCount] = static_cast<std::uint8_t>(entries.size());
    directory[kEnd] = static_cast<std::uint8_t>(needed);
    directory[kEnd + 1] = static_cast<std::uint8_t>(kPage + (needed >> 8));
  }

  static void scan(std::span<const std::uint8_t> directory, Entries& entries) {
    for (std::size_t at = kFirstEntry; at < directory.size();) {
      const std::uint8_t flags = directory[at];
      const std::size_t length = flags & kLength;
      const std::size_t end = at + 1 + length + kKindSize + kWords;
      if (length == 0 || end > directory.size()) {
        break;
      }
      if ((flags & kDeleted) == 0) {
        entries.emplace_back(at, std::vector<std::uint8_t>(directory.begin() + static_cast<std::ptrdiff_t>(at),
                                                           directory.begin() + static_cast<std::ptrdiff_t>(end)));
      }
      at = end;
    }
  }

  static bool match(std::span<const std::uint8_t> directory, std::size_t at, std::string_view name) {
    if (at >= directory.size()) {
      return false;
    }
    const std::size_t length = directory[at] & kLength;
    if (at + 1 + length + kKindSize + kWords > directory.size()) {
      return false;
    }
    const auto kind = text(std::span(directory).subspan(at + 1 + length, kKindSize));
    const auto base = text(std::span(directory).subspan(at + 1, length));
    return base + "." + kind == name;
  }

  static std::size_t free_run(const std::vector<bool>& used, std::size_t length, std::size_t sectors) {
    for (std::size_t at = 4; at + length <= sectors; ++at) {
      bool free = true;
      for (std::size_t sector = at; sector < at + length; ++sector) {
        free &= !used[sector];
      }
      if (free) {
        return at;
      }
    }
    return sectors;
  }

  void claim_sectors(std::vector<bool>& used, const FileEntry* folder, int depth) const {
    constexpr int kDeepest = 8;
    for (const auto& file : list(folder)) {
      for (std::uint64_t sector = 0; sector < file.size / kSector; ++sector) {
        const auto number = static_cast<std::size_t>(file.where + sector);
        if (number < used.size()) {
          used[number] = true;
        }
      }
      if (file.folder && depth < kDeepest) {
        claim_sectors(used, &file, depth + 1);
      }
    }
  }

  // A folder's files lie outside it on the disk.
  void claim(BlockUse& use, const FileEntry* folder, int depth) const {
    constexpr int kDeepest = 8;
    for (const auto& file : list(folder)) {
      for (std::uint64_t sector = 0; sector < file.size / kSector; ++sector) {
        use.claim(static_cast<std::size_t>(file.where + sector), file.name);
      }
      if (file.folder && depth < kDeepest) {
        claim(use, &file, depth + 1);
      }
    }
  }
  [[nodiscard]] static std::string text(std::span<const std::uint8_t> name) {
    std::string out;
    for (const auto c : name) {
      if (c == 0) {
        continue;
      }
      out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> top_;
};

} // namespace

std::unique_ptr<FilingSystem> open_polymorphic(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<PolymorphicFiles>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
