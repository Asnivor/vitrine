// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <stdexcept>

// The disk BASICs that Microsoft wrote for the Tandy Color Computer, Thomson's computers, Fujitsu's FM-7 and NEC's PC-88
// and PC-98. They lay a disk out alike: a table with a byte for each block, which holds the number of the file's next
// block, or C0h and a count of sectors for its last one, FEh for a block that no file may have or FFh for a free one;
// and a directory of entries of 16 or 32 bytes, in which 00h marks a deleted file and FFh the end. What differs is in
// kLayouts. Worked out from the disks themselves.

namespace vitrine::media {
namespace {

struct Layout {
  std::string_view name;
  int tracks = 0; // both sides counted
  int sectors = 0;
  int sector_size = 256;
  int used = 256;          // bytes of each sector that a file has
  int block = 8;           // sectors
  int directory = 0;       // its first sector on the disk, and how many it has
  int directory_count = 0;
  int table = 0;           // the table's sector
  int table_lead = 0;      // bytes before the first block's
  int blocks = 0;
  int first = 0;           // the sector that block 0 starts at
  int skip = -1;           // a track that blocks have no numbers for
  int last_adds = 0;       // the last block has the count of sectors, and this
  bool nec = false;        // entries of 16 bytes: a name of six letters
  bool length = false;     // an entry has the bytes in the last sector
  bool japanese = false;
};

const auto kLayouts = std::to_array<Layout>({
    {"Thomson DOS", 80, 16, 256, 255, 8, 20 * 16 + 2, 14, 20 * 16 + 1, 1, 160, 0, -1, 0, false, true, false},
    {"Thomson DOS", 40, 16, 256, 255, 8, 20 * 16 + 2, 14, 20 * 16 + 1, 1, 80, 0, -1, 0, false, true, false},
    {"Thomson DOS", 40, 16, 128, 127, 8, 20 * 16 + 2, 14, 20 * 16 + 1, 1, 80, 0, -1, 0, false, true, false},
    {"Color Computer Disk BASIC", 35, 18, 256, 256, 9, 17 * 18 + 2, 9, 17 * 18 + 1, 0, 68, 0, 17, 0, false, true, false},
    {"Color Computer Disk BASIC", 40, 18, 256, 256, 9, 17 * 18 + 2, 9, 17 * 18 + 1, 0, 78, 0, 17, 0, false, true, false},
    {"F-BASIC (FM-7)", 80, 16, 256, 256, 8, 2 * 16 + 3, 29, 2 * 16, 5, 152, 4 * 16, -1, 1, false, false, true},
    {"N88-BASIC", 80, 16, 256, 256, 8, 37 * 16, 12, 37 * 16 + 13, 0, 160, 0, -1, 0, true, false, true},
    {"N88-BASIC", 154, 26, 256, 256, 26, 70 * 26, 22, 70 * 26 + 23, 0, 154, 0, -1, 0, true, false, true},
    {"N-BASIC", 35, 16, 256, 256, 8, 18 * 16, 12, 18 * 16 + 13, 0, 70, 0, -1, 0, true, false, true},
});

class DiskBasic : public FilingSystem {
public:
  // `stride`: the sectors that a track really has, some disks having others after the usual ones as a protection.
  DiskBasic(std::shared_ptr<const Source> source, const Layout& layout, int stride)
      : source_(std::move(source)), l_(layout), stride_(stride),
        table_(source_->bytes(at(l_.table) + static_cast<std::size_t>(l_.table_lead), static_cast<std::size_t>(l_.blocks))),
        directory_(read_directory()) {}

  [[nodiscard]] bool plausible() const {
    const auto legal = [&](std::uint8_t b) {
      return b < l_.blocks || (b >= 0xC0 && b <= 0xC0 + l_.block) || b >= 0xFD;
    };
    // A protected or carelessly made disk has a few numbers in it that mean nothing.
    if (std::ranges::count_if(table_, [&](auto b) { return !legal(b); }) > l_.blocks / 12) {
      return false;
    }
    const auto files = list();
    if (files.empty()) {
      const bool unused = std::ranges::all_of(directory_, [](auto b) { return b == 0xFF; });
      const bool kept = std::ranges::count(table_, 0xFE) >= 2 && std::ranges::all_of(table_, [](auto b) { return b >= 0xFE; });
      // DSKINI fills the whole disk with FFh and leaves it at that
      const bool dskini = l_.skip == 17 && std::ranges::all_of(table_, [](auto b) { return b == 0xFF; });
      // or every file has been deleted, which leaves the rest of their names there
      bool emptied = directory_[0] == 0 && std::ranges::all_of(table_, [](auto b) { return b >= 0xFE; });
      for (std::size_t p = 0; p < directory_.size() && directory_[p] != 0xFF; p += l_.nec ? 16 : 32) {
        const auto rest = std::span(directory_).subspan(p + 1, 5);
        emptied =
            emptied && directory_[p] == 0 && std::ranges::all_of(rest, [](auto c) { return c >= 0x20 && c < 0xFF; });
      }
      return (unused && (kept || dskini)) || emptied;
    }
    // Most files must have blocks of their own; games have entries that lead nowhere too.
    std::set<std::uint64_t> seen;
    std::size_t good = 0;
    for (const auto& f : files) {
      const auto chain = blocks(static_cast<std::size_t>(f.where));
      const bool named = l_.japanese || f.name.find('{') == std::string::npos; // NEC's games have control codes in some
      good += named && !chain.empty() && std::ranges::all_of(chain, [&](auto b) { return seen.insert(b).second; }) ? 1 : 0;
    }
    return good * 2 >= files.size();
  }

  [[nodiscard]] std::string name() const override { return std::string(l_.name); }
  [[nodiscard]] std::string label() const override {
    if (!l_.name.starts_with("Thomson")) {
      return {};
    }
    const auto first = source_->bytes(at(l_.table - 1), 8);
    return std::ranges::all_of(first, [](auto c) { return c >= 0x20 && c < 0x7F; }) ? text(first) : std::string{};
  }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return static_cast<std::uint64_t>(std::ranges::count(table_, 0xFF)) * static_cast<std::uint64_t>(l_.block * l_.used);
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/ = nullptr) const override {
    std::vector<FileEntry> out;
    const std::size_t size = l_.nec ? 16 : 32;
    for (std::size_t p = 0; p + size <= directory_.size(); p += size) {
      const auto e = std::span(directory_).subspan(p, size);
      if (e[0] == 0xFF) {
        break;
      }
      if (e[0] == 0 && (!l_.nec || e[1] == 0)) {
        continue;
      }
      FileEntry f;
      const std::size_t letters = l_.nec ? 6 : 8;
      f.name = text(e.first(letters));
      const bool has_extension = e[letters] != 0; // F-BASIC's names have none
      if (const auto extension = text(e.subspan(letters, 3)); has_extension && !extension.empty()) {
        f.name += "." + extension;
      }
      f.where = e[l_.nec ? 10 : l_.japanese ? 14 : 13];
      if (f.name.empty() || f.where >= static_cast<std::uint64_t>(l_.blocks)) {
        f.where = 0xFF; // no block has that number: read() says so
      }
      if (l_.nec) {
        f.kind = (e[9] & 0x80) != 0 ? "BASIC" : (e[9] & 1) != 0 ? "machine code" : "text";
        f.attributes = (e[9] & 0x10) != 0 ? "read-only" : "";
      } else {
        static constexpr std::array<std::string_view, 4> kKinds = {"BASIC", "data", "machine code", "text"};
        f.kind = e[11] < kKinds.size() ? kKinds[e[11]] : "";
        if (e[11] == 0 && e[12] == 0xFF) {
          f.kind = "BASIC as text";
        }
      }
      if (l_.length) {
        f.more = static_cast<std::uint64_t>(e[14]) << 8 | e[15];
      }
      if (l_.name.starts_with("Thomson") && std::ranges::all_of(e.subspan(16, 8), [](auto c) { return c >= 0x20 && c < 0x7F; })) {
        f.comment = text(e.subspan(16, 8));
      }
      f.size = length(sectors(static_cast<std::size_t>(f.where)).size(), f.more);
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto parts = sectors(static_cast<std::size_t>(file.where));
    if (parts.empty()) {
      data.problem = "its chain of blocks has no end";
      return data;
    }
    const auto used = static_cast<std::size_t>(l_.used);
    for (const auto s : parts) {
      const auto to = data.bytes.size();
      data.bytes.resize(to + used);
      if (!source_->read(at(s), std::span(data.bytes).subspan(to))) {
        data.bad.push_back({to, used});
      }
    }
    data.bytes.resize(static_cast<std::size_t>(length(parts.size(), file.more)));
    std::erase_if(data.bad, [&](const Range& r) { return r.offset >= data.bytes.size(); });
    return data;
  }

  // The Color Computer's only: how the others choose blocks and what else they keep hasn't been tried on them.
  [[nodiscard]] bool can_change() const override { return l_.skip == 17; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name, {});
    auto d = directory_;
    std::size_t p = 0;
    while (p < d.size() && d[p] != 0 && d[p] != 0xFF) {
      p += kEntry;
    }
    if (p >= d.size()) {
      throw std::runtime_error("the disk's directory is full");
    }
    const auto size = file.bytes.size(), sector = static_cast<std::size_t>(l_.sector_size),
               block = static_cast<std::size_t>(l_.block);
    const auto need = std::max<std::size_t>((size + sector - 1) / sector, 1); // sectors
    auto table = table_;
    std::vector<std::size_t> blocks;
    while (blocks.size() * block < need) {
      blocks.push_back(take(table));
    }
    for (std::size_t n = 0; n < blocks.size(); ++n) {
      table[blocks[n]] = static_cast<std::uint8_t>(n + 1 < blocks.size() ? blocks[n + 1]
                                                                         : 0xC0 + (need - (blocks.size() - 1) * block));
    }
    const auto e = std::span(d).subspan(p, kEntry);
    std::ranges::fill(e, std::uint8_t{0});
    std::ranges::copy(name, e.begin());
    const auto [type, text] = kind_of(name.substr(8), file);
    e[11] = type;
    e[12] = text ? 0xFF : 0;
    e[13] = static_cast<std::uint8_t>(blocks.front());
    put_be16(e, 14, size == 0 ? 0 : (size - 1) % sector + 1);
    auto data = file.bytes;
    data.resize(need * sector);
    for (std::size_t n = 0; n < need; ++n) {
      disk.write(*source_, at(sector_of(blocks[n / block]) + static_cast<int>(n % block)),
                 std::span(data).subspan(n * sector, sector));
    }
    save(disk, table, d);
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    const auto chain = blocks(static_cast<std::size_t>(file.where));
    if (chain.empty()) {
      throw std::runtime_error("the file's chain of blocks is damaged, so deleting it isn't safe");
    }
    auto table = table_;
    for (const auto b : chain) {
      table[static_cast<std::size_t>(b)] = 0xFF;
    }
    auto d = directory_;
    d[find(file)] = 0;
    save(disk, table, d);
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(wanted, file.name);
    auto d = directory_;
    std::ranges::copy(name, d.begin() + static_cast<std::ptrdiff_t>(find(file)));
    save(disk, table_, d);
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(table_.size(), "block");
    for (std::size_t b = 0; b < table_.size(); ++b) {
      if (table_[b] == 0xFE) {
        use.reserve(b);
      }
    }
    for (const auto& file : list(nullptr)) {
      std::set<std::uint64_t> seen;
      auto block = file.where;
      while (true) {
        if (block >= table_.size()) {
          faults.add(file.name, "its chain of blocks leads off the disk");
          break;
        }
        if (!seen.insert(block).second) {
          faults.add(file.name, "its chain of blocks loops");
          break;
        }
        (void)use.claim(block, file.name);
        const auto next = table_[static_cast<std::size_t>(block)];
        if (next >= 0xFE) {
          faults.add(file.name, "its chain of blocks runs into one that isn't a file's");
          break;
        }
        if (next >= 0xC0) {
          break;
        }
        block = next;
      }
    }
    use.note_shared(faults, false);
    if (!faults.found().empty()) {
      return; // what is free can't be told
    }
    if (use.compare_map(faults, 0, table_.size(), [&](std::uint64_t b) { return table_[b] == 0xFF; })) {
      auto table = table_;
      for (std::size_t b = 0; b < table.size(); ++b) {
        if (!use.taken(b)) {
          table[b] = 0xFF;
        }
      }
      save(faults.disk(), table, directory_);
    }
  }

private:
  static constexpr std::size_t kEntry = 32;

  void save(EditSource& disk, std::span<const std::uint8_t> table, std::span<const std::uint8_t> directory) const {
    disk.write(*source_, at(l_.table) + static_cast<std::size_t>(l_.table_lead), table);
    const auto sector = static_cast<std::size_t>(l_.sector_size);
    for (int n = 0; n < l_.directory_count; ++n) {
      disk.write(*source_, at(l_.directory + n), directory.subspan(static_cast<std::size_t>(n) * sector, sector));
    }
  }
  // The free block nearest to the directory.
  [[nodiscard]] std::size_t take(std::span<std::uint8_t> table) const {
    const auto middle = static_cast<std::size_t>(l_.skip * 2);
    for (std::size_t away = 0; away < table.size(); ++away) {
      for (const auto b : {middle - 1 - away, middle + away}) { // below it, b goes round to a very large number
        if (b < table.size() && table[b] == 0xFF) {
          table[b] = 0xC0;
          return b;
        }
      }
    }
    throw std::runtime_error("there isn't enough room on the disk");
  }
  [[nodiscard]] int sector_of(std::size_t block) const {
    const int start = l_.first + static_cast<int>(block) * l_.block;
    return l_.skip >= 0 && start >= l_.skip * l_.sectors ? start + l_.sectors : start;
  }
  [[nodiscard]] std::size_t find(const FileEntry& file) const {
    for (std::size_t p = 0; p < directory_.size() && directory_[p] != 0xFF; p += kEntry) {
      if (directory_[p] != 0 && directory_[p + 13] == file.where &&
          shown(std::string(directory_.begin() + static_cast<std::ptrdiff_t>(p),
                            directory_.begin() + static_cast<std::ptrdiff_t>(p + 11))) == file.name) {
        return p;
      }
    }
    throw std::runtime_error("that file isn't on the disk");
  }
  // "NAME    BAS", as "NAME.BAS"
  [[nodiscard]] static std::string shown(std::string_view name) {
    const auto trimmed = [](std::string_view s) { return std::string(s.substr(0, s.find_last_not_of(' ') + 1)); };
    const auto ending = trimmed(name.substr(8, 3));
    return trimmed(name.substr(0, 8)) + (ending.empty() ? "" : "." + ending);
  }
  [[nodiscard]] std::string new_name(std::string_view wanted, std::string_view but) const {
    const auto parts = split_name(wanted);
    auto stem = upper(plain_letters(parts.first, "/.:")), ending = upper(plain_letters(parts.second, "/.:"));
    if (stem.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    stem.resize(8, ' ');
    ending.resize(3, ' ');
    const auto name = stem + ending;
    const auto shown = DiskBasic::shown(name);
    for (const auto& f : list(nullptr)) {
      if (f.name == shown && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" on it already");
      }
    }
    return name;
  }
  // The sort of file (0 BASIC, 1 data, 2 machine code, 3 an editor's text), and whether it is text.
  [[nodiscard]] static std::pair<std::uint8_t, bool> kind_of(std::string_view ending, const NewFile& file) {
    constexpr std::uint8_t kTokens = 0xFF; // the first byte of a BASIC program that isn't text
    if (file.kind == "BASIC" || file.kind == "BASIC as text" || (file.kind.empty() && ending == "BAS")) {
      return {std::uint8_t{0}, file.kind == "BASIC as text" || file.bytes.empty() || file.bytes[0] != kTokens};
    }
    if (file.kind == "machine code" || (file.kind.empty() && ending == "BIN")) {
      return {std::uint8_t{2}, false};
    }
    return {file.kind == "text" ? std::uint8_t{3} : std::uint8_t{1}, true};
  }

  [[nodiscard]] std::vector<std::uint8_t> read_directory() const {
    std::vector<std::uint8_t> out;
    for (int n = 0; n < l_.directory_count; ++n) { // it may go on from one side to the other
      const auto sector = source_->bytes(at(l_.directory + n), static_cast<std::size_t>(l_.sector_size));
      out.insert(out.end(), sector.begin(), sector.end());
    }
    return out;
  }
  [[nodiscard]] std::size_t at(int sector) const {
    return static_cast<std::size_t>(sector / l_.sectors * stride_ + sector % l_.sectors) *
           static_cast<std::size_t>(l_.sector_size);
  }

  [[nodiscard]] std::uint64_t length(std::size_t sectors, std::uint64_t last) const {
    const auto used = static_cast<std::uint64_t>(l_.used);
    if (sectors == 0) {
      return 0;
    }
    return (l_.length ? (sectors - 1) * used + std::min(last, used) : sectors * used);
  }

  // A file's blocks; none if they don't end.
  [[nodiscard]] std::vector<std::uint64_t> blocks(std::size_t block) const {
    std::vector<std::uint64_t> out;
    while (block < table_.size() && out.size() < table_.size()) {
      out.push_back(block);
      const auto next = table_[block];
      if (next >= 0xC0) {
        return next <= 0xC0 + l_.block ? out : std::vector<std::uint64_t>{};
      }
      block = next;
    }
    return {};
  }
  [[nodiscard]] std::vector<int> sectors(std::size_t block) const {
    std::vector<int> out;
    const auto chain = blocks(block);
    for (const auto b : chain) {
      const int count = b == chain.back() ? std::min(table_[b] - 0xC0 + l_.last_adds, l_.block) : l_.block;
      const int start = sector_of(static_cast<std::size_t>(b));
      for (int i = 0; i < count; ++i) {
        out.push_back(start + i);
      }
    }
    return out;
  }

  [[nodiscard]] std::string text(std::span<const std::uint8_t> name) const {
    std::string out;
    for (const auto c : name) {
      if (l_.japanese && c >= 0xA1 && c <= 0xDF) { // half-width katakana: U+FF61 on
        const unsigned code = 0xFF61u + c - 0xA1u;
        out += static_cast<char>(0xE0 | code >> 12);
        out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
      } else {
        out += c >= 0x20 && c < 0x7F ? std::string(1, static_cast<char>(c)) : std::format("{{{:02X}}}", c);
      }
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
  }

  std::shared_ptr<const Source> source_;
  Layout l_;
  int stride_;
  std::vector<std::uint8_t> table_, directory_;
};

} // namespace

std::unique_ptr<FilingSystem> open_disk_basic(std::shared_ptr<const Source> source,
                                              const std::optional<FluxLayout>& layout) {
  constexpr int kExtraSectors = 3;
  for (const auto& l : kLayouts) {
    if (layout && (layout->sectors < l.sectors || layout->sectors > l.sectors + kExtraSectors ||
                   layout->sector_size != l.sector_size || layout->first_sector != 1)) {
      continue;
    }
    const int stride = layout ? layout->sectors : l.sectors;
    const auto tracks = source->size() / static_cast<std::uint64_t>(stride * l.sector_size);
    // An image may be cut short after its last file, or have a few tracks more. Without a layout, one that is much too
    // short is another's.
    const auto usual = static_cast<std::uint64_t>(l.tracks);
    const auto needed = static_cast<std::uint64_t>((l.directory + l.directory_count - 1) / l.sectors + 1);
    if (tracks < needed || tracks > (layout ? usual + 8 : usual + 1) ||
        (!layout && l.tracks != 35 && tracks * 5 < usual * 3)) {
      continue;
    }
    if (layout && l.tracks == 35 && l.nec && layout->sides != 1) {
      continue;
    }
    auto files = std::make_unique<DiskBasic>(source, l, stride);
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
