// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>

// ProDOS, the Apple II's and IIGS's (and SOS, the Apple III's): blocks of 512 bytes, folders, and files whose blocks
// are listed in index blocks when there is more than one. From Apple's ProDOS 8 Technical Reference Manual, appendix B,
// and the GS/OS manual's for files with a resource fork.

namespace vitrine::media {
namespace {

class ProDos : public FilingSystem {
public:
  explicit ProDos(std::shared_ptr<const Source> source) : source_(std::move(source)), head_(block(2)) {}

  [[nodiscard]] bool plausible() const {
    const auto blocks = le16(head_, 0x29);
    return le16(head_, 0) == 0 && head_[4] >> 4 == 0xF && (head_[4] & 15) != 0 && head_[0x23] == 0x27 &&
           head_[0x24] == 0x0D && blocks >= 16 && head_[5] >= 'A' && head_[5] <= 'Z';
  }

  [[nodiscard]] std::string name() const override { return "ProDOS"; }
  [[nodiscard]] std::string label() const override { return text(std::span(head_).subspan(4)); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    const std::uint64_t blocks = le16(head_, 0x29);
    const auto map = source_->bytes(std::uint64_t{le16(head_, 0x27)} * 512, static_cast<std::size_t>((blocks + 7) / 8));
    std::uint64_t free = 0;
    for (std::uint64_t b = 0; b < blocks; ++b) {
      free += map[static_cast<std::size_t>(b / 8)] >> (7 - b % 8) & 1;
    }
    return free * 512;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> out;
    std::set<std::uint64_t> seen;
    std::uint64_t at = folder == nullptr ? 2 : folder->where;
    bool first = true;
    while (at != 0 && seen.insert(at).second) {
      const auto b = block(at);
      for (std::size_t i = first ? 1 : 0; i < 13; ++i) {
        const auto e = std::span(b).subspan(4 + i * 39, 39);
        const int storage = e[0] >> 4;
        if (storage == 0 || storage > 0xD) {
          continue;
        }
        FileEntry f;
        f.name = text(e);
        f.folder = storage == 0xD;
        f.where = le16(e, 0x11);
        f.size = f.folder ? 0 : e[0x15] | le16(e, 0x16) << 8;
        f.more = static_cast<std::uint64_t>(storage);
        f.kind = f.folder ? "" : kind(e[0x10], le16(e, 0x1F));
        f.date = date(le32(e, 0x21));
        if ((e[0x1E] & 2) == 0) {
          f.attributes = "locked";
        }
        if (storage == 5) { // two forks, each as a file of its own
          const auto key = block(f.where);
          auto resource = f;
          fork(f, key, 0);
          fork(resource, key, 256);
          resource.name += ".rsrc";
          resource.kind = "resource fork";
          out.push_back(std::move(f));
          if (resource.size != 0) {
            out.push_back(std::move(resource));
          }
          continue;
        }
        out.push_back(std::move(f));
      }
      at = le16(b, 2);
      first = false;
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    if (file.more < 1 || file.more > 3) {
      data.problem = "it is stored in a way that isn't known";
      return data;
    }
    const auto size = std::min<std::uint64_t>(file.size, 1u << 24);
    data.bytes.resize(static_cast<std::size_t>(size));
    const auto master = file.more == 3 ? block(file.where) : std::vector<std::uint8_t>();
    std::vector<std::uint8_t> index;
    for (std::uint64_t n = 0; n * 512 < size; ++n) {
      std::uint64_t at = file.where;
      if (file.more >= 2) {
        if (n % 256 == 0) {
          const auto list = file.more == 2 ? (n == 0 ? file.where : 0) : entry(master, n / 256);
          index = list != 0 ? block(list) : std::vector<std::uint8_t>(512);
        }
        at = entry(index, n % 256);
      } else if (n > 0) {
        at = 0;
      }
      const auto part = std::span(data.bytes)
                            .subspan(static_cast<std::size_t>(n * 512),
                                     static_cast<std::size_t>(std::min<std::uint64_t>(512, size - n * 512)));
      if (at != 0 && !source_->read(at * 512, part)) { // 0: a hole, all zeros
        data.bad.push_back({n * 512, part.size()});
      }
    }
    return data;
  }

private:
  [[nodiscard]] std::vector<std::uint8_t> block(std::uint64_t n) const { return source_->bytes(n * 512, 512); }
  [[nodiscard]] static std::uint64_t entry(const std::vector<std::uint8_t>& index, std::uint64_t n) {
    return index[static_cast<std::size_t>(n)] | static_cast<std::uint64_t>(index[static_cast<std::size_t>(n) + 256])
                                                    << 8;
  }
  [[nodiscard]] static std::string text(std::span<const std::uint8_t> e) {
    std::string s;
    for (std::size_t i = 1; i <= (e[0] & 15u); ++i) {
      s += e[i] >= 0x20 && e[i] < 0x7F ? static_cast<char>(e[i]) : '?';
    }
    return s;
  }
  static void fork(FileEntry& f, const std::vector<std::uint8_t>& key, std::size_t at) {
    f.more = key[at];
    f.where = le16(key, at + 1);
    f.size = key[at + 5] | le16(key, at + 6) << 8;
  }
  [[nodiscard]] static std::string kind(int type, unsigned extra) {
    static const std::map<int, const char*> kKinds = {{0x00, "unknown"},
                                                      {0x01, "bad blocks"},
                                                      {0x04, "TXT"},
                                                      {0x06, "BIN"},
                                                      {0x19, "AppleWorks database"},
                                                      {0x1A, "AppleWorks words"},
                                                      {0x1B, "AppleWorks sheet"},
                                                      {0xB0, "source"},
                                                      {0xB3, "GS/OS application"},
                                                      {0xB5, "GS/OS command"},
                                                      {0xC0, "packed picture"},
                                                      {0xC1, "picture"},
                                                      {0xE0, "archive"},
                                                      {0xEF, "Pascal area"},
                                                      {0xFA, "Integer BASIC"},
                                                      {0xFC, "BAS"},
                                                      {0xFD, "VAR"},
                                                      {0xFE, "REL"},
                                                      {0xFF, "SYS"}};
    const auto it = kKinds.find(type);
    auto s = it != kKinds.end() ? std::string(it->second) : std::format("type ${:02X}", type);
    return type == 0x06 ? s + std::format(" A${:04X}", extra) : s;
  }
  [[nodiscard]] static std::string date(std::uint32_t v) {
    const unsigned day = v & 31, month = v >> 5 & 15, year = v >> 9 & 127, minute = v >> 16 & 63, hour = v >> 24 & 31;
    if (day == 0 || month == 0 || month > 12 || hour > 23 || minute > 59) {
      return {};
    }
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:00", year < 40 ? 2000 + year : 1900 + year, month, day, hour,
                       minute);
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> head_;
};

} // namespace

std::unique_ptr<FilingSystem> open_prodos(std::shared_ptr<const Source> source) {
  if (source->size() < 8 * 512) {
    return nullptr;
  }
  auto files = std::make_unique<ProDos>(source);
  if (files->plausible()) {
    return files;
  }
  if (source->size() >= 35 * 4096 && source->size() <= 50 * 4096) { // a 5.25-inch disk with its sectors in DOS's order
    files = std::make_unique<ProDos>(std::make_shared<AppleOrderSource>(source));
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
