// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// Acorn's Disc Filing System, one side of a BBC Micro's, Electron's or Atom's disk: sectors of 256 bytes, the first two
// the catalogue of up to 31 files, each in one piece. From Acorn's Disc Filing System User Guide.

namespace vitrine::media {
namespace {

class AcornDfs : public FilingSystem {
public:
  explicit AcornDfs(std::shared_ptr<const Source> source) : source_(std::move(source)), c_(source_->bytes(0, 512)) {}

  [[nodiscard]] bool plausible(bool known) const {
    const std::uint64_t sectors = total();
    // it has no mark of its own, so all it says must fit: a side is 40 or 80 tracks, though an image may stop early
    if (c_[261] % 8 != 0 || (c_[261] == 0 && !known) || (c_[262] & 0xCC) != 0 || (sectors != 400 && sectors != 800) ||
        source_->size() % 256 != 0) {
      return false;
    }
    const auto title = std::span(c_).first(8);
    if (!std::ranges::all_of(title, [](std::uint8_t c) { return c == 0 || (c & 0x7F) >= 0x20; })) {
      return false;
    }
    std::uint64_t above = sectors; // the catalogue is in order of place, the last first
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      const auto start = place(i), length = (size(i) + 255) / 256;
      if (start < 2 || start + length > above) {
        return false;
      }
      above = length == 0 ? above : start;
      for (std::size_t n = 0; n < 8; ++n) {
        if ((c_[i + n] & 0x7F) < 0x20 || (c_[i + n] & 0x7F) == 0x7F) {
          return false;
        }
      }
    }
    return true;
  }

  [[nodiscard]] std::string name() const override { return "Acorn DFS"; }
  [[nodiscard]] std::string label() const override {
    std::string s;
    for (std::size_t i = 0; i < 12; ++i) {
      const auto c = static_cast<char>(c_[i < 8 ? i : 256 + i - 8] & 0x7F);
      if (c == 0) {
        break;
      }
      s += c;
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t used = 2;
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      used += (size(i) + 255) / 256;
    }
    return (total() - std::min(used, total())) * 256;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      FileEntry f;
      for (std::size_t n = 0; n < 7; ++n) {
        f.name += static_cast<char>(c_[i + n] & 0x7F);
      }
      f.name.erase(f.name.find_last_not_of(' ') + 1);
      if (const auto directory = static_cast<char>(c_[i + 7] & 0x7F); directory != '$') {
        f.name = std::string(1, directory) + "." + f.name;
      }
      f.attributes = (c_[i + 7] & 0x80) != 0 ? "locked" : "";
      f.size = size(i);
      f.where = place(i);
      const auto high = c_[256 + i + 6];
      const auto address = [&](std::size_t at, int shift) {
        const auto top = static_cast<unsigned>(high >> shift & 3);
        return (top == 3 ? 0xFF0000u : top << 16) | le16(c_, 256 + i + at); // the host's memory is FFxxxx
      };
      f.kind = std::format("load &{:X}, run &{:X}", address(0, 2), address(2, 6));
      out.push_back(std::move(f));
    }
    std::ranges::reverse(out); // as they were saved
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where * 256, file.size);
  }

private:
  [[nodiscard]] std::uint64_t total() const { return (c_[262] & 3u) << 8 | c_[263]; }
  [[nodiscard]] std::uint64_t size(std::size_t i) const {
    return (static_cast<std::uint64_t>(c_[256 + i + 6]) >> 4 & 3) << 16 | le16(c_, 256 + i + 4);
  }
  [[nodiscard]] std::uint64_t place(std::size_t i) const { return (c_[256 + i + 6] & 3u) << 8 | c_[256 + i + 7]; }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> c_; // the catalogue
};

} // namespace

std::unique_ptr<FilingSystem> open_acorn_dfs(std::shared_ptr<const Source> source, bool known) {
  if (source->size() < 512) {
    return nullptr;
  }
  auto files = std::make_unique<AcornDfs>(std::move(source));
  return files->plausible(known) ? std::move(files) : nullptr;
}

} // namespace vitrine::media
