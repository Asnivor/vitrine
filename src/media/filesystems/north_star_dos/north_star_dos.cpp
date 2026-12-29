// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <format>
#include <stdexcept>

// North Star DOS: the directory fills the first four sectors, of 256 bytes in single density and 512 in double. Each
// entry is 16 bytes: an 8-letter name, the first sector, the length in sectors, a type, whose top bit says double density,
// and for a program its sectors in use (BASIC) or its address (machine code). Entries at sector 0 are labels, which people used to name their disks.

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
  [[nodiscard]] bool can_change() const override { return true; }

  // A file is one piece, and has whole sectors.
  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const std::string name = new_name(file.name, {});
    const std::size_t length = std::max<std::size_t>(1, (file.bytes.size() + sector_ - 1) / sector_);
    const auto start = free_run(used_, length);
    if (!start) {
      throw std::runtime_error(static_cast<std::size_t>(std::ranges::count(used_, false)) >= length
                                   ? "there is no piece of the disk large enough for it"
                                   : "there isn't enough room on the disk");
    }
    auto d = source_->bytes(0, kDirectorySectors * sector_);
    std::size_t at = 0;
    while (at < d.size() && !std::all_of(d.begin() + static_cast<std::ptrdiff_t>(at),
                                         d.begin() + static_cast<std::ptrdiff_t>(at + kName), is_blank)) {
      at += kEntry;
    }
    if (at >= d.size()) {
      throw std::runtime_error("the disk's directory is full");
    }

    constexpr unsigned kCode = 1, kBasic = 2, kBasicData = 3, kDouble = 0x80;
    const auto entry = std::span(d).subspan(at, kEntry);
    std::ranges::fill(entry, std::uint8_t{' '});
    std::ranges::copy(name, entry.begin());
    put_le16(entry, 8, *start);
    put_le16(entry, 10, length);
    unsigned type = 0, address = 0;
    if (std::sscanf(file.kind.c_str(), "machine code %x", &address) == 1) {
      type = kCode;
      put_le16(entry, 13, address);
    } else if (file.kind == "BASIC data") {
      type = kBasicData;
    } else if (file.kind == "BASIC") {
      type = kBasic;
      entry[13] = static_cast<std::uint8_t>(length);
    } else {
      (void)std::sscanf(file.kind.c_str(), "type %u", &type);
    }
    entry[12] = static_cast<std::uint8_t>((type & 0x7F) | (sector_ == 512 ? kDouble : 0));

    std::vector<std::uint8_t> data = file.bytes;
    data.resize(length * sector_);
    disk.write(*source_, *start * sector_, data);
    disk.write(*source_, 0, d);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const std::vector<std::uint8_t> blank(kEntry, ' ');
    disk.write(*source_, file.more, blank);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    std::string name = new_name(wanted, file.name);
    std::vector<std::uint8_t> field(name.begin(), name.end());
    field.resize(kName, ' ');
    disk.write(*source_, file.more, field);
    return name;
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
  static constexpr std::size_t kName = 8;

  static bool is_blank(std::uint8_t c) { return c == ' '; }

  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    std::string name;
    bool cut = false;
    for (const char c : wanted) {
      cut |= name.size() == kName;
      if (c > ' ' && c < 0x7F && c != ',' && name.size() < kName) { // a comma ends a name in its commands
        name.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
      }
    }
    if (name.empty()) {
      throw std::runtime_error("a name here needs a letter or a figure");
    }
    const std::string stem = name;
    for (int n = 2; name != but && std::ranges::any_of(files_, [&](const auto& file) { return file.name == name; });
         ++n) {
      if (!cut) {
        throw std::runtime_error("there is a file called \"" + name + "\" on it already");
      }
      const std::string number = std::to_string(n);
      name = stem.substr(0, kName - number.size()) + number;
    }
    return name;
  }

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
      if ((type & 0x7F) == 1) {
        file.kind += std::format(" {:04X}", le16(entry, 13));
      }
      file.more = at;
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
