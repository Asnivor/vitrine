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
#include <set>
#include <stdexcept>

// Apple DOS 3.3: 35 or more tracks of 16 sectors of 256 bytes, a table of contents and the catalogue on track 17, and
// for each file a list of its sectors. From Beneath Apple DOS (Worth and Lechner). The Agat has the same on its 840K
// disks, with 160 tracks of 21 sectors.

namespace vitrine::media {
namespace {

class AppleDos : public FilingSystem {
public:
  explicit AppleDos(std::shared_ptr<const Source> source, std::uint64_t sectors = kAppleSectors)
      : source_(std::move(source)), sectors_(sectors), vtoc_(sector(17, 0)) {}

  [[nodiscard]] bool plausible() const {
    const bool tracks = is_agat() ? vtoc_[0x34] == 160 : vtoc_[0x34] >= 35 && vtoc_[0x34] <= 50;
    return vtoc_[1] == 17 && vtoc_[2] < sectors_ && vtoc_[0x27] == 122 && vtoc_[0x35] == sectors_ &&
           le16(vtoc_, 0x36) == 256 && tracks && score() > 0;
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

  [[nodiscard]] std::string name() const override { return is_agat() ? "Agat DOS" : "Apple DOS 3.3"; }
  [[nodiscard]] std::string label() const override { return std::format("volume {}", vtoc_[6]); }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    if (is_agat()) {
      return std::nullopt; // where it has the map of the tracks from 50 on isn't known
    }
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
          f.name += letter(s[at + 3 + i]);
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

  [[nodiscard]] bool can_change() const override { return !is_agat(); }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    std::string_view wanted = file.name;
    const auto extension = upper(split_name(wanted).second);
    // the types whose length is known to the byte say it before their contents
    unsigned address = 0x2000;
    int type = file.kind == "text" || (file.kind.empty() && (extension == "TXT" || extension == "TEXT")) ? 0
               : file.kind == "Integer BASIC"                                                            ? 1
               : file.kind == "Applesoft BASIC" || (file.kind.empty() && extension == "BAS")             ? 2
                                                                                                         : 4;
    if (file.kind.empty() && (extension == "BIN" || extension == "BAS" || type == 0)) {
      wanted.remove_suffix(extension.size() + 1);
    }
    (void)std::sscanf(file.kind.c_str(), "binary A$%X", &address);
    const auto name = new_name(wanted, {});
    std::vector<std::uint8_t> bytes;
    if (type != 0) {
      if (file.bytes.size() > 65535) {
        throw std::runtime_error("it is too large for a file of this machine's");
      }
      const auto length = static_cast<unsigned>(file.bytes.size());
      if (type == 4) {
        bytes = {static_cast<std::uint8_t>(address), static_cast<std::uint8_t>(address >> 8)};
      }
      bytes.push_back(static_cast<std::uint8_t>(length));
      bytes.push_back(static_cast<std::uint8_t>(length >> 8));
    }
    bytes.insert(bytes.end(), file.bytes.begin(), file.bytes.end());

    auto vtoc = vtoc_;
    const auto data = std::max<std::size_t>(1, (bytes.size() + 255) / 256), lists = (data + 121) / 122;
    std::vector<Place> places, listed;
    for (std::size_t i = 0; i < lists; ++i) {
      listed.push_back(take(vtoc));
    }
    for (std::size_t i = 0; i < data; ++i) {
      places.push_back(take(vtoc));
      std::array<std::uint8_t, 256> s{};
      std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(i * 256),
                  std::min<std::size_t>(256, bytes.size() - i * 256), s.begin());
      disk.write(*source_, place(places[i][0], places[i][1]), s);
    }
    for (std::size_t i = 0; i < lists; ++i) {
      std::array<std::uint8_t, 256> s{};
      if (i + 1 < lists) {
        s[1] = listed[i + 1][0];
        s[2] = listed[i + 1][1];
      }
      s[5] = static_cast<std::uint8_t>(i * 122);
      s[6] = static_cast<std::uint8_t>(i * 122 >> 8);
      for (std::size_t n = 0; n < 122 && i * 122 + n < data; ++n) {
        s[0x0C + n * 2] = places[i * 122 + n][0];
        s[0x0D + n * 2] = places[i * 122 + n][1];
      }
      disk.write(*source_, place(listed[i][0], listed[i][1]), s);
    }
    std::array<std::uint8_t, 35> e{};
    e[0] = listed[0][0];
    e[1] = listed[0][1];
    e[2] = static_cast<std::uint8_t>(type);
    std::ranges::copy(name, e.begin() + 3);
    e[33] = static_cast<std::uint8_t>(data + lists);
    e[34] = static_cast<std::uint8_t>((data + lists) >> 8);
    bool put = false;
    each_entry([&](std::uint64_t at, std::span<const std::uint8_t> old) {
      if (old[0] == 0 || old[0] == 0xFF) {
        disk.write(*source_, at, e);
        put = true;
      }
      return !put;
    });
    if (!put) {
      throw std::runtime_error("the disk's catalogue is full");
    }
    disk.write(*source_, place(17, 0), vtoc);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    auto vtoc = vtoc_;
    const auto free = [&](std::uint64_t track, std::uint64_t number) {
      if (track != 0 && valid(track, number)) {
        auto& b = vtoc[0x38 + 4 * static_cast<std::size_t>(track) + (number < 8 ? 1 : 0)];
        b = static_cast<std::uint8_t>(b | 1 << (number % 8));
      }
    };
    std::set<std::uint64_t> seen;
    for (auto t = file.where >> 8, n = file.where & 0xFF; t != 0 && valid(t, n) && seen.insert(t * 16 + n).second;) {
      const auto list = sector(t, n);
      free(t, n);
      for (std::size_t i = 0x0C; i < 256; i += 2) {
        free(list[i], list[i + 1]);
      }
      t = list[1];
      n = list[2];
    }
    const auto at = find(file);
    // as DOS does, which keeps the track in the name's last letter for those who want it back
    disk.write(*source_, at + 0x20, std::array{static_cast<std::uint8_t>(file.where >> 8)});
    disk.write(*source_, at, std::array<std::uint8_t, 1>{0xFF});
    disk.write(*source_, place(17, 0), vtoc);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    disk.write(*source_, find(file) + 3, name);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return !is_agat(); }

  void check(Faults& faults) const override {
    const std::uint64_t tracks = vtoc_[0x34];
    BlockUse use(tracks * 16, "sector");
    use.reserve(17 * 16);
    std::set<int> seen;
    for (int track = vtoc_[1], number = vtoc_[2]; track != 0;) {
      const auto t = static_cast<std::uint64_t>(track), n = static_cast<std::uint64_t>(number);
      if (!valid(t, n) || !seen.insert(track * 16 + number).second) {
        faults.add({}, "its catalogue isn't all there: files may be missing");
        break;
      }
      use.reserve(t * 16 + n);
      const auto s = sector(t, n);
      track = s[1];
      number = s[2];
    }
    each_entry([&](std::uint64_t, std::span<const std::uint8_t> e) {
      if (e[0] != 0 && e[0] != 0xFF) {
        Name name{};
        std::copy_n(e.begin() + 3, name.size(), name.begin());
        check_file(faults, use, e[0], e[1], shown(name));
      }
      return true;
    });
    use.note_shared(faults, true);
    if (faults.mended()) {
      return;
    }
    auto vtoc = vtoc_;
    const auto bit_of = [](std::uint64_t n) {
      return std::pair{static_cast<std::size_t>(0x38 + 4 * (n / 16) + (n % 16 < 8 ? 1 : 0)), 1 << (n % 8)};
    };
    // DOS itself is on the first three tracks and keeps the catalogue's: they are used, whatever has them
    const auto own = [&](std::uint64_t n) { return !use.taken(n) && (n / 16 < 3 || n / 16 == 17); };
    if (use.compare_map(faults, 0, tracks * 16, [&](std::uint64_t n) {
          const auto [at, bit] = bit_of(n);
          return own(n) || (vtoc_[at] & bit) != 0;
        })) {
      for (std::uint64_t n = 0; n < tracks * 16; ++n) {
        if (own(n)) {
          continue;
        }
        const auto [at, bit] = bit_of(n);
        vtoc[at] = static_cast<std::uint8_t>(use.taken(n) ? vtoc[at] & ~bit : vtoc[at] | bit);
      }
      faults.disk().write(*source_, place(17, 0), vtoc);
    }
  }

private:
  static constexpr std::uint64_t kAppleSectors = 16;

  [[nodiscard]] bool is_agat() const { return sectors_ != kAppleSectors; }
  // The Agat has Russian capitals in place of small letters.
  [[nodiscard]] std::string letter(std::uint8_t byte) const {
    constexpr std::array<std::string_view, 32> kRussian = {"Ю", "А", "Б", "Ц", "Д", "Е", "Ф", "Г", "Х", "И", "Й",
                                                           "К", "Л", "М", "Н", "О", "П", "Я", "Р", "С", "Т", "У",
                                                           "Ж", "В", "Ь", "Ы", "З", "Ш", "Э", "Щ", "Ч", "Ъ"};
    const auto c = static_cast<char>(byte & 0x7F);
    if (is_agat() && c >= 0x60) {
      return std::string(kRussian[static_cast<std::size_t>(c - 0x60)]);
    }
    return std::string(1, c >= 0x20 && c < 0x7F ? c : '?');
  }

  void check_file(Faults& faults, BlockUse& use, std::uint64_t track, std::uint64_t number,
                  const std::string& path) const {
    std::set<std::uint64_t> seen;
    std::uint64_t before = 0; // the list that led here
    if (valid(track, number) && use.is_own(track * 16 + number)) {
      (void)faults.add_minor(path, "it has nothing of its own: it was put in the catalogue for show", {});
      return;
    }
    while (track != 0) {
      if (!valid(track, number) || !seen.insert(track * 16 + number).second) {
        if (faults.add(path,
                       valid(track, number) ? "its list of sectors loops" : "its list of sectors leads off the disk",
                       before != 0 ? "the list ends there" : "")) {
          faults.disk().write(*source_, before + 1, std::array<std::uint8_t, 2>{});
        }
        return;
      }
      (void)use.claim(track * 16 + number, path);
      before = place(track, number);
      const auto list = sector(track, number);
      for (std::size_t i = 0x0C; i < 256; i += 2) {
        if (list[i] == 0 && list[i + 1] == 0) {
          continue;
        }
        if (valid(list[i], list[i + 1])) {
          (void)use.claim(list[i] * 16ull + list[i + 1], path);
        } else if (faults.add(path, "its list has a sector that is off the disk", "that part is left empty")) {
          faults.disk().write(*source_, before + i, std::array<std::uint8_t, 2>{});
        }
      }
      track = list[1];
      number = list[2];
    }
  }

  using Name = std::array<std::uint8_t, 30>;
  using Place = std::array<std::uint8_t, 2>; // a track and a sector

  [[nodiscard]] static std::string shown(const Name& name) {
    std::string s;
    for (const auto c : name) {
      s += static_cast<char>(c & 0x7F);
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }
  // It starts with a letter and has no comma.
  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    auto plain = upper(plain_letters(wanted, ","));
    if (plain.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (plain[0] < 'A' || plain[0] > 'Z') {
      plain.insert(0, "F");
    }
    Name name{};
    name.fill(' ' | 0x80);
    for (std::size_t i = 0; i < std::min<std::size_t>(plain.size(), 30); ++i) {
      name[i] = static_cast<std::uint8_t>(plain[i] | 0x80);
    }
    for (const auto& f : list(nullptr)) {
      if (f.name == shown(name) && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  // A free sector, from the catalogue's track outwards.
  [[nodiscard]] static Place take(std::vector<std::uint8_t>& vtoc) {
    for (int away = 1; away < 50; ++away) {
      for (const int track : {17 - away, 17 + away}) {
        if (track < 1 || track >= vtoc[0x34]) {
          continue;
        }
        for (int number = 15; number >= 0; --number) {
          auto& b = vtoc[0x38 + 4 * static_cast<std::size_t>(track) + (number < 8 ? 1u : 0u)];
          if ((b >> (number % 8) & 1) != 0) {
            b = static_cast<std::uint8_t>(b & ~(1 << (number % 8)));
            return {static_cast<std::uint8_t>(track), static_cast<std::uint8_t>(number)};
          }
        }
      }
    }
    throw std::runtime_error("there isn't enough room on the disk");
  }
  // Each place for a file in the catalogue, until `each` says no more.
  template <typename F>
  void each_entry(F&& each) const {
    std::set<int> seen;
    for (int track = vtoc_[1], number = vtoc_[2];
         track != 0 && valid(static_cast<std::uint64_t>(track), static_cast<std::uint64_t>(number)) &&
         seen.insert(track * 16 + number).second;) {
      const auto start = place(static_cast<std::uint64_t>(track), static_cast<std::uint64_t>(number));
      const auto s = source_->bytes(start, 256);
      for (std::size_t at = 0x0B; at + 35 <= 256; at += 35) {
        if (!each(start + at, std::span(s).subspan(at, 35))) {
          return;
        }
      }
      track = s[1];
      number = s[2];
    }
  }
  [[nodiscard]] std::uint64_t find(const FileEntry& file) const {
    std::optional<std::uint64_t> found;
    each_entry([&](std::uint64_t at, std::span<const std::uint8_t> e) {
      if (e[0] == file.where >> 8 && e[1] == (file.where & 0xFF)) {
        found = at;
      }
      return !found;
    });
    if (!found) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    return *found;
  }
  [[nodiscard]] bool valid(std::uint64_t track, std::uint64_t number) const {
    return track < std::max<std::uint64_t>(vtoc_[0x34], 18) && number < sectors_;
  }
  [[nodiscard]] std::uint64_t place(std::uint64_t track, std::uint64_t number) const {
    return (track * sectors_ + number) * 256;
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
           seen.insert(track * 256 + number).second) {
      out.push_back(sector(static_cast<std::uint64_t>(track), static_cast<std::uint64_t>(number)));
      track = out.back()[1];
      number = out.back()[2];
    }
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::uint64_t sectors_;
  std::vector<std::uint8_t> vtoc_;
};

} // namespace

std::unique_ptr<FilingSystem> open_apple_dos(std::shared_ptr<const Source> source) {
  constexpr std::uint64_t kAgatSectors = 21, kAgat = 160 * kAgatSectors * 256;
  if (source->size() >= kAgat && source->size() <= kAgat + 256) { // some have a comment at the end
    auto files = std::make_unique<AppleDos>(std::move(source), kAgatSectors);
    return files->plausible() ? std::move(files) : nullptr;
  }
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
