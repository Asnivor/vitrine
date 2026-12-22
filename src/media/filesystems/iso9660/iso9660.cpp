// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// A CD-ROM's filing system (ISO 9660, which is ECMA-119), with Joliet's long names where the disc has them.

namespace vitrine::media {
namespace {

constexpr std::uint64_t kSector = 2048;
constexpr std::uint64_t kLargestFolder = 16u << 20;

class Iso9660 : public FilingSystem {
public:
  explicit Iso9660(std::shared_ptr<const Source> source) : source_(std::move(source)) {
    for (std::uint64_t n = 16; n < 32; ++n) {
      const auto d = source_->bytes(n * kSector, kSector);
      if (!std::equal(d.begin() + 1, d.begin() + 6, "CD001") || d[0] == 255) {
        break;
      }
      // Joliet is a second description of the same disc, in UCS-2
      const bool joliet = d[0] == 2 && d[88] == '%' && d[89] == '/' && (d[90] == '@' || d[90] == 'C' || d[90] == 'E');
      if ((d[0] == 1 && root_ == 0) || joliet) {
        joliet_ = joliet;
        root_ = le32(d, 158);
        root_size_ = le32(d, 166);
        label_ = text(std::span(d).subspan(40, 32));
      }
    }
  }

  [[nodiscard]] bool found() const { return root_ != 0; }
  [[nodiscard]] std::string name() const override { return joliet_ ? "ISO 9660, Joliet" : "ISO 9660"; }
  [[nodiscard]] std::string label() const override { return label_; }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> out;
    bool continued = false;
    const auto size = std::min<std::uint64_t>(folder == nullptr ? root_size_ : folder->more, kLargestFolder);
    const auto d =
        source_->bytes((folder == nullptr ? root_ : folder->where) * kSector, static_cast<std::size_t>(size));
    for (std::size_t at = 0; at + 34 <= d.size();) {
      const std::size_t length = d[at];
      if (length == 0) { // a record never crosses into the next sector
        at = (at / kSector + 1) * kSector;
        continue;
      }
      if (length < 34 || at + length > d.size() || 33u + d[at + 32] > length) {
        break;
      }
      const auto r = std::span(d).subspan(at, length);
      at += length;
      if (r[32] == 1 && r[33] <= 1) {
        continue; // the folder itself, and the one above
      }
      FileEntry f;
      f.name = text(r.subspan(33, r[32]));
      f.name = f.name.substr(0, f.name.rfind(';')); // the version
      if (f.name.ends_with('.')) {
        f.name.pop_back();
      }
      f.folder = (r[25] & 2) != 0;
      f.where = le32(r, 2) + r[1];
      f.more = le32(r, 10);
      f.size = f.folder ? 0 : f.more;
      f.attributes = (r[25] & 1) != 0 ? "hidden" : "";
      if (r[19] >= 1 && r[19] <= 12) {
        f.date = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", 1900 + r[18], r[19], r[20], r[21], r[22], r[23]);
      }
      if (!out.empty() && continued && out.back().name == f.name) {
        out.back().size += f.size; // a file in several parts, one after another
      } else {
        out.push_back(std::move(f));
      }
      continued = (r[25] & 0x80) != 0;
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where * kSector, file.size);
  }

private:
  [[nodiscard]] std::string text(std::span<const std::uint8_t> d) const {
    std::string s;
    for (std::size_t i = 0; i < d.size(); ++i) {
      unsigned c = d[i];
      if (joliet_) {
        if (i + 1 >= d.size()) {
          break;
        }
        c = c << 8 | d[++i];
      }
      if (c == 0) {
        break;
      }
      if (c < 0x20 || (!joliet_ && c >= 0x7F)) {
        s += std::format("{{{:02X}}}", c); // Japanese discs have Shift JIS here, which isn't in the standard
      } else if (c < 0x80) {
        s += static_cast<char>(c);
      } else if (c < 0x800) {
        s += static_cast<char>(0xC0 | c >> 6);
        s += static_cast<char>(0x80 | (c & 0x3F));
      } else {
        s += static_cast<char>(0xE0 | c >> 12);
        s += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        s += static_cast<char>(0x80 | (c & 0x3F));
      }
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }

  std::shared_ptr<const Source> source_;
  bool joliet_ = false;
  std::uint64_t root_ = 0, root_size_ = 0;
  std::string label_;
};

} // namespace

std::unique_ptr<FilingSystem> open_iso9660(std::shared_ptr<const Source> source) {
  if (source->size() < 18 * kSector) {
    return nullptr;
  }
  auto files = std::make_unique<Iso9660>(std::move(source));
  return files->found() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
