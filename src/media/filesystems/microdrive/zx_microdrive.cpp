// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <map>
#include <stdexcept>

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
  explicit ZxMicrodrive(std::shared_ptr<const Source> source)
      : source_(std::move(source)), image_(source_->bytes(0, static_cast<std::size_t>(source_->size()))) {}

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
        free_.push_back(n);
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
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_.size() * kRecord; }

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

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    constexpr std::size_t kMostRecords = 256;
    const auto name = new_name(file.name, {});
    const bool printed = file.kind == "data"; // by PRINT #, not SAVE
    std::vector<std::uint8_t> data;
    if (!printed) {
      if (file.bytes.size() > 0xFFFF) {
        throw std::runtime_error("it is too large for a file of this machine's");
      }
      unsigned start = 32768, line = 0xFFFF;
      const bool basic = file.kind.starts_with("BASIC");
      if (basic) {
        start = 23813; // with the Interface 1's own variables before it
        (void)std::sscanf(file.kind.c_str(), "BASIC, line %u", &line);
      } else {
        (void)std::sscanf(file.kind.c_str(), "code %u", &start);
      }
      data.resize(kSaved);
      data[0] = basic ? 0 : 3;
      put_le16(data, 1, file.bytes.size());
      put_le16(data, 3, start);
      put_le16(data, 5, basic ? file.bytes.size() : 0xFFFF);
      put_le16(data, 7, line);
    }
    data.insert(data.end(), file.bytes.begin(), file.bytes.end());
    const auto records = std::max<std::size_t>((data.size() + kRecord - 1) / kRecord, 1);
    if (records > free_.size() || records > kMostRecords) {
      throw std::runtime_error("there isn't enough room on the cartridge");
    }
    // Every other one, as the machine leaves them, so that a record isn't missed while the one before is dealt with.
    auto free = free_;
    std::size_t next = 0;
    for (std::size_t n = 0; n < records; ++n) {
      const auto part = std::span(data).subspan(n * kRecord);
      const auto length = std::min(part.size(), kRecord);
      std::vector<std::uint8_t> s(kLength - kDescriptor);
      s[0] = static_cast<std::uint8_t>((n + 1 == records ? 2 : 0) | (printed ? 0 : 4));
      s[1] = static_cast<std::uint8_t>(n);
      put_le16(s, 2, length);
      std::ranges::copy(name, s.begin() + 4);
      s[14] = sum_of(std::span(s).first(14));
      std::ranges::copy(part.first(length), s.begin() + 15);
      s.back() = sum_of(std::span(s).subspan(15, kRecord));
      disk.write(*source_, free[next] * kLength + kDescriptor, s);
      free.erase(free.begin() + static_cast<std::ptrdiff_t>(next));
      next = free.empty() ? 0 : (next + 1) % free.size();
    }
    return shown(name);
  }

  // As ERASE leaves its records: of no length.
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    for (const auto n : sectors_of(at(file))) {
      disk.write(*source_, n * kLength + kDescriptor, std::array<std::uint8_t, 15>{});
    }
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    for (const auto n : sectors_of(at(file))) {
      const auto old = sector(n).subspan(kDescriptor, 15);
      std::vector<std::uint8_t> d(old.begin(), old.end());
      std::ranges::copy(name, d.begin() + 4);
      d[14] = sum_of(std::span(d).first(14));
      disk.write(*source_, n * kLength + kDescriptor, d);
    }
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto sectors = image_.size() / kLength;
    BlockUse use(sectors, "sector");
    for (const auto& [name, file] : files_) {
      const auto path = shown(name);
      std::uint64_t expected = 0;
      bool whole = true;
      for (const auto& [number, n] : file.records) {
        whole = whole && number == expected;
        expected = number + 1;
        (void)use.claim(n, path);
      }
      if (!whole || (file.count != 0 && file.count != expected)) {
        faults.add(path, "some of its records are missing"); // closing the gap would only hide it
      } else if (file.count == 0 && !file.records.empty()) {
        if (faults.add(path, "its last record is missing, or isn't marked as the last",
                       "the last one that is there is marked")) {
          const auto n = file.records.rbegin()->second;
          const auto now = sector(n).subspan(kDescriptor, kDescriptor);
          std::vector<std::uint8_t> d(now.begin(), now.end());
          d[0] |= 2;
          d[14] = sum_of(std::span(d).first(14));
          faults.disk().write(*source_, n * kLength + kDescriptor, d);
        }
      }
    }
    use.note_shared(faults, false);
  }

private:
  static constexpr std::size_t kName = 10;

  [[nodiscard]] static std::string shown(std::string_view name) {
    return text(std::span(reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
  }
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    auto name = plain_letters(wanted, "\"").substr(0, kName);
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    const auto shown = name;
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    name.resize(kName, ' ');
    return name;
  }
  // The name, all ten letters of it, of a file that list() gave.
  [[nodiscard]] const std::string& at(const FileEntry& file) const {
    if (file.where >= files_.size()) {
      throw std::runtime_error("that file isn't on the cartridge");
    }
    return std::next(files_.begin(), static_cast<std::ptrdiff_t>(file.where))->first;
  }
  // Every sector of that name: a file may have been saved more than once, for safety.
  [[nodiscard]] std::vector<std::size_t> sectors_of(const std::string& name) const {
    std::vector<std::size_t> out;
    for (std::size_t n = 0; n < image_.size() / kLength; ++n) {
      const auto s = sector(n);
      const auto d = s.subspan(kDescriptor, 15);
      if ((s[0] & 1) != 0 && std::ranges::equal(name, d.subspan(4, kName)) &&
          std::ranges::find(free_, n) == free_.end()) {
        out.push_back(n);
      }
    }
    return out;
  }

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

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> image_;
  std::map<std::string, File> files_;
  std::string label_;
  std::vector<std::size_t> free_; // sectors, in the order they pass
};

} // namespace

std::unique_ptr<FilingSystem> open_zx_cartridge(const std::shared_ptr<const Source>& source) {
  auto files = std::make_unique<ZxMicrodrive>(source);
  return files->open() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
