// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

// The Camputers Lynx's own disks, laid out much as Unix has them: blocks of 256 bytes, and a table of numbered records
// of 32 bytes, each with a file's kind, its length and four blocks. The blocks have the file's bytes or, in a larger
// file, the numbers of 64 more each. Record 3 is the table itself. A folder is a file of names, 28 letters and a
// record's number. The blocks of a disk with two sides are all of the first side's, then all of the second's. Worked
// out from the disks in MAME's software list. (The Lynx's CP/M disks are cpm.cpp's.)

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 256, kRecord = 32, kName = 28, kPointers = 4;
constexpr std::size_t kTable = 4 * kBlock, kTableRecord = 3, kRootAt = 8, kBlocksAt = 12;
constexpr std::uint8_t kFolder = 0xFF;
constexpr std::uint64_t kTrack = 10 * 512, kTwoSides = 160 * kTrack;

class LynxDos : public FilingSystem {
public:
  explicit LynxDos(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    const auto first = source_->bytes(0, kBlock);
    root_ = le32(first, kRootAt);
    blocks_ = le32(first, kBlocksAt);
    if (blocks_ < 16 || blocks_ * kBlock > source_->size()) {
      return;
    }
    table_ = source_->bytes(kTable, (kTableRecord + 1) * kRecord);
    table_ = content(kTableRecord).bytes;
    good_ = table_.size() >= (root_ + std::size_t{1}) * kRecord && table_[root_ * kRecord] == kFolder &&
            !names(root_).empty();
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "Lynx disk"; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    return names(folder != nullptr ? static_cast<std::size_t>(folder->where) : root_);
  }
  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return content(static_cast<std::size_t>(file.where));
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(blocks_, "block");
    use.reserve(0, kTable / kBlock);
    std::set<std::uint64_t> seen; // a name may stand twice for one record
    check_folder(use, seen, nullptr, "");
    use.note_shared(faults, false);
  }

private:
  void check_folder(BlockUse& use, std::set<std::uint64_t>& seen, const FileEntry* folder,
                    const std::string& above) const {
    for (const FileEntry& file : list(folder)) {
      if (!seen.insert(file.where).second) {
        continue;
      }
      const auto path = above + file.name;
      for (const auto block : blocks_of(static_cast<std::size_t>(file.where))) {
        (void)use.claim(block, path);
      }
      if (file.folder) {
        check_folder(use, seen, &file, path + "/");
      }
    }
  }

  // The blocks of a record as far as its length goes, with those that list others.
  [[nodiscard]] std::vector<std::uint32_t> blocks_of(std::size_t record) const {
    std::vector<std::uint32_t> out;
    const auto at = record * kRecord;
    if (at + kRecord > table_.size()) {
      return out;
    }
    std::uint64_t left = le32(table_, at + 8);
    const bool indexed = (table_[at + 1] & 1) != 0;
    const auto add = [&](std::uint32_t block) {
      out.push_back(block);
      left -= std::min<std::uint64_t>(left, kBlock);
    };
    for (std::size_t p = 0; p < kPointers && left != 0; ++p) {
      const auto block = le32(table_, at + 16 + 4 * p);
      if (block >= blocks_) { // the file's reading says so
        break;
      }
      if (!indexed) {
        add(block);
        continue;
      }
      out.push_back(block);
      const auto index = source_->bytes(place(block), kBlock);
      for (std::size_t i = 0; i < kBlock && left != 0; i += 4) {
        add(le32(index, i));
      }
    }
    return out;
  }

  [[nodiscard]] std::vector<FileEntry> names(std::size_t record) const {
    std::vector<FileEntry> out;
    const auto d = content(record).bytes;
    for (std::size_t at = 0; at + kRecord <= d.size(); at += kRecord) {
      const std::size_t number = le16(d, at + 30);
      if (d[at] == 0 || number == 0 || (number + 1) * kRecord > table_.size()) {
        continue;
      }
      FileEntry f;
      for (std::size_t i = at; i < at + kName; ++i) {
        const auto c = d[i] & 0x7F; // a mark is in the first letter's top bit
        f.name += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", d[i]);
      }
      f.name.erase(f.name.find_last_not_of(' ') + 1);
      f.where = number;
      f.folder = table_[number * kRecord] == kFolder;
      if (f.name.empty() || (f.folder && (f.name == "." || f.name == ".."))) {
        continue;
      }
      f.size = f.folder ? 0 : le32(table_, number * kRecord + 8);
      out.push_back(std::move(f));
    }
    return out;
  }

  // Where a block is in the image, which has each cylinder's two tracks together.
  [[nodiscard]] std::uint64_t place(std::uint64_t block) const {
    const std::uint64_t at = block * kBlock, track = at / kTrack;
    return source_->size() != kTwoSides ? at : (track % 80 * 2 + track / 80) * kTrack + at % kTrack;
  }

  [[nodiscard]] FileData content(std::size_t record) const {
    FileData data;
    const auto at = record * kRecord;
    if (at + kRecord > table_.size()) {
      data.problem = "it has no record on the disk";
      return data;
    }
    const std::uint64_t size = le32(table_, at + 8);
    if (size > blocks_ * kBlock) {
      data.problem = "its length is more than the disk";
      return data;
    }
    const bool indexed = (table_[at + 1] & 1) != 0;
    const auto add = [&](std::uint32_t block) {
      const auto count = std::min<std::uint64_t>(kBlock, size - data.bytes.size());
      std::array<std::uint8_t, kBlock> bytes{};
      if (block >= blocks_ || !source_->read(place(block), bytes)) {
        data.bad.push_back({data.bytes.size(), count});
      }
      data.bytes.insert(data.bytes.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count));
    };
    for (std::size_t p = 0; p < kPointers && data.bytes.size() < size; ++p) {
      const auto block = le32(table_, at + 16 + 4 * p);
      if (block >= blocks_) {
        break;
      }
      if (!indexed) {
        add(block);
        continue;
      }
      const auto index = source_->bytes(place(block), kBlock);
      for (std::size_t i = 0; i < kBlock && data.bytes.size() < size; i += 4) {
        add(le32(index, i));
      }
    }
    if (data.bytes.size() < size) {
      data.problem = std::format("only {} of its {} bytes have a place on the disk", data.bytes.size(), size);
    }
    return data;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> table_;
  std::size_t root_ = 0;
  std::uint64_t blocks_ = 0;
  bool good_ = false;
};

} // namespace

std::unique_ptr<FilingSystem> open_lynx_dos(std::shared_ptr<const Source> source) {
  static constexpr std::string_view kMark = "Lynx disks, Copyright";
  const auto first = source->bytes(0, 64);
  if (std::ranges::search(first, kMark, {}, [](std::uint8_t c) { return static_cast<char>(c); }).empty()) {
    return nullptr;
  }
  auto files = std::make_unique<LynxDos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
