// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <format>
#include <set>
#include <span>
#include <stdexcept>

// Sega's Disk BASIC for the SF-7000: a 3-inch disk of 160 KB in blocks of 1 KB. Track 20 has the directory, entries of
// 16 bytes with a name, a full stop, an extension and the first block; and after it a table with a byte for each block:
// the next one, or C1 to C4 for the last, with that many sectors of 256 bytes in use. FE is a block that no file may
// have, FF a free one. A file's length is known only to the sector. Worked out from the discs in MAME's software list.

namespace vitrine::media {
namespace {

constexpr std::size_t kSize = 163840, kSector = 256, kBlock = 1024, kBlocks = kSize / kBlock;
constexpr std::size_t kDirectory = 20 * 16 * kSector, kTable = 0xC00, kEntry = 16;

class SegaDos : public FilingSystem {
public:
  explicit SegaDos(std::shared_ptr<const Source> source)
      : source_(std::move(source)), track_(source_->bytes(kDirectory, 16 * kSector)) {}

  [[nodiscard]] bool plausible() const {
    const auto table = std::span(track_).subspan(kTable, kBlocks);
    // the directory's own blocks are kept from files
    if (!std::ranges::all_of(table.subspan(kDirectory / kBlock, 4), [](auto b) { return b == 0xFE; }) ||
        !std::ranges::all_of(table, [](auto b) { return b < kBlocks || (b >= 0xC0 && b <= 0xC4) || b >= 0xFE; })) {
      return false;
    }
    const auto files = list();
    bool blank = true; // a new disk
    for (std::size_t at = 0; at < kTable; at += kEntry) {
      blank = blank && (track_[at] == 0 || track_[at] == 0xFF);
    }
    return files.empty() ? blank : std::ranges::all_of(files, [](const auto& f) { return f.size != 0; });
  }
  [[nodiscard]] std::string name() const override { return "Sega Disk BASIC (SF-7000)"; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return static_cast<std::uint64_t>(std::ranges::count(std::span(track_).subspan(kTable, kBlocks), 0xFF)) * kBlock;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    for (std::size_t at = 0; at < kTable; at += kEntry) {
      const auto e = std::span(track_).subspan(at, kEntry);
      if (e[0] < 0x20 || e[0] == 0xFF || e[8] != '.' || e[12] >= kBlocks) {
        continue;
      }
      FileEntry f;
      f.name = text(e.first(8));
      if (const auto extension = text(e.subspan(9, 3)); !extension.empty()) {
        f.name += "." + extension;
      }
      f.where = e[12];
      f.size = sectors(e[12]).size() * kSector;
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    for (const auto s : sectors(static_cast<std::size_t>(file.where))) {
      const auto at = data.bytes.size();
      data.bytes.resize(at + kSector);
      if (!source_->read(s * kSector, std::span(data.bytes).subspan(at))) {
        data.bad.push_back({at, kSector});
      }
    }
    if (data.bytes.empty()) {
      data.problem = "its chain of blocks has no end";
    }
    return data;
  }

  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto [stem_text, extension_text] = split_name(file.name);
    auto stem = upper(plain_letters(stem_text, "/.:"));
    auto extension = upper(plain_letters(extension_text, "/.:"));
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (stem.size() > 8) {
      throw std::runtime_error("a Sega Disk BASIC name has 8 letters at most");
    }
    if (extension.size() > 3) {
      throw std::runtime_error("a Sega Disk BASIC extension has 3 letters at most");
    }
    stem.resize(8, ' ');
    extension.resize(3, ' ');
    const auto name = shown(stem, extension);
    for (const auto& old : list()) {
      if (old.name == name) {
        throw std::runtime_error("there is a file called \"" + name + "\" on it already");
      }
    }
    if (file.bytes.size() > kBlocks * kBlock) {
      throw std::runtime_error("a Sega Disk BASIC file is 163,840 bytes at most");
    }

    const std::size_t sectors_needed = std::max<std::size_t>(1, (file.bytes.size() + kSector - 1) / kSector);
    if (sectors_needed > kBlocks * kBlock / kSector) {
      throw std::runtime_error("a Sega Disk BASIC file is 163,840 bytes at most");
    }
    const std::size_t blocks_needed = (sectors_needed + 3) / 4;
    auto table = std::vector<std::uint8_t>(track_.begin() + static_cast<std::ptrdiff_t>(kTable),
                                           track_.begin() + static_cast<std::ptrdiff_t>(kTable + kBlocks));
    std::vector<std::size_t> blocks;
    for (std::size_t block = 0; block < kBlocks && blocks.size() < blocks_needed; ++block) {
      if (table[block] == 0xFF) {
        blocks.push_back(block);
        table[block] = 0xC0;
      }
    }
    if (blocks.size() != blocks_needed) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    std::size_t slot = kTable;
    for (std::size_t at = 0; at < kTable; at += kEntry) {
      if (track_[at] == 0 || track_[at] == 0xFF) {
        slot = at;
        break;
      }
      slot = kTable;
    }
    if (slot == kTable) {
      throw std::runtime_error("the disk's directory is full");
    }

    for (std::size_t n = 0; n < blocks.size(); ++n) {
      const std::size_t last_sectors = sectors_needed - std::min(sectors_needed, n * 4);
      table[blocks[n]] = n + 1 < blocks.size()
                             ? static_cast<std::uint8_t>(blocks[n + 1])
                             : static_cast<std::uint8_t>(0xC0 + (last_sectors > 4 ? 4 : last_sectors));
    }

    auto d = track_;
    auto e = std::span(d).subspan(slot, kEntry);
    std::ranges::fill(e, std::uint8_t{0});
    std::ranges::copy(stem, e.begin());
    e[8] = '.';
    std::ranges::copy(extension, e.begin() + 9);
    e[12] = static_cast<std::uint8_t>(blocks.front());

    std::vector<std::uint8_t> data(blocks.size() * kBlock);
    std::ranges::copy(file.bytes, data.begin());
    for (std::size_t n = 0; n < blocks.size(); ++n) {
      disk.write(*source_, blocks[n] * kBlock, std::span(data).subspan(n * kBlock, kBlock));
    }
    std::ranges::copy(table, d.begin() + static_cast<std::ptrdiff_t>(kTable));
    disk.write(*source_, kDirectory, d);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto at = find(file);
    auto d = track_;
    std::set<std::size_t> seen;
    std::size_t block = static_cast<std::size_t>(file.where);
    while (block < kBlocks) {
      if (!seen.insert(block).second) {
        throw std::runtime_error("the file's chain of blocks loops, so deleting it isn't safe");
      }
      d[kTable + block] = 0xFF;
      const auto next = track_[kTable + block];
      if (next >= 0xC0 && next <= 0xC4) {
        break;
      }
      if (next >= kBlocks) {
        throw std::runtime_error("the file's chain of blocks is damaged, so deleting it isn't safe");
      }
      block = next;
    }
    if (block >= kBlocks) {
      throw std::runtime_error("the file's chain of blocks is damaged, so deleting it isn't safe");
    }
    std::ranges::fill(std::span(d).subspan(at, kEntry), std::uint8_t{0});
    disk.write(*source_, kDirectory, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto [stem_text, extension_text] = split_name(wanted);
    auto stem = upper(plain_letters(stem_text, "/.:"));
    auto extension = upper(plain_letters(extension_text, "/.:"));
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (stem.size() > 8) {
      throw std::runtime_error("a Sega Disk BASIC name has 8 letters at most");
    }
    if (extension.size() > 3) {
      throw std::runtime_error("a Sega Disk BASIC extension has 3 letters at most");
    }
    stem.resize(8, ' ');
    extension.resize(3, ' ');
    const auto name = shown(stem, extension);
    for (const auto& old : list()) {
      if (old.name == name && old.name != file.name) {
        throw std::runtime_error("there is a file called \"" + name + "\" on it already");
      }
    }
    auto d = track_;
    const auto at = find(file);
    auto e = std::span(d).subspan(at, kEntry);
    std::ranges::copy(stem, e.begin());
    e[8] = '.';
    std::ranges::copy(extension, e.begin() + 9);
    disk.write(*source_, kDirectory, d);
    return name;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(kBlocks, "block");
    for (const auto& file : list()) {
      auto block = static_cast<std::size_t>(file.where);
      for (std::size_t count = 0; count < kBlocks && block < kBlocks; ++count) {
        if (!use.claim(block, file.name)) {
          break;
        }
        block = track_[kTable + block];
      }
    }
    use.note_shared(faults, false);
    const auto is_free = [&](std::uint64_t block) {
      const auto b = track_[kTable + static_cast<std::size_t>(block)];
      return b == 0xFF || (b == 0xFE && !use.taken(block)); // or kept from files
    };
    if (use.compare_map(faults, 0, kBlocks, is_free)) {
      auto table = track_;
      for (std::size_t block = 0; block < kBlocks; ++block) { // a chain that met a free block has no end to put right
        if (!use.taken(block) && !is_free(block)) {
          table[kTable + block] = 0xFF;
        }
      }
      faults.disk().write(*source_, kDirectory, table);
    }
  }

private:
  [[nodiscard]] std::size_t find(const FileEntry& file) const {
    for (std::size_t at = 0; at < kTable; at += kEntry) {
      const auto e = std::span(track_).subspan(at, kEntry);
      if (e[0] >= 0x20 && e[0] != 0xFF && e[8] == '.' && e[12] == file.where) {
        auto name = text(e.first(8));
        if (const auto extension = text(e.subspan(9, 3)); !extension.empty()) {
          name += "." + extension;
        }
        if (name == file.name) {
          return at;
        }
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't on it");
  }

  [[nodiscard]] static std::string shown(std::string_view stem, std::string_view extension) {
    const auto shown_stem = stem.substr(0, stem.find_last_not_of(' ') + 1);
    const auto shown_extension = extension.substr(0, extension.find_last_not_of(' ') + 1);
    return std::string(shown_stem) + (shown_extension.empty() ? "" : "." + std::string(shown_extension));
  }

  // A file's sectors on the disk; none if its chain doesn't end.
  [[nodiscard]] std::vector<std::uint64_t> sectors(std::size_t block) const {
    std::vector<std::uint64_t> out;
    for (std::size_t count = 0; count < kBlocks && block < kBlocks; ++count) {
      const auto next = track_[kTable + block];
      const std::size_t used = next < kBlocks ? 4 : next >= 0xC0 && next <= 0xC4 ? next - 0xC0u : 0;
      for (std::size_t i = 0; i < used; ++i) {
        out.push_back(block * 4 + i);
      }
      if (next >= kBlocks) {
        return next <= 0xC4 ? out : std::vector<std::uint64_t>{};
      }
      block = next;
    }
    return {};
  }

  [[nodiscard]] static std::string text(std::span<const std::uint8_t> name) {
    std::string out;
    for (const auto c : name) {
      out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  std::shared_ptr<const Source> source_;
  std::vector<std::uint8_t> track_;
};

} // namespace

std::unique_ptr<FilingSystem> open_sega_dos(std::shared_ptr<const Source> source) {
  if (source->size() != kSize) {
    return nullptr;
  }
  auto files = std::make_unique<SegaDos>(std::move(source));
  return files->plausible() ? std::move(files) : nullptr;
}

} // namespace vitrine::media
