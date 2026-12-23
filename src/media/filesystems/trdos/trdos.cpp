// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <optional>
#include <stdexcept>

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

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    auto type = 'C';
    std::string_view wanted = file.name;
    if (wanted.size() > 2 && wanted[wanted.size() - 2] == '.') {
      type = upper(wanted.substr(wanted.size() - 1))[0];
      wanted.remove_suffix(2);
    } else if (file.kind.starts_with("BASIC")) {
      type = 'B';
    }
    const auto name = new_name(wanted, type, {});
    const auto need = (file.bytes.size() + 255) / 256;
    const std::size_t n = t_[kInfo + 0xE4];
    const auto free = le16(t_, kInfo + 0xE5);
    if (n >= 128) {
      throw std::runtime_error("a TR-DOS disk holds 128 files, and this one has them");
    }
    if (need > 255) {
      throw std::runtime_error("a TR-DOS file is 65,280 bytes at most");
    }
    if (need > free) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    auto t = t_;
    const auto e = std::span(t).subspan(n * 16, 16);
    const unsigned start = t[kInfo + 0xE2] * 16u + t[kInfo + 0xE1];
    std::ranges::copy(name, e.begin());
    unsigned first = 32768, length = static_cast<unsigned>(file.bytes.size());
    if (type == 'B') {
      first = length; // with its variables; how long the program alone is, it doesn't say
    } else if (file.kind.starts_with("CODE ")) {
      (void)std::sscanf(file.kind.c_str(), "CODE %u", &first);
    }
    put16(e, 9, first);
    put16(e, 11, length);
    e[13] = static_cast<std::uint8_t>(need);
    e[14] = static_cast<std::uint8_t>(start % 16);
    e[15] = static_cast<std::uint8_t>(start / 16);
    auto padded = file.bytes;
    padded.resize(need * 256);
    disk.write(*source_, start * 256ull, padded);
    const auto after = start + static_cast<unsigned>(need);
    t[kInfo + 0xE1] = static_cast<std::uint8_t>(after % 16);
    t[kInfo + 0xE2] = static_cast<std::uint8_t>(after / 16);
    t[kInfo + 0xE4] = static_cast<std::uint8_t>(n + 1);
    put16(t, kInfo + 0xE5, free - static_cast<unsigned>(need));
    disk.write(*source_, 0, t);
    return text(name);
  }

  // With what TR-DOS's own MOVE does: the files after it move up, and its room is free again.
  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto gone = find(file);
    auto t = t_;
    std::fill_n(t.begin(), 2048, std::uint8_t{0});
    unsigned at = 16, freed = 0; // from the second track
    std::size_t n = 0;
    for (std::size_t from = 0; from < 2048 && t_[from] != 0; from += 16) {
      const auto e = std::span(t_).subspan(from, 16);
      const unsigned size = e[13];
      if (from == gone || e[0] == 1) {
        freed += size;
        continue;
      }
      const auto data = source_->bytes((std::uint64_t{e[15]} * 16 + e[14]) * 256, std::size_t{size} * 256);
      disk.write(*source_, std::uint64_t{at} * 256, data);
      const auto to = std::span(t).subspan(n++ * 16, 16);
      std::ranges::copy(e, to.begin());
      to[14] = static_cast<std::uint8_t>(at % 16);
      to[15] = static_cast<std::uint8_t>(at / 16);
      at += size;
    }
    t[kInfo + 0xE1] = static_cast<std::uint8_t>(at % 16);
    t[kInfo + 0xE2] = static_cast<std::uint8_t>(at / 16);
    t[kInfo + 0xE4] = static_cast<std::uint8_t>(n);
    put16(t, kInfo + 0xE5, le16(t_, kInfo + 0xE5) + freed);
    t[kInfo + 0xF4] = 0; // deleted files that still take room
    disk.write(*source_, 0, t);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto at = find(file);
    auto type = static_cast<char>(t_[at + 8]);
    if (wanted.size() > 2 && wanted[wanted.size() - 2] == '.') {
      type = upper(wanted.substr(wanted.size() - 1))[0];
      wanted.remove_suffix(2);
    }
    const auto name = new_name(wanted, type, file.name);
    disk.write(*source_, at, name);
    return text(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const auto sectors = source_->size() / 256;
    BlockUse use(sectors, "sector");
    use.reserve(0, 16);
    unsigned entries = 0, deleted = 0;
    std::uint64_t end = 16; // where the next file goes
    for (std::size_t at = 0; at < 2048 && t_[at] != 0; at += 16) {
      ++entries;
      deleted += t_[at] == 1 ? 1 : 0;
      const auto path = text(at, 8) + "." + text(at + 8, 1);
      const std::uint64_t start = std::uint64_t{t_[at + 15]} * 16 + t_[at + 14], length = t_[at + 13];
      if (start + length > sectors) {
        const auto left = start < sectors ? sectors - start : 0;
        if (faults.add(path, "it goes on past the end of the disk", "its length is put right")) {
          faults.disk().write(*source_, at + 13, std::array{static_cast<std::uint8_t>(left)});
        }
        continue;
      }
      end = std::max(end, start + length);
      for (std::uint64_t n = 0; t_[at] != 1 && n < length; ++n) {
        (void)use.claim(start + n, path);
      }
    }
    use.note_shared(faults, false); // to delete one of the two would move every file after it
    if (faults.mended()) {
      return;
    }
    // The disk's own sector: what is in the catalogue, and where the next file goes. Its type says how many tracks
    // there are, but many disks have a few more.
    const auto next = std::uint64_t{t_[kInfo + 0xE2]} * 16 + t_[kInfo + 0xE1],
               free = std::uint64_t{le16(t_, kInfo + 0xE5)};
    const std::uint64_t usual = t_[kInfo + 0xE3] == 0x16 ? 2560 : t_[kInfo + 0xE3] == 0x19 ? 640 : 1280;
    auto t = t_;
    bool write = false;
    if (t_[kInfo + 0xE4] != entries || t_[kInfo + 0xF4] != deleted) {
      write = faults.add({},
                         std::format("it says it has {} files, {} of them deleted, but has {} and {}", t_[kInfo + 0xE4],
                                     t_[kInfo + 0xF4], entries, deleted),
                         "they are counted again");
      t[kInfo + 0xE4] = static_cast<std::uint8_t>(entries);
      t[kInfo + 0xF4] = static_cast<std::uint8_t>(deleted);
    }
    if (next < end) {
      write = faults.add({}, "the next file saved would go over one that is there", "it goes after the last") || write;
      t[kInfo + 0xE1] = static_cast<std::uint8_t>(end % 16);
      t[kInfo + 0xE2] = static_cast<std::uint8_t>(end / 16);
    }
    const auto from = std::max(next, end);
    if (from + free > std::max(usual, sectors)) {
      write = faults.add({}, "it says it has more room than there is", "the room is counted again") || write;
      put16(t, kInfo + 0xE5, static_cast<unsigned>(usual > from ? usual - from : 0));
    }
    if (write) {
      faults.disk().write(*source_, 0, t);
    }
  }

private:
  using Name = std::array<std::uint8_t, 9>; // eight letters and the type's

  static void put16(std::span<std::uint8_t> d, std::size_t at, unsigned v) {
    d[at] = static_cast<std::uint8_t>(v);
    d[at + 1] = static_cast<std::uint8_t>(v >> 8);
  }
  [[nodiscard]] static std::string text(const Name& name) {
    std::string s(name.begin(), name.begin() + 8);
    s.erase(s.find_last_not_of(' ') + 1);
    return s + "." + static_cast<char>(name[8]);
  }
  [[nodiscard]] Name new_name(std::string_view wanted, char type, std::string_view but) const {
    const auto plain = plain_letters(wanted, "\"");
    if (plain.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    Name name{};
    name.fill(' ');
    std::copy_n(plain.begin(), std::min<std::size_t>(plain.size(), 8), name.begin());
    name[8] = static_cast<std::uint8_t>(type);
    for (const auto& f : list(nullptr)) {
      if (f.name == text(name) && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  [[nodiscard]] std::size_t find(const FileEntry& file) const {
    for (std::size_t at = 0; at < 2048 && t_[at] != 0; at += 16) {
      if (t_[at] != 1 && text(at, 8) + "." + text(at + 8, 1) == file.name &&
          (std::uint64_t{t_[at + 15]} * 16 + t_[at + 14]) * 256 == file.where) {
        return at;
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't on it");
  }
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
