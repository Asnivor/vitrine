// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"
#include "media/volume/source.h"

#include <algorithm>
#include <array>
#include <format>

// The UCSD p-System: 512-byte blocks, a volume entry at block 2 and up to 77 file entries after it. Directory entries
// hold first and end blocks, file kind, a name and the bytes used in the last block. Apple II images may use the DOS
// 3.3 order of sectors.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 512, kEntry = 26;

class UcsdPascal : public FilingSystem {
public:
  UcsdPascal(std::shared_ptr<const Source> source, bool big_endian)
      : source_(std::move(source)), big_endian_(big_endian), directory_(source_->bytes(2 * kBlock, 4 * kBlock)) {}

  [[nodiscard]] bool plausible() {
    const auto word = [&](std::size_t at) { return big_endian_ ? be16(directory_, at) : le16(directory_, at); };
    if (directory_.size() != 4 * kBlock || word(0) != 0 || (word(2) != 6 && word(2) != 10) || word(4) != 0) {
      return false;
    }
    const unsigned name_length = directory_[6];
    if (name_length < 1 || name_length > 7 || !printable(7, name_length)) {
      return false;
    }
    total_ = word(14);
    file_count_ = word(16);
    if (total_ == 0 || total_ > source_->size() / kBlock || file_count_ > 77) {
      return false;
    }
    std::uint64_t previous_end = word(2);
    allocated_ = previous_end;
    for (unsigned n = 1; n <= file_count_; ++n) {
      const std::size_t at = n * kEntry;
      if (at + kEntry > directory_.size()) {
        return false;
      }
      const std::uint64_t first = word(at);
      const std::uint64_t end = word(at + 2);
      const unsigned kind = word(at + 4) & 0xF;
      const unsigned name_length_file = directory_[at + 6];
      if (first < previous_end || end <= first || end > total_ || kind > 7 || name_length_file < 1 ||
          name_length_file > 15 || !printable(at + 7, name_length_file)) {
        return false;
      }
      const unsigned last_bytes = word(at + 22);
      if (last_bytes < 1 || last_bytes > kBlock) {
        return false;
      }
      const unsigned date = word(at + 24);
      if (date != 0) {
        const unsigned month = date & 0xF;
        const unsigned day = date >> 4 & 0x1F;
        const unsigned year = (date >> 9) & 0x7F;
        if (month < 1 || month > 12 || day < 1 || day > 31 || year == 0) {
          return false;
        }
      }
      allocated_ += end - first;
      previous_end = end;
    }
    return true;
  }

  [[nodiscard]] std::string name() const override { return "UCSD p-System"; }
  [[nodiscard]] std::string label() const override {
    const unsigned length = directory_[6];
    return text(7, length);
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    if (allocated_ > total_) {
      return 0;
    }
    return (total_ - allocated_) * kBlock;
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    const auto word = [&](std::size_t at) { return big_endian_ ? be16(directory_, at) : le16(directory_, at); };
    for (unsigned n = 1; n <= file_count_; ++n) {
      const std::size_t at = n * kEntry;
      const std::uint64_t first = word(at);
      const std::uint64_t end = word(at + 2);
      const unsigned kind = word(at + 4) & 0xF;
      FileEntry file;
      file.name = text(at + 7, directory_[at + 6]);
      file.where = first * kBlock;
      file.size = (end - first - 1) * kBlock + word(at + 22);
      constexpr std::array<std::string_view, 8> kinds = {"untyped", "bad blocks", "code", "text",
                                                         "info",    "data",       "graf", "foto"};
      file.kind = kinds[kind];
      const unsigned date = word(at + 24);
      if (date != 0) {
        const unsigned month = date & 0xF;
        const unsigned day = date >> 4 & 0x1F;
        unsigned year = date >> 9 & 0x7F;
        year += year < 70 ? 2000 : 1900;
        file.date = std::format("{}-{:02}-{:02}", year, month, day);
      }
      out.push_back(std::move(file));
    }
    return out;
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }

private:
  [[nodiscard]] bool printable(std::size_t at, std::size_t length) const {
    if (at + length > directory_.size()) {
      return false;
    }
    return std::ranges::all_of(directory_.begin() + static_cast<std::ptrdiff_t>(at),
                               directory_.begin() + static_cast<std::ptrdiff_t>(at + length),
                               [](std::uint8_t c) { return c >= 0x20 && c < 0x7F; });
  }
  [[nodiscard]] std::string text(std::size_t at, std::size_t length) const {
    return std::string(directory_.begin() + static_cast<std::ptrdiff_t>(at),
                       directory_.begin() + static_cast<std::ptrdiff_t>(at + length));
  }

  std::shared_ptr<const Source> source_;
  bool big_endian_;
  std::vector<std::uint8_t> directory_;
  std::uint64_t total_ = 0, allocated_ = 0;
  unsigned file_count_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_ucsd_pascal(std::shared_ptr<const Source> source) {
  if (source->size() < 8 * kBlock) {
    return nullptr;
  }
  for (const bool big_endian : {false, true}) {
    auto files = std::make_unique<UcsdPascal>(source, big_endian);
    if (files->plausible()) {
      return files;
    }
  }
  if (source->size() >= 35 * 4096 && source->size() <= 50 * 4096) {
    auto apple = std::make_shared<AppleOrderSource>(source);
    for (const bool big_endian : {false, true}) {
      auto files = std::make_unique<UcsdPascal>(apple, big_endian);
      if (files->plausible()) {
        return files;
      }
    }
  }
  return nullptr;
}

} // namespace vitrine::media
