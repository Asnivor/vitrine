// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>
#include <map>

// The ZX Interface 1's microdrive cartridges, as an .mdr image has them: up to 254 sectors, each a header, a record's
// descriptor and 512 bytes. A file is the records of one name, in order of number. From Ian Logan's Spectrum
// Microdrive Book and the ROM's own layout.

namespace vitrine::media {
namespace {

constexpr std::size_t kLength = 543; // 15 of the header, 15 of the descriptor, 512 of data and its check
constexpr std::size_t kDescriptor = 15, kData = 30, kRecord = 512;
constexpr std::size_t kSaved = 9; // what SAVE puts before a file: its sort, length, place, and two of BASIC's

std::string text(std::span<const std::uint8_t> bytes) {
  std::string s;
  for (const auto c : bytes) {
    s += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
  }
  s.erase(s.find_last_not_of(' ') + 1);
  return s;
}
std::uint8_t sum_of(std::span<const std::uint8_t> bytes) { // the sum, modulo 255
  unsigned sum = 0;
  for (const auto b : bytes) {
    sum = (sum + b) % 255;
  }
  return static_cast<std::uint8_t>(sum);
}

class ZxMicrodrive : public FilingSystem {
public:
  explicit ZxMicrodrive(const Source& source) : image_(source.bytes(0, static_cast<std::size_t>(source.size()))) {}

  bool open() {
    const auto sectors = image_.size() / kLength;
    if (sectors < 10 || sectors > 254 || image_.size() % kLength > 1) {
      return false;
    }
    std::size_t good = 0;
    for (std::size_t n = 0; n < sectors; ++n) {
      const auto s = sector(n);
      if ((s[0] & 1) == 0 || sum_of(s.first(14)) != s[14]) {
        continue;
      }
      ++good;
      if (label_.empty()) {
        label_ = text(s.subspan(4, 10));
      }
      const auto d = s.subspan(kDescriptor, 15);
      const bool last = (d[0] & 2) != 0;
      const std::size_t length = le16(d, 2);
      if ((length == 0 && !last) || length > kRecord || sum_of(d.first(14)) != d[14]) {
        ++free_;
        continue;
      }
      auto& file = files_[std::string(d.begin() + 4, d.begin() + 14)];
      file.records.emplace(d[1], n); // a file saved more than once for safety: the first copy
      file.printed = (d[0] & 4) == 0;
      if (last) {
        file.count = d[1] + std::size_t{1};
      }
    }
    return good * 2 > sectors;
  }

  [[nodiscard]] std::string name() const override { return "ZX Microdrive"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_ * kRecord; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    std::uint64_t at = 0;
    for (const auto& [name, file] : files_) {
      FileEntry f;
      f.name = text(std::span(reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
      f.where = at++;
      const auto whole = records(file).bytes;
      f.size = whole.size();
      if (file.printed) {
        f.kind = "data";
      } else if (whole.size() >= kSaved) {
        f.size = std::min<std::uint64_t>(le16(whole, 1), whole.size() - kSaved);
        const auto start = le16(whole, 3), line = le16(whole, 7);
        f.kind = whole[0] == 3   ? std::format("code {},{}", start, le16(whole, 1))
                 : whole[0] == 0 ? line < 0x4000 ? std::format("BASIC, line {}", line) : std::string("BASIC")
                                 : "array";
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& entry) const override {
    auto it = files_.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(entry.where, files_.size())));
    if (it == files_.end()) {
      return {{}, {}, "it isn't on the cartridge"};
    }
    auto out = records(it->second);
    if (!it->second.printed && out.bytes.size() >= kSaved) {
      out.bytes.erase(out.bytes.begin(), out.bytes.begin() + kSaved);
      if (out.bytes.size() < entry.size) {
        out.problem = "a record of it isn't there";
      }
      out.bytes.resize(static_cast<std::size_t>(entry.size));
    }
    return out;
  }

private:
  struct File {
    std::map<unsigned, std::size_t> records; // number, and the sector it is in
    std::size_t count = 0;                   // 0: its last record was never found
    bool printed = false;
  };

  [[nodiscard]] std::span<const std::uint8_t> sector(std::size_t n) const {
    return std::span(image_).subspan(n * kLength, kLength);
  }
  [[nodiscard]] FileData records(const File& file) const {
    FileData out;
    unsigned expected = 0;
    for (const auto& [number, n] : file.records) {
      if (number != expected) {
        out.problem = "a record of it isn't there";
        out.bad.push_back({out.bytes.size(), (number - expected) * kRecord});
        out.bytes.resize(out.bytes.size() + (number - expected) * kRecord);
      }
      const auto data = sector(n).subspan(kData, kRecord);
      if (sum_of(data) != sector(n)[kData + kRecord]) {
        out.bad.push_back({out.bytes.size(), kRecord});
      }
      const auto length = std::min<std::size_t>(le16(sector(n), kDescriptor + 2), kRecord);
      out.bytes.insert(out.bytes.end(), data.begin(), data.begin() + static_cast<std::ptrdiff_t>(length));
      expected = number + 1;
    }
    if (file.count != expected) {
      out.problem = "a record of it isn't there";
    }
    return out;
  }

  std::vector<std::uint8_t> image_;
  std::map<std::string, File> files_;
  std::string label_;
  std::uint64_t free_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_zx_cartridge(const std::shared_ptr<const Source>& source) {
  auto files = std::make_unique<ZxMicrodrive>(*source);
  return files->open() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
