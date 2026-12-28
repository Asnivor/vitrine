// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"
#include "media/volume/source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <stdexcept>

// The UCSD p-System: 512-byte blocks, a volume entry at block 2 and up to 77 file entries after it. Directory entries
// hold first and end blocks, file kind, a name and the bytes used in the last block. Apple II images may use the DOS
// 3.3 order of sectors.

namespace vitrine::media {
namespace {

constexpr std::size_t kBlock = 512, kEntry = 26;
constexpr unsigned kMostFiles = 77;
constexpr std::array<std::string_view, 8> kKinds = {"untyped", "bad blocks", "code", "text",
                                                    "info",    "data",       "graf", "foto"};

class UcsdPascal : public FilingSystem {
public:
  UcsdPascal(std::shared_ptr<const Source> source, bool big_endian)
      : source_(std::move(source)), big_endian_(big_endian), directory_(source_->bytes(2 * kBlock, 4 * kBlock)) {}

  [[nodiscard]] bool plausible() {
    if (directory_.size() != 4 * kBlock || word(0) != 0 || (word(2) != 6 && word(2) != 10) || word(4) != 0) {
      return false;
    }
    const unsigned name_length = directory_[6];
    if (name_length < 1 || name_length > 7 || !printable(7, name_length)) {
      return false;
    }
    total_ = word(14);
    file_count_ = word(16);
    if (total_ == 0 || total_ > source_->size() / kBlock || file_count_ > kMostFiles) {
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
      if ((last_bytes < 1 && end != first + 1) || last_bytes > kBlock) { // an empty file has a block all the same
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
    for (unsigned n = 1; n <= file_count_; ++n) {
      const std::size_t at = n * kEntry;
      const std::uint64_t first = word(at);
      const std::uint64_t end = word(at + 2);
      const unsigned kind = word(at + 4) & 0xF;
      FileEntry file;
      file.name = text(at + 7, directory_[at + 6]);
      file.where = first * kBlock;
      file.size = (end - first - 1) * kBlock + word(at + 22);
      file.kind = kKinds[kind];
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

  [[nodiscard]] bool can_change() const override { return true; }

  // A file is one piece, and the entries are in the order of their blocks.
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    if (file_count_ >= kMostFiles) {
      throw std::runtime_error("the disk holds 77 files, and it has them");
    }
    const auto need = std::max<std::size_t>((file.bytes.size() + kBlock - 1) / kBlock, 1);
    std::uint64_t start = word(2);
    unsigned n = 1;
    while (n <= file_count_ && word(n * kEntry) < start + need) {
      start = word(n++ * kEntry + 2);
    }
    if (start + need > total_) {
      throw std::runtime_error(free_bytes().value_or(0) >= need * kBlock
                                   ? "there is no piece of the disk large enough for it: Krunch puts the room together"
                                   : "there isn't enough room on the disk");
    }
    auto d = directory_;
    const auto at = static_cast<std::ptrdiff_t>(n * kEntry),
               end = static_cast<std::ptrdiff_t>((file_count_ + 1) * kEntry);
    std::copy_backward(d.begin() + at, d.begin() + end, d.begin() + end + static_cast<std::ptrdiff_t>(kEntry));
    const auto e = std::span(d).subspan(n * kEntry, kEntry);
    std::ranges::fill(e, std::uint8_t{0});
    put(e, 0, start);
    put(e, 2, start + need);
    put(e, 4, kind_of(name, file.kind));
    set_name(e, name);
    put(e, 22, file.bytes.empty() ? 0 : (file.bytes.size() - 1) % kBlock + 1);
    put(e, 24, date_of(file.date));
    put(d, 16, file_count_ + 1);
    auto data = file.bytes;
    data.resize(need * kBlock);
    disk.write(*source_, start * kBlock, data);
    disk.write(*source_, 2 * kBlock, d);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto d = directory_;
    const auto at = static_cast<std::ptrdiff_t>(find(file) * kEntry);
    const auto end = d.begin() + static_cast<std::ptrdiff_t>((file_count_ + 1) * kEntry);
    std::fill(std::copy(d.begin() + at + static_cast<std::ptrdiff_t>(kEntry), end, d.begin() + at), end,
              std::uint8_t{0});
    put(d, 16, file_count_ - 1);
    disk.write(*source_, 2 * kBlock, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    auto d = directory_;
    set_name(std::span(d).subspan(find(file) * kEntry, kEntry), name);
    disk.write(*source_, 2 * kBlock, d);
    return name;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto blocks = source_->size() / kBlock;
    const auto total = std::min<std::uint64_t>(total_, blocks);
    BlockUse use(total, "block");
    use.reserve(0, std::min<std::uint64_t>(6, total));

    unsigned found = 0;
    for (unsigned n = 1; n <= kMostFiles; ++n) {
      const std::size_t at = n * kEntry;
      if (at + kEntry > directory_.size()) {
        break;
      }
      const std::uint64_t first = word(at);
      const std::uint64_t end = word(at + 2);
      const unsigned kind = word(at + 4) & 0xF;
      const unsigned name_length = directory_[at + 6];
      if (first < 6 || end <= first || end > total_ || kind > 7 || name_length < 1 || name_length > 15 ||
          !printable(at + 7, name_length)) {
        continue;
      }
      ++found;
      const auto name = text(at + 7, name_length);
      std::uint64_t used_end = end;
      if (end > total) {
        used_end = std::max(first, total);
        if (faults.add(name, "it goes on past the end of the disk", "its length is put right")) {
          auto d = directory_;
          put(std::span(d).subspan(at, kEntry), 2, used_end);
          put(std::span(d).subspan(at, kEntry), 22, used_end == first ? 0 : kBlock);
          faults.disk().write(*source_, 2 * kBlock, d);
        }
      }
      for (std::uint64_t block = first; block < used_end; ++block) {
        (void)use.claim(block, name);
      }
    }
    use.note_shared(faults, false);
    if (!faults.found().empty()) { // what is free can't be told
      return;
    }

    if (file_count_ != found) {
      if (faults.add_minor({},
                           std::format("it says it has {} file{}, but the directory has {}", file_count_,
                                       file_count_ == 1 ? "" : "s", found),
                           "the files are counted again")) {
        auto d = directory_;
        put(d, 16, found);
        faults.disk().write(*source_, 2 * kBlock, d);
      }
    }
  }

private:
  [[nodiscard]] unsigned word(std::size_t at) const {
    return big_endian_ ? be16(directory_, at) : le16(directory_, at);
  }
  void put(std::span<std::uint8_t> d, std::size_t at, std::uint64_t v) const {
    if (big_endian_) {
      put_be16(d, at, v);
    } else {
      put_le16(d, at, v);
    }
  }
  [[nodiscard]] unsigned find(const FileEntry& file) const {
    for (unsigned n = 1; n <= file_count_; ++n) {
      if (word(n * kEntry) * kBlock == file.where) {
        return n;
      }
    }
    throw std::runtime_error("that file isn't on the disk");
  }
  static void set_name(std::span<std::uint8_t> e, std::string_view name) {
    e[6] = static_cast<std::uint8_t>(name.size());
    std::ranges::copy(name, e.begin() + 7);
  }
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    constexpr std::size_t kName = 15;
    auto shown = upper(plain_letters(wanted, "$=?,:#[]"));
    if (shown.size() > kName) { // its ending says what sort of file it is
      const auto [stem, ending] = split_name(shown);
      shown = ending.empty() || ending.size() > 4 ? shown.substr(0, kName)
                                                  : stem.substr(0, kName - 1 - ending.size()) + "." + ending;
    }
    if (shown.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return shown;
  }
  [[nodiscard]] static unsigned kind_of(std::string_view name, std::string_view kind) {
    constexpr unsigned kCode = 2, kData = 5;
    for (unsigned n = kCode; n < kKinds.size(); ++n) {
      if (kind == kKinds[n] || name.ends_with("." + upper(kKinds[n]))) {
        return n;
      }
    }
    return kData;
  }
  // "1983-05-01 ...", as a day of a year of two digits, of which 0 is none.
  [[nodiscard]] static unsigned date_of(const std::string& date) {
    unsigned year = 0, month = 0, day = 0;
    if (std::sscanf(date.c_str(), "%4u-%2u-%2u", &year, &month, &day) != 3 || year < 1970 || year > 2069 ||
        year % 100 == 0 || month < 1 || month > 12 || day < 1 || day > 31) {
      return 0;
    }
    return month | day << 4 | year % 100 << 9;
  }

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
