// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <iterator>
#include <memory>
#include <stdexcept>

// Acorn's Disc Filing System, one side of a BBC Micro's, Electron's or Atom's disk: sectors of 256 bytes, the first two
// the catalogue of up to 31 files, each in one piece. From Acorn's Disc Filing System User Guide. Watford Electronics'
// DFS takes 62: sectors 2 and 3 are a second catalogue, with eight bytes of AA where the title would be.

namespace vitrine::media {
namespace {

class AcornDfs : public FilingSystem {
public:
  explicit AcornDfs(std::shared_ptr<const Source> source) : AcornDfs(std::move(source), 0) {
    const auto mark = source_->bytes(512, 8);
    if (source_->size() >= 1024 && std::ranges::all_of(mark, [](std::uint8_t c) { return c == 0xAA; })) {
      auto second = std::unique_ptr<AcornDfs>(new AcornDfs(source_, 512));
      second->c_[262] = c_[262]; // the disc's size
      second->c_[263] = c_[263];
      if (second->plausible(true)) {
        second_ = std::move(second);
      }
    }
  }

  [[nodiscard]] bool plausible(bool known) const {
    const std::uint64_t sectors = total();
    // it has no mark of its own, so all it says must fit: a side is 40 or 80 tracks, though an image may stop early
    if (c_[261] % 8 != 0 || (c_[261] == 0 && !known) || (c_[262] & 0xCC) != 0 || (sectors != 400 && sectors != 800) ||
        source_->size() % 256 != 0) {
      return false;
    }
    const auto title = std::span(c_).first(8);
    const auto shown = [](std::uint8_t c) { return c == 0 || (c & 0x7F) >= 0x20 || c > 0x80; }; // the Atom's title in colour
    if (!std::ranges::all_of(title, shown)) {
      return false;
    }
    if (!known && !orderly()) { // a disc that is known to be one may be damaged
      return false;
    }
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      if (place(i) < 2) {
        return false;
      }
      for (std::size_t n = 0; n < 8; ++n) {
        if ((c_[i + n] & 0x7F) < 0x20 || (c_[i + n] & 0x7F) == 0x7F) {
          return false;
        }
      }
    }
    return true;
  }

  [[nodiscard]] std::string name() const override {
    return second_ != nullptr ? "Acorn DFS (Watford, 62 files)" : "Acorn DFS";
  }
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
    const auto used = 2 + files_sectors() + (second_ != nullptr ? 2 + second_->files_sectors() : 0);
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
    if (second_ != nullptr) {
      auto more = second_->list(nullptr);
      std::ranges::move(more, std::back_inserter(out));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    return read_run(*source_, file.where * 256, file.size);
  }

  [[nodiscard]] bool can_change() const override { return second_ == nullptr && orderly(); }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    if (c_[261] >= 31 * 8) {
      throw std::runtime_error("a DFS disc holds 31 files, and this one has them");
    }
    if (file.bytes.size() >= 1u << 18) {
      throw std::runtime_error("it is too large for a DFS disc");
    }
    // the first gap it fits: the catalogue has the files from the last on the disc to the first
    const std::uint64_t need = (file.bytes.size() + 255) / 256;
    std::uint64_t start = 2;
    std::size_t at = c_[261] + 8u; // where its entry goes
    for (; at > 8; at -= 8) {
      const auto next = place(at - 8);
      if (next >= start + need && next != start) {
        break;
      }
      start = std::max(start, next + (size(at - 8) + 255) / 256);
    }
    if (start + need > total()) {
      throw std::runtime_error("there is no gap on the disc that is long enough for it");
    }
    auto c = c_;
    for (const std::size_t half : {0, 256}) {
      std::copy_backward(c.begin() + static_cast<std::ptrdiff_t>(half + at),
                         c.begin() + static_cast<std::ptrdiff_t>(half + c_[261] + 8),
                         c.begin() + static_cast<std::ptrdiff_t>(half + c_[261] + 16));
    }
    std::ranges::copy(name, c.begin() + static_cast<std::ptrdiff_t>(at));
    unsigned load = 0, run = 0;
    (void)std::sscanf(file.kind.c_str(), "load &%X, run &%X", &load, &run);
    const auto length = static_cast<unsigned>(file.bytes.size());
    const auto put16 = [&](std::size_t to, unsigned v) {
      c[256 + at + to] = static_cast<std::uint8_t>(v);
      c[256 + at + to + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    put16(0, load);
    put16(2, run);
    put16(4, length);
    c[256 + at + 6] = static_cast<std::uint8_t>((run >> 16 & 3) << 6 | (length >> 16 & 3) << 4 | (load >> 16 & 3) << 2 |
                                                (start >> 8 & 3));
    c[256 + at + 7] = static_cast<std::uint8_t>(start);
    c[261] = static_cast<std::uint8_t>(c[261] + 8);
    auto padded = file.bytes;
    padded.resize(static_cast<std::size_t>(need) * 256);
    disk.write(*source_, start * 256, padded);
    save(disk, c);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto at = static_cast<std::ptrdiff_t>(find(file));
    auto c = c_;
    for (const std::ptrdiff_t half : {0, 256}) {
      std::copy(c.begin() + half + at + 8, c.begin() + half + c_[261] + 8, c.begin() + half + at);
      std::fill_n(c.begin() + half + c_[261], 8, std::uint8_t{0});
    }
    c[261] = static_cast<std::uint8_t>(c_[261] - 8);
    save(disk, c);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto at = find(file);
    auto name = new_name(wanted, file.name);
    name[7] = static_cast<std::uint8_t>(name[7] | (c_[at + 7] & 0x80));
    auto c = c_;
    std::ranges::copy(name, c.begin() + static_cast<std::ptrdiff_t>(at));
    save(disk, c);
    name[7] &= 0x7F;
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(total(), "sector");
    use.reserve(0, second_ != nullptr ? 4 : 2);
    check_half(faults, use, second_ == nullptr);
    if (second_ != nullptr) {
      second_->check_half(faults, use, false);
    }
    use.note_shared(faults, second_ == nullptr);
  }

private:
  // The catalogue is in order of place, the last first; each file ends before the next, and on the disc.
  [[nodiscard]] bool orderly() const {
    std::uint64_t above = total();
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      const auto start = place(i), length = (size(i) + 255) / 256;
      if (start + length > above) {
        return false;
      }
      above = length == 0 ? above : start;
    }
    return true;
  }
  [[nodiscard]] std::string name_at(std::size_t i) const {
    Name name{};
    std::transform(c_.begin() + static_cast<std::ptrdiff_t>(i), c_.begin() + static_cast<std::ptrdiff_t>(i + 8),
                   name.begin(), [](std::uint8_t c) { return static_cast<std::uint8_t>(c & 0x7F); });
    return shown(name);
  }
  // `mend`: whether it can be put right; Watford's two catalogues are only looked at.
  void check_half(Faults& faults, BlockUse& use, bool mend) const {
    struct Row {
      std::uint64_t start;
      std::array<std::uint8_t, 16> bytes; // from both sectors
    };
    std::vector<Row> rows;
    bool write = false;
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      const auto path = name_at(i);
      const auto start = place(i), length = (size(i) + 255) / 256;
      Row row{start, {}};
      std::copy_n(c_.begin() + static_cast<std::ptrdiff_t>(i), 8, row.bytes.begin());
      std::copy_n(c_.begin() + static_cast<std::ptrdiff_t>(256 + i), 8, row.bytes.begin() + 8);
      if (start + length > total()) {
        const auto left = start < total() ? (total() - start) * 256 : 0;
        if (faults.add(path, "it goes on past the end of the disc",
                       !mend       ? ""
                       : left != 0 ? "its length is put right"
                                   : "it is deleted, as there is nothing of it")) {
          write = true;
          if (left == 0) {
            continue;
          }
          row.bytes[12] = static_cast<std::uint8_t>(left);
          row.bytes[13] = static_cast<std::uint8_t>(left >> 8);
          row.bytes[14] = static_cast<std::uint8_t>((row.bytes[14] & 0xCF) | (left >> 16 & 3) << 4);
        }
      }
      for (std::uint64_t n = 0; n < length; ++n) {
        (void)use.claim(start + n, path);
      }
      rows.push_back(row);
    }
    if (!std::ranges::is_sorted(rows, std::ranges::greater{}, &Row::start)) {
      write = faults.add(
                  {}, "its catalogue isn't in the order of the files on the disc: a new file could be saved over one",
                  mend ? "it is put in order" : "") ||
              write;
      std::ranges::stable_sort(rows, std::ranges::greater{}, &Row::start);
    }
    if (!write) {
      return;
    }
    auto c = c_;
    std::fill(c.begin() + 8, c.begin() + 256, std::uint8_t{0});
    std::fill(c.begin() + 264, c.end(), std::uint8_t{0});
    for (std::size_t n = 0; n < rows.size(); ++n) {
      const auto at = static_cast<std::ptrdiff_t>(8 + n * 8);
      std::copy_n(rows[n].bytes.begin(), 8, c.begin() + at);
      std::copy_n(rows[n].bytes.begin() + 8, 8, c.begin() + 256 + at);
    }
    c[261] = static_cast<std::uint8_t>(rows.size() * 8);
    save(faults.disk(), c);
  }

  AcornDfs(std::shared_ptr<const Source> source, std::uint64_t catalogue)
      : source_(std::move(source)), c_(source_->bytes(catalogue, 512)) {}
  [[nodiscard]] std::uint64_t files_sectors() const {
    std::uint64_t used = 0;
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      used += (size(i) + 255) / 256;
    }
    return used;
  }

  using Name = std::array<std::uint8_t, 8>; // seven letters, and the directory's one

  [[nodiscard]] static std::string shown(const Name& name) {
    std::string s(name.begin(), name.begin() + 7);
    s.erase(s.find_last_not_of(' ') + 1);
    return name[7] == '$' ? s : std::string(1, static_cast<char>(name[7])) + "." + s;
  }
  // "HELLO", or "A.HELLO" for one in directory A. DFS takes no two that differ only in capitals.
  [[nodiscard]] Name new_name(std::string_view wanted, std::string_view but) const {
    Name name{};
    name.fill(' ');
    name[7] = '$';
    if (wanted.size() > 2 && wanted[1] == '.' && wanted[0] > ' ' && wanted[0] < 0x7F) {
      name[7] = static_cast<std::uint8_t>(wanted[0]);
      wanted.remove_prefix(2);
    }
    const auto plain = plain_letters(wanted, ".#*:\"");
    if (plain.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    std::copy_n(plain.begin(), std::min<std::size_t>(plain.size(), 7), name.begin());
    const auto own = shown(name);
    for (const auto& f : list(nullptr)) {
      if (upper(f.name) == upper(own) && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  [[nodiscard]] std::size_t find(const FileEntry& file) const {
    for (std::size_t i = 8; i <= c_[261]; i += 8) {
      Name name{};
      std::copy_n(c_.begin() + static_cast<std::ptrdiff_t>(i), 8, name.begin());
      std::ranges::transform(name, name.begin(), [](std::uint8_t c) { return static_cast<std::uint8_t>(c & 0x7F); });
      if (shown(name) == file.name && place(i) == file.where) {
        return i;
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't on it");
  }
  void save(EditSource& disk, std::vector<std::uint8_t>& c) const {
    // the disc's number of changes, in decimal: how the machine tells that it was changed
    const int n = (c[260] >> 4) * 10 + (c[260] & 15) + 1;
    c[260] = static_cast<std::uint8_t>(n / 10 % 10 << 4 | n % 10);
    disk.write(*source_, 0, c);
  }

  [[nodiscard]] std::uint64_t total() const { return (c_[262] & 3u) << 8 | c_[263]; }
  [[nodiscard]] std::uint64_t size(std::size_t i) const {
    return (static_cast<std::uint64_t>(c_[256 + i + 6]) >> 4 & 3) << 16 | le16(c_, 256 + i + 4);
  }
  [[nodiscard]] std::uint64_t place(std::size_t i) const { return (c_[256 + i + 6] & 3u) << 8 | c_[256 + i + 7]; }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> c_;      // the catalogue
  std::unique_ptr<AcornDfs> second_; // Watford's other one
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
