// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

// Apple DOS 3.3: 35 or more tracks of 16 sectors of 256 bytes, a table of contents and the catalogue on track 17, and
// for each file a list of its sectors. From Beneath Apple DOS (Worth and Lechner).

namespace vitrine::media {
namespace {

class AppleDos : public FilingSystem {
public:
  explicit AppleDos(std::shared_ptr<const Source> source) : source_(std::move(source)), vtoc_(sector(17, 0)) {}

  [[nodiscard]] bool plausible() const {
    return vtoc_[1] == 17 && vtoc_[2] < 16 && vtoc_[0x27] == 122 && vtoc_[0x35] == 16 && le16(vtoc_, 0x36) == 256 &&
           vtoc_[0x34] >= 35 && vtoc_[0x34] <= 50 && score() > 0;
  }

  // How well it hangs together. The table of contents and the first catalogue sector are in the same place in both
  // orders of sectors; the rest of the catalogue and the files' lists are only where they should be in the right one.
  // Below 1, it is a game that has put something else where the catalogue was.
  [[nodiscard]] int score() const {
    int score = static_cast<int>(catalogue().size());
    for (const auto& f : list(nullptr)) {
      const auto s = sector(f.where >> 8, f.where & 0xFF);
      const bool good = valid(f.where >> 8, f.where & 0xFF) && valid(s[1], s[2]) && s[0x0C] != 0 &&
                        valid(s[0x0C], s[0x0D]) && le16(s, 5) == 0;
      score += good ? 4 : -4;
    }
    return score;
  }

  [[nodiscard]] std::string name() const override { return "Apple DOS 3.3"; }
  [[nodiscard]] std::string label() const override { return std::format("volume {}", vtoc_[6]); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::size_t t = 0; t < vtoc_[0x34]; ++t) {
      for (unsigned bits = static_cast<unsigned>(vtoc_[0x38 + 4 * t]) << 8 | vtoc_[0x39 + 4 * t]; bits != 0;
           bits &= bits - 1) {
        free += 256;
      }
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    for (const auto& s : catalogue()) {
      for (std::size_t at = 0x0B; at + 35 <= 256; at += 35) {
        if (s[at] == 0) {
          break;
        }
        if (s[at] == 0xFF) {
          continue; // deleted
        }
        FileEntry f;
        for (std::size_t i = 0; i < 30; ++i) {
          const auto c = static_cast<char>(s[at + 3 + i] & 0x7F);
          f.name += c >= 0x20 && c < 0x7F ? c : '?';
        }
        f.name.erase(f.name.find_last_not_of(' ') + 1);
        f.where = static_cast<std::uint64_t>(s[at]) << 8 | s[at + 1];
        const int type = s[at + 2] & 0x7F;
        f.attributes = (s[at + 2] & 0x80) != 0 ? "locked" : "";
        f.size = std::uint64_t{le16(s, at + 33)} * 256;
        const auto first = first_sector(f.where);
        if (type == 4) { // the address and length are the first four bytes
          f.kind = std::format("binary A${:04X}", le16(first, 0));
          f.size = std::min<std::uint64_t>(le16(first, 2), f.size);
          f.more = 4;
        } else if (type == 1 || type == 2) {
          f.kind = type == 1 ? "Integer BASIC" : "Applesoft BASIC";
          f.size = std::min<std::uint64_t>(le16(first, 0), f.size);
          f.more = 2;
        } else {
          f.kind = type == 0    ? "text"
                   : type == 8  ? "type S"
                   : type == 16 ? "relocatable"
                                : std::format("type {}", type);
          f.size = f.size > 256 ? f.size - 256 : f.size; // its list of sectors is counted too
        }
        out.push_back(std::move(f));
      }
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto wanted = file.size + file.more;
    std::set<std::uint64_t> seen;
    auto track = file.where >> 8, number = file.where & 0xFF;
    while (track != 0 && data.bytes.size() < wanted) {
      if (!valid(track, number)) {
        data.problem = "its list of sectors is broken";
        break;
      }
      if (!seen.insert(track << 8 | number).second) {
        data.problem = "its list of sectors loops";
        break;
      }
      const auto list = sector(track, number);
      for (std::size_t i = 0x0C; i < 256 && data.bytes.size() < wanted; i += 2) {
        std::array<std::uint8_t, 256> s = {};
        if (list[i] != 0 || list[i + 1] != 0) { // else a hole, in a random-access file
          if (!valid(list[i], list[i + 1])) {
            data.problem = "its list of sectors is broken";
            break;
          }
          if (!source_->read(place(list[i], list[i + 1]), s)) {
            data.bad.push_back({data.bytes.size(), 256});
          }
        } else if (file.more == 0 &&
                   std::all_of(list.begin() + static_cast<std::ptrdiff_t>(i), list.end(),
                               [](std::uint8_t b) { return b == 0; }) &&
                   list[1] == 0) {
          track = 0;
          break; // a text file ends with its list
        }
        data.bytes.insert(data.bytes.end(), s.begin(), s.end());
      }
      if (track == 0 || !data.problem.empty()) {
        break;
      }
      track = list[1];
      number = list[2];
    }
    if (data.problem.empty() && file.more != 0 && data.bytes.size() < wanted) {
      data.problem = "its list of sectors ends before its length";
    }
    data.bytes.resize(static_cast<std::size_t>(std::min<std::uint64_t>(data.bytes.size(), wanted)));
    data.bytes.erase(data.bytes.begin(), data.bytes.begin() + static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(
                                                                  data.bytes.size(), file.more)));
    return data;
  }

private:
  [[nodiscard]] bool valid(std::uint64_t track, std::uint64_t number) const {
    return track < std::max<std::uint64_t>(vtoc_[0x34], 18) && number < 16;
  }
  [[nodiscard]] static std::uint64_t place(std::uint64_t track, std::uint64_t number) {
    return (track * 16 + number) * 256;
  }
  [[nodiscard]] std::vector<std::uint8_t> sector(std::uint64_t track, std::uint64_t number) const {
    return source_->bytes(place(track, number), 256);
  }
  [[nodiscard]] std::vector<std::uint8_t> first_sector(std::uint64_t list) const {
    const auto s = sector(list >> 8, list & 0xFF);
    return sector(s[0x0C], s[0x0D]);
  }
  [[nodiscard]] std::vector<std::vector<std::uint8_t>> catalogue() const {
    std::vector<std::vector<std::uint8_t>> out;
    std::set<int> seen;
    int track = vtoc_[1], number = vtoc_[2];
    while (track != 0 && valid(static_cast<std::uint64_t>(track), static_cast<std::uint64_t>(number)) &&
           seen.insert(track * 16 + number).second) {
      out.push_back(sector(static_cast<std::uint64_t>(track), static_cast<std::uint64_t>(number)));
      track = out.back()[1];
      number = out.back()[2];
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> vtoc_;
};

} // namespace

std::unique_ptr<FilingSystem> open_apple_dos(std::shared_ptr<const Source> source) {
  if (source->size() < 35 * 4096 || source->size() > 50 * 4096) {
    return nullptr;
  }
  // an image has the sectors as DOS numbers them (.do, .dsk), or as ProDOS does (.po)
  auto dos = std::make_unique<AppleDos>(source);
  auto prodos = std::make_unique<AppleDos>(std::make_shared<AppleOrderSource>(source));
  if (dos->plausible() && (!prodos->plausible() || dos->score() >= prodos->score())) {
    return dos;
  }
  if (prodos->plausible()) {
    return prodos;
  }
  return nullptr;
}

} // namespace vitrine::media
