// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>

// North Star DOS: the directory fills the first four sectors, of 256 bytes in single density and 512 in double. Each
// entry is 16 bytes: an 8-letter name, the first sector, the length in sectors, and a type, whose top bit says double
// density. Entries at sector 0 are labels, which people used to name their disks.

namespace vitrine::media {
namespace {

constexpr std::size_t kEntry = 16, kDirectorySectors = 4;

class NorthStarDos final : public FilingSystem {
public:
  explicit NorthStarDos(std::shared_ptr<const Source> source) : source_(std::move(source)) { good_ = read_directory(); }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "North Star DOS"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return static_cast<std::uint64_t>(std::ranges::count(used_, false)) * sector_;
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }
  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(used_.size(), "sector");
    use.reserve(0, kDirectorySectors);
    for (const auto& file : files_) {
      const std::uint64_t first = file.where / sector_;
      const std::uint64_t length = file.size / sector_;
      if (first + length > used_.size()) {
        faults.add(file.name, "it goes on past the end of the disk");
      }
      for (std::uint64_t sector = first; sector < first + length && sector < used_.size(); ++sector) {
        (void)use.claim(sector, file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  bool read_directory() {
    constexpr std::size_t kSide = 350; // sectors
    const auto size = source_->size();
    if (size == kSide * 256) {
      sector_ = 256;
    } else if (size == kSide * 512 || size == 2 * kSide * 512) {
      sector_ = 512;
    } else {
      return false;
    }
    used_.assign(static_cast<std::size_t>(size / sector_), false);
    std::fill_n(used_.begin(), kDirectorySectors, true);

    const auto directory = source_->bytes(0, kDirectorySectors * sector_);
    for (std::size_t at = 0; at + kEntry <= directory.size(); at += kEntry) {
      const auto entry = std::span(directory).subspan(at, kEntry);
      std::string name(entry.begin(), entry.begin() + 8);
      if (!std::ranges::all_of(name, [](char c) { return c >= 0x20 && c < 0x7F; })) {
        return false;
      }
      name.erase(name.find_last_not_of(' ') + 1);
      if (name.empty()) {
        continue;
      }
      const auto start = le16(entry, 8), length = le16(entry, 10);
      const unsigned type = entry[12];
      if (length >= used_.size()) {
        return false; // another system's disk, kept from being written to by a file as long as the disk
      }
      if (start == 0) {
        label_ += label_.empty() ? name : " " + name;
        continue;
      }
      if (start < kDirectorySectors || ((type & 0x80) != 0) != (sector_ == 512)) {
        return false;
      }
      for (auto n = start; n < start + length && n < used_.size(); ++n) { // half a two-sided disk names more
        used_[n] = true;
      }
      constexpr std::array<std::string_view, 4> kKinds = {"", "machine code", "BASIC", "BASIC data"};
      FileEntry file;
      file.name = std::move(name);
      file.where = std::uint64_t{start} * sector_;
      file.size = std::uint64_t{length} * sector_;
      file.kind =
          (type & 0x7F) < kKinds.size() ? std::string(kKinds[type & 0x7F]) : std::format("type {}", type & 0x7F);
      files_.push_back(std::move(file));
    }
    return !files_.empty() || label_.empty(); // labels alone are how people named their CP/M disks
  }

  std::shared_ptr<const Source> source_;
  std::vector<FileEntry> files_;
  std::vector<bool> used_; // by sector
  std::string label_;
  std::size_t sector_ = 256;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_north_star_dos(std::shared_ptr<const Source> source) {
  auto files = std::make_unique<NorthStarDos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
