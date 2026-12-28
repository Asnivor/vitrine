// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

// RT-11's, DEC's system for the PDP-11, which the Soviet PDP-11s run under that name and as FODOS, RAFOS and TMOS:
// blocks of 512 bytes, a home block (block 1) that says where the directory is, and a directory of segments of two
// blocks each. A file is one run of blocks, and the directory has the runs in the disk's order, the free ones too. From
// DEC's "RT-11 Volume and File Formats Manual".

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 512;
constexpr std::size_t kSegment = 2 * kBlock;
constexpr std::size_t kSegmentHeader = 10;
constexpr std::size_t kEntry = 14; // and what a program has put after each
constexpr unsigned kMostSegments = 31;

// The home block.
constexpr std::size_t kDirectoryStart = 0724;
constexpr std::size_t kVolumeName = 0730;
constexpr std::size_t kNameLength = 12;

// An entry's first word.
constexpr unsigned kTentative = 0000400;
constexpr unsigned kEmpty = 0001000;
constexpr unsigned kPermanent = 0002000;
constexpr unsigned kEndOfSegment = 0004000;
constexpr unsigned kReadOnly = 0040000;
constexpr unsigned kProtected = 0100000;

// Three characters in a word, in base 40.
std::string radix_50(unsigned word) {
  constexpr std::string_view kCharacters = " ABCDEFGHIJKLMNOPQRSTUVWXYZ$.%0123456789";
  constexpr unsigned kBase = 40;
  if (word >= kBase * kBase * kBase) {
    return {};
  }
  return {kCharacters[word / (kBase * kBase)], kCharacters[word / kBase % kBase], kCharacters[word % kBase]};
}

std::string without_spaces(std::string text) {
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

// The month, the day, the year from 1972 and how many times 32 years to add.
std::string date_of(unsigned word) {
  const unsigned month = word >> 10 & 15;
  const unsigned day = word >> 5 & 31;
  const unsigned year = 1972 + (word & 31) + 32 * (word >> 14);
  return month < 1 || month > 12 || day == 0 ? std::string{} : std::format("{}-{:02}-{:02}", year, month, day);
}

// An RX01's disk, whose image has its sectors as they lie on the disk: 77 tracks of 26 sectors of 128 bytes. RT-11
// leaves out the first track, puts a file's next sector two further on, and starts each track six sectors later than
// the last.
class Rx01Source final : public Source {
public:
  static constexpr std::uint64_t kDisk = 77 * 26 * 128;

  explicit Rx01Source(std::shared_ptr<const Source> disk) : disk_(std::move(disk)) {}

  [[nodiscard]] std::uint64_t size() const override { return kDisk - kTrack * kSector; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    bool good = true;
    while (!out.empty()) {
      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), kSector - offset % kSector));
      if (offset < size()) {
        good = disk_->read(where(offset), out.first(count)) && good;
      } else {
        std::ranges::fill(out.first(count), std::uint8_t{0});
        good = false;
      }
      offset += count;
      out = out.subspan(count);
    }
    return good;
  }
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override {
    constexpr std::uint64_t kSkew = 6;
    const std::uint64_t track = offset / kSector / kTrack;
    const std::uint64_t index = offset / kSector % kTrack;
    const std::uint64_t place = 2 * index + (2 * index >= kTrack ? 1 : 0);
    return ((track + 1) * kTrack + (place + kSkew * track) % kTrack) * kSector + offset % kSector;
  }

private:
  static constexpr std::uint64_t kTrack = 26;
  static constexpr std::uint64_t kSector = 128;

  std::shared_ptr<const Source> disk_;
};

class Rt11 final : public FilingSystem {
public:
  explicit Rt11(std::shared_ptr<const Source> source) : source_(std::move(source)) { good_ = read_directory(); }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "RT-11"; }
  [[nodiscard]] std::string label() const override {
    std::string text;
    for (const auto c : source_->bytes(kBlock + kVolumeName, kNameLength)) {
      text += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
    return without_spaces(std::move(text));
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_ * kBlock; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return files_; }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto blocks = source_->size() / kBlock;
    BlockUse use(blocks, "block");
    use.reserve(0, 2);

    const auto start = le16(source_->bytes(kBlock, kBlock), kDirectoryStart);
    if (start >= 2 && start < blocks) {
      std::set<unsigned> seen;
      unsigned count = 0;
      for (unsigned number = 1; number != 0;) {
        if (!seen.insert(number).second) {
          break;
        }
        const auto segment = source_->bytes((start + 2 * std::uint64_t{number - 1}) * kBlock, kSegment);
        if (seen.size() == 1) {
          count = le16(segment, 0);
        }
        const unsigned next = le16(segment, 2);
        if (count == 0 || number > count || (start + 2 * std::uint64_t{count}) > blocks) {
          break;
        }
        use.reserve(start + 2 * std::uint64_t{number - 1}, 2);
        number = next;
      }
    }

    for (const auto& file : files_) {
      const auto where = file.where / kBlock;
      const auto length = (file.size + kBlock - 1) / kBlock;
      if (where + length > blocks) {
        const auto left = where < blocks ? blocks - where : 0;
        if (left != 0) {
          for (std::uint64_t block = 0; block < left; ++block) {
            (void)use.claim(where + block, file.name);
          }
        }
        faults.add(file.name, "it goes on past the end of the disk");
        continue;
      }
      for (std::uint64_t block = 0; block < length; ++block) {
        (void)use.claim(where + block, file.name);
      }
    }
    use.note_shared(faults, false);
  }

private:
  // Whether all of it is as RT-11 writes it.
  bool read_directory() {
    const std::uint64_t blocks = source_->size() / kBlock;
    const std::uint64_t start = le16(source_->bytes(kBlock, kBlock), kDirectoryStart);
    if (start < 2 || start >= blocks) {
      return false;
    }
    std::set<unsigned> seen;
    unsigned count = 0;
    for (unsigned number = 1; number != 0;) {
      const auto segment = source_->bytes((start + 2 * std::uint64_t{number - 1}) * kBlock, kSegment);
      const unsigned next = le16(segment, 2);
      const std::size_t entry = kEntry + le16(segment, 6);
      std::uint64_t block = le16(segment, 8);
      if (seen.empty()) {
        count = le16(segment, 0);
      }
      if (count == 0 || count > kMostSegments || number > count || !seen.insert(number).second || entry % 2 != 0 ||
          entry > kBlock || block < start + 2 * std::uint64_t{count} || block > blocks) {
        return false;
      }
      std::size_t at = kSegmentHeader;
      for (; at + 2 <= kSegment && (le16(segment, at) & kEndOfSegment) == 0; at += entry) {
        if (at + entry > kSegment || !add_entry(std::span(segment).subspan(at, kEntry), block)) {
          return false;
        }
      }
      if (at + 2 > kSegment) {
        return false; // no end
      }
      number = next;
    }
    return true;
  }

  // Adds the file, or the free room, that starts at `block`, and moves on to the next.
  bool add_entry(std::span<const std::uint8_t> entry, std::uint64_t& block) {
    const unsigned status = le16(entry, 0);
    const std::uint64_t length = le16(entry, 8);
    // An image may lack the disk's end, if nothing is there.
    constexpr std::uint64_t kLargest = 65536;
    if (block + length > kLargest) {
      return false;
    }
    switch (status & (kTentative | kEmpty | kPermanent)) {
    case kEmpty:
    case kTentative: // a file that was never closed: its room is free
      free_ += length;
      break;
    case kPermanent: {
      std::string stem;
      for (const std::size_t at : {std::size_t{2}, std::size_t{4}}) {
        stem += radix_50(le16(entry, at));
      }
      const std::string extension = without_spaces(radix_50(le16(entry, 6)));
      if (stem.size() != 6 || stem[0] == ' ' || block * kBlock >= source_->size()) {
        return false;
      }
      FileEntry file;
      file.name = without_spaces(std::move(stem));
      if (!extension.empty()) {
        file.name += "." + extension;
      }
      file.size = length * kBlock;
      file.where = block * kBlock;
      file.date = date_of(le16(entry, 12));
      file.attributes = (status & (kProtected | kReadOnly)) != 0 ? "protected" : "";
      files_.push_back(std::move(file));
      break;
    }
    default:
      return false;
    }
    block += length;
    return true;
  }

  std::shared_ptr<const Source> source_;
  std::vector<FileEntry> files_;
  std::uint64_t free_ = 0; // blocks
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_rt11(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kLeast = 8 * kBlock;
  if (source->size() < kLeast) {
    return nullptr;
  }
  if (source->size() == Rx01Source::kDisk) {
    source = std::make_shared<Rx01Source>(std::move(source));
  }
  auto files = std::make_unique<Rt11>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
