// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>

// PCOS, the Olivetti M20's own system. A disk is sectors of 256 bytes, sixteen to a track. The track that starts with
// sector 0x200 has the volume's name and its map of free sectors, then fourteen sectors of the directory: a file's entry
// is its name of up to 14 letters and the number of its first sector, which says how long the file is and which runs of
// sectors it has. The files' own numbers leave the directory's track out. The disk's first track is single density,
// with half as much in a sector, so an image that describes its tracks may have 2K less before the rest. Worked out
// from 35 disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;
constexpr std::uint64_t kSystemTrack = 0x200;
constexpr std::uint64_t kDirectory = kSystemTrack + 2;
constexpr std::size_t kDirectorySectors = 14;
constexpr std::uint64_t kSectorsPerTrack = 16;
constexpr std::size_t kEntries = 14; // to a sector
constexpr std::size_t kEntry = 18;
constexpr std::size_t kNameLength = 14;
constexpr std::size_t kRuns = 0x18; // where a file's first sector has its list of them
constexpr std::size_t kRun = 6;
constexpr std::size_t kMostRuns = (kSector - kRuns) / kRun;
constexpr std::uint8_t kDeleted = 0xFF;
constexpr std::uint64_t kSmallDisk = 35 * 2 * kSectorsPerTrack * kSector;

class Pcos : public FilingSystem {
public:
  Pcos(std::shared_ptr<const Source> source, std::uint64_t missing) : source_(std::move(source)), missing_(missing) {
    for (std::size_t sector = 0; sector < kDirectorySectors && good_; ++sector) {
      const auto data = source_->bytes((kDirectory + sector) * kSector - missing_, kSector);
      for (std::size_t entry = 0; entry < kEntries && good_; ++entry) {
        add(std::span(data).subspan(entry * kEntry, kEntry));
      }
    }
  }

  // Every entry is right, and there is one.
  [[nodiscard]] bool plausible() const { return good_ && !files_.empty(); }
  [[nodiscard]] std::string name() const override { return "PCOS (Olivetti M20)"; }
  [[nodiscard]] std::string label() const override {
    return text(source_->bytes(kSystemTrack * kSector - missing_, kNameLength));
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto header = sector(file.where);
    const std::size_t runs = std::min<std::size_t>(be16(header, 4), kMostRuns);
    for (std::size_t run = 0; run < runs; ++run) {
      const std::uint64_t first = be32(header, kRuns + run * kRun);
      const std::uint64_t count = be16(header, kRuns + run * kRun + 4);
      for (std::uint64_t at = first; at < first + count && data.bytes.size() < file.size; ++at) {
        const auto wanted = std::min<std::uint64_t>(kSector, file.size - data.bytes.size());
        std::array<std::uint8_t, kSector> bytes{};
        if (!source_->read(place(at), bytes)) {
          data.bad.push_back({data.bytes.size(), wanted});
        }
        data.bytes.insert(data.bytes.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(wanted));
      }
    }
    if (data.bytes.size() < file.size) {
      data.problem = std::format("only {} of its {} bytes have a place on the disk", data.bytes.size(), file.size);
    }
    return data;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use((source_->size() + missing_) / kSector, "sector");
    for (const FileEntry& file : files_) {
      (void)use.claim(file.where, file.name);
      const auto header = sector(file.where);
      const std::size_t runs = std::min<std::size_t>(be16(header, 4), kMostRuns);
      std::uint64_t left = (file.size + kSector - 1) / kSector; // a run may be longer: it has room to grow
      for (std::size_t run = 0; run < runs && left != 0; ++run) {
        const std::uint64_t first = be32(header, kRuns + run * kRun);
        const auto count = std::min<std::uint64_t>(be16(header, kRuns + run * kRun + 4), left);
        for (std::uint64_t n = 0; n < count; ++n) {
          (void)use.claim(first + n, file.name);
        }
        left -= count;
      }
    }
    use.note_shared(faults, false);
  }

private:
  // Letters up to the first zero; empty if there are others among them.
  static std::string text(std::span<const std::uint8_t> letters) {
    std::string out;
    for (const std::uint8_t letter : letters) {
      if (letter == 0) {
        break;
      }
      if (letter < 0x20 || letter >= 0x7F) {
        return {};
      }
      out += static_cast<char>(letter);
    }
    return out;
  }
  // Where a sector that a file names is in the image.
  [[nodiscard]] std::uint64_t place(std::uint64_t number) const {
    return (number < kSystemTrack ? number : number + kSectorsPerTrack) * kSector - missing_;
  }
  [[nodiscard]] std::vector<std::uint8_t> sector(std::uint64_t number) const {
    return source_->bytes(place(number), kSector);
  }

  void add(std::span<const std::uint8_t> entry) {
    if (entry[0] == 0 || entry[0] == kDeleted) {
      return;
    }
    FileEntry file;
    file.name = text(entry.first(kNameLength));
    file.where = be32(entry, kNameLength);
    // no file starts in the first track, whose sectors are too small
    if (file.name.empty() || file.where < kSectorsPerTrack || place(file.where) + kSector > source_->size()) {
      good_ = false;
      return;
    }
    const auto header = sector(file.where);
    file.size = be32(header, 0);
    const std::size_t runs = be16(header, 4);
    std::uint64_t sectors = 0;
    for (std::size_t run = 0; run < std::min(runs, kMostRuns); ++run) {
      sectors += be16(header, kRuns + run * kRun + 4);
    }
    good_ = runs <= kMostRuns && file.size <= sectors * kSector && file.size <= source_->size();
    files_.push_back(std::move(file));
  }

  std::shared_ptr<const Source> source_;
  std::uint64_t missing_; // bytes that the first track is short of
  std::vector<FileEntry> files_;
  bool good_ = true;
};

} // namespace

std::unique_ptr<FilingSystem> open_pcos(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kShortTrack = kSectorsPerTrack * kSector / 2;
  for (const std::uint64_t missing : {std::uint64_t{0}, kShortTrack}) {
    if (source->size() < kSmallDisk - missing) {
      continue;
    }
    auto files = std::make_unique<Pcos>(source, missing);
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
