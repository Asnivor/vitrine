// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <set>

// HDOS's, Heath's system for the H8 and the H89: sectors of 256 bytes in groups of a few. Sector 9 is the label, which
// says where the directory and the table of groups are; a file is a chain of groups in that table. Worked out from the
// disks of HDOS 1.6, 2.0 and 3.0.

namespace vitrine::media {
namespace {

constexpr std::size_t kSector = 256;

// The label.
constexpr std::size_t kLabelSector = 9;
constexpr std::size_t kDirectoryAt = 3;
constexpr std::size_t kTableAt = 5;
constexpr std::size_t kGroupSizeAt = 7;
constexpr std::size_t kTextAt = 0x11;
constexpr std::size_t kTextLength = 60;

// The directory: blocks of two sectors, each with its entries, their length, its own number and the next one's.
constexpr std::size_t kDirectoryBlock = 2 * kSector;
constexpr std::size_t kEntries = 22;
constexpr std::size_t kEntryLength = 23;
constexpr std::size_t kEntryLengthAt = kEntries * kEntryLength + 1;
constexpr std::size_t kOwnNumberAt = kEntryLengthAt + 1;
constexpr std::size_t kNextNumberAt = kOwnNumberAt + 2;

// An entry.
constexpr std::size_t kNameLength = 8;
constexpr std::size_t kExtensionLength = 3;
constexpr std::size_t kFlagsAt = 14;
constexpr std::size_t kFirstGroupAt = 16;
constexpr std::size_t kLastSectorAt = 18; // of the last group, from 1
constexpr std::size_t kChangedAt = 21;
constexpr std::uint8_t kUnused = 0xFE; // or &FF, in place of a name

std::string text_of(std::span<const std::uint8_t> bytes) {
  std::string text;
  for (const std::uint8_t c : bytes) {
    if (c == 0) {
      break;
    }
    text += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
  }
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

std::string date_of(unsigned word) {
  constexpr unsigned kFirstYear = 1970;
  const unsigned day = word & 31;
  const unsigned month = word >> 5 & 15;
  return day == 0 || month < 1 || month > 12 ? std::string{}
                                             : std::format("{}-{:02}-{:02}", kFirstYear + (word >> 9), month, day);
}

std::string attributes_of(unsigned flags) {
  struct Flag {
    unsigned bit;
    const char* name;
  };
  constexpr std::array<Flag, 4> kFlags = {
      {{0x80, "system"}, {0x40, "locked"}, {0x20, "read-only"}, {0x10, "contiguous"}}};
  std::string text;
  for (const Flag& flag : kFlags) {
    if ((flags & flag.bit) != 0) {
      text += (text.empty() ? "" : ", ") + std::string(flag.name);
    }
  }
  return text;
}

class Hdos final : public FilingSystem {
public:
  explicit Hdos(std::shared_ptr<const Source> source) : source_(std::move(source)) { good_ = read_directory(); }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "HDOS"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    // the chain of free groups starts where group 0's would
    return chain(table_[0]).size() * group_size_ * kSector;
  }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    for (const std::uint8_t group : chain(static_cast<std::uint8_t>(file.where))) {
      const std::uint64_t left = file.size - data.bytes.size();
      const auto part = read_run(*source_, group * group_size_ * kSector, std::min(left, group_size_ * kSector));
      for (const Range& bad : part.bad) {
        data.bad.push_back({data.bytes.size() + bad.offset, bad.length});
      }
      data.bytes.insert(data.bytes.end(), part.bytes.begin(), part.bytes.end());
    }
    if (data.bytes.size() < file.size) {
      data.problem = "its end is past the end of the disk";
    }
    return data;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(table_.size(), "group");
    for (const FileEntry& file : files_) {
      const auto groups = chain(static_cast<std::uint8_t>(file.where));
      for (const std::uint8_t group : groups) {
        (void)use.claim(group, file.name);
      }
      if (!groups.empty() && table_[groups.back()] != 0) {
        faults.add(file.name, "its chain of groups has no end");
      } else if (groups.size() * group_size_ * kSector < file.size) {
        faults.add(file.name, "its chain of groups is shorter than its length");
      }
    }
    use.note_shared(faults, false);
    // the free groups are a chain of their own, whose first is in the table's first byte
    std::uint64_t both = 0;
    for (const std::uint8_t group : chain(table_[0])) {
      both += use.taken(group) ? 1 : 0;
    }
    if (both != 0) {
      faults.add({}, std::format("{} of files are in the list of free ones", use.count(both)));
    }
  }

private:
  // A file's groups. The table has the next group for each, and 0 for the last.
  [[nodiscard]] std::vector<std::uint8_t> chain(std::uint8_t group) const {
    std::vector<std::uint8_t> groups;
    std::set<std::uint8_t> seen;
    while (group != 0 && seen.insert(group).second) {
      groups.push_back(group);
      group = table_[group];
    }
    return groups;
  }

  // Whether all of it is as HDOS writes it.
  bool read_directory() {
    const auto label = source_->bytes(kLabelSector * kSector, kSector);
    const std::uint64_t sectors = source_->size() / kSector;
    group_size_ = label[kGroupSizeAt];
    const std::uint64_t table = le16(label, kTableAt);
    unsigned block = le16(label, kDirectoryAt);
    constexpr std::uint64_t kLargestGroup = 16;
    if (group_size_ == 0 || group_size_ > kLargestGroup || table <= kLabelSector || table >= sectors || block == 0) {
      return false;
    }
    label_ = text_of(std::span(label).subspan(kTextAt, kTextLength));
    table_ = source_->bytes(table * kSector, kSector);
    std::set<unsigned> seen;
    while (block != 0) {
      if (block + 1 >= sectors || !seen.insert(block).second) {
        return false;
      }
      const auto bytes = source_->bytes(block * std::uint64_t{kSector}, kDirectoryBlock);
      if (bytes[kEntryLengthAt] != kEntryLength || le16(bytes, kOwnNumberAt) != block) {
        return false;
      }
      for (std::size_t entry = 0; entry < kEntries; ++entry) {
        add_entry(std::span(bytes).subspan(entry * kEntryLength, kEntryLength));
      }
      block = le16(bytes, kNextNumberAt);
    }
    return true;
  }

  void add_entry(std::span<const std::uint8_t> entry) {
    if (entry[0] == 0 || entry[0] >= kUnused) {
      return;
    }
    FileEntry file;
    file.name = text_of(entry.first(kNameLength));
    const std::string extension = text_of(entry.subspan(kNameLength, kExtensionLength));
    if (!extension.empty()) {
      file.name += "." + extension;
    }
    file.where = entry[kFirstGroupAt];
    const std::size_t groups = chain(entry[kFirstGroupAt]).size();
    file.size = groups == 0 ? 0 : ((groups - 1) * group_size_ + entry[kLastSectorAt]) * kSector;
    file.date = date_of(le16(entry, kChangedAt));
    file.attributes = attributes_of(entry[kFlagsAt]);
    files_.push_back(std::move(file));
  }

  std::shared_ptr<const Source> source_;
  std::vector<FileEntry> files_;
  std::string label_;
  std::vector<std::uint8_t> table_;
  std::uint64_t group_size_ = 0; // sectors
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_hdos(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kLeast = 400 * kSector; // the smallest disk
  if (source->size() < kLeast) {
    return nullptr;
  }
  auto files = std::make_unique<Hdos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
