// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// PolyMorphic's System 88, the Poly-8813's (its System Programmer's Guide, section 2). The directory is the first four
// sectors; each file is one piece of the disk, and its length is known only to the sector. A file "DX" is a directory
// of the same form.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256, kDirectory = 4 * kSector;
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

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder = nullptr) const override {
    const auto directory = folder == nullptr ? top_ : source_->bytes(folder->where * kSector, kDirectory);
    std::vector<FileEntry> out;
    for (std::size_t at = kFirstEntry; at < directory.size();) {
      const std::uint8_t flags = directory[at];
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

  [[nodiscard]] bool can_check() const override { return true; }
  void check(Faults& faults) const override {
    BlockUse use(static_cast<std::size_t>(source_->size() / kSector), "sector");
    claim(use, nullptr, 0);
    use.note_shared(faults, false);
  }

private:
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
