// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <format>

// TR-DOS, the Beta 128's: sectors of 256 bytes, 16 to a track; the first track has a catalogue of 128 files, each in
// one piece, and a sector about the disk.

namespace vitrine::media {
namespace {

class TrDos : public FilingSystem {
public:
  explicit TrDos(std::shared_ptr<const Source> source) : source_(std::move(source)), t_(source_->bytes(0, 2304)) {}

  [[nodiscard]] bool plausible() const {
    return t_[kInfo + 0xE7] == 0x10 && t_[kInfo + 0xE3] >= 0x16 && t_[kInfo + 0xE3] <= 0x19 &&
           t_[kInfo + 0xE4] <= 128 && le16(t_, kInfo + 0xE5) <= source_->size() / 256;
  }

  [[nodiscard]] std::string name() const override { return "TR-DOS"; }
  [[nodiscard]] std::string label() const override { return text(kInfo + 0xF5, 8); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return std::uint64_t{le16(t_, kInfo + 0xE5)} * 256;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = 0; at < 2048 && t_[at] != 0; at += 16) {
      if (t_[at] == 1) {
        continue; // deleted
      }
      FileEntry f;
      const auto type = static_cast<char>(t_[at + 8]);
      const auto start = le16(t_, at + 9), length = le16(t_, at + 11);
      f.name = text(at, 8) + "." + text(at + 8, 1);
      f.where = (std::uint64_t{t_[at + 15]} * 16 + t_[at + 14]) * 256;
      const std::uint64_t room = std::uint64_t{t_[at + 13]} * 256;
      f.size = type == 'B' ? start : length; // a program's first number is its length with its variables
      if (f.size == 0 || f.size > room || room - f.size > 512) {
        f.size = room; // the numbers mean something else to whatever wrote it
      }
      switch (type) {
      case 'B':
        f.kind = "BASIC";
        break;
      case 'C':
        f.kind = std::format("CODE {},{}", start, length);
        break;
      case 'D':
        f.kind = "data";
        break;
      case '#':
        f.kind = "print file";
        break;
      default:
        break;
      }
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where, file.size);
  }

private:
  static constexpr std::size_t kInfo = 0x800;

  [[nodiscard]] std::string text(std::size_t at, std::size_t count) const {
    std::string s;
    for (std::size_t i = 0; i < count; ++i) {
      const auto c = t_[at + i];
      s += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> t_; // the catalogue and the disk's sector
};

} // namespace

std::unique_ptr<FilingSystem> open_trdos(std::shared_ptr<const Source> source) {
  if (source->size() < 4096) {
    return nullptr;
  }
  auto files = std::make_unique<TrDos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
