// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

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

  [[nodiscard]] bool has_folders() const override { return true; }
  [[nodiscard]] bool can_change() const override { return true; }

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    if (file.bytes.size() >= 1u << 24) {
      throw std::runtime_error("a ProDOS file is less than 16 MB");
    }
    const auto name = new_name(folder, file.name, {});
    auto map = load_map();
    const auto blocks = std::max<std::size_t>(1, (file.bytes.size() + 511) / 512);
    const int storage = blocks == 1 ? 1 : blocks <= 256 ? 2 : 3;
    std::vector<unsigned> indexes;
    std::size_t used = blocks;
    const auto key = take(map); // the index of indexes, the index, or the block itself
    if (storage == 3) {
      for (std::size_t i = 0; i * 256 < blocks; ++i) {
        indexes.push_back(take(map));
      }
      used += indexes.size() + 1;
      write_index(disk, key, indexes, 0);
    } else if (storage == 2) {
      indexes = {key};
      ++used;
    }
    std::vector<unsigned> data;
    for (std::size_t i = 0; i < blocks; ++i) {
      data.push_back(storage == 1 ? key : take(map));
      std::array<std::uint8_t, 512> b{};
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(i * 512),
                  std::min<std::size_t>(512, file.bytes.size() - i * 512), b.begin());
      disk.write(*source_, data[i] * 512ull, b);
    }
    for (std::size_t i = 0; storage > 1 && i < indexes.size(); ++i) {
      write_index(disk, indexes[i], data, i * 256);
    }
    unsigned type = 0x06, extra = 0;
    const auto extension = upper(split_name(file.name).second);
    if (file.kind.starts_with("BIN A$")) {
      (void)std::sscanf(file.kind.c_str(), "BIN A$%X", &extra);
    } else if (file.kind.starts_with("type $")) {
      (void)std::sscanf(file.kind.c_str(), "type $%X", &type);
    } else if (file.kind == "TXT" || (file.kind.empty() && (extension == "TXT" || extension == "TEXT"))) {
      type = 0x04;
    } else if (file.kind == "BAS" || (file.kind.empty() && extension == "BAS")) {
      type = 0xFC;
      extra = 0x0801;
    } else if (file.kind == "SYS" || (file.kind.empty() && (extension == "SYS" || extension == "SYSTEM"))) {
      type = 0xFF;
    }
    auto e = make_entry(name, storage, file.date);
    e[0x10] = static_cast<std::uint8_t>(type);
    put16(e, 0x11, key);
    put16(e, 0x13, static_cast<unsigned>(used));
    put16(e, 0x15, static_cast<unsigned>(file.bytes.size()));
    e[0x17] = static_cast<std::uint8_t>(file.bytes.size() >> 16);
    put16(e, 0x1F, extra);
    (void)put_entry(disk, folder, map, e);
    save_map(disk, map);
    return name;
  }

  std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view wanted) const override {
    const auto name = new_name(folder, wanted, {});
    auto map = load_map();
    const auto key = take(map);
    auto e = make_entry(name, 0xD, {});
    e[0x10] = 0x0F;
    put16(e, 0x11, key);
    put16(e, 0x13, 1);
    put16(e, 0x15, 512);
    const auto [block, number] = put_entry(disk, folder, map, e);
    std::array<std::uint8_t, 512> b{};
    auto h = make_entry(name, 0xE, {});
    h[0x10] = 0x75; // as ProDOS leaves it
    h[0x1F] = 0x27;
    h[0x20] = 0x0D;
    put16(h, 0x21, 0);
    put16(h, 0x23, block);
    h[0x25] = static_cast<std::uint8_t>(number);
    h[0x26] = 0x27;
    std::ranges::copy(h, b.begin() + 4);
    disk.write(*source_, key * 512ull, b);
    save_map(disk, map);
    return name;
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    const auto at = find(folder, file);
    const auto e = source_->bytes(at, 39);
    if (e[0] >> 4 == 5) {
      throw std::runtime_error("it has two forks, which the tool can't delete yet");
    }
    auto map = load_map();
    const auto free = [&](std::uint64_t b) {
      if (b > 2 && b < map.size()) {
        map[static_cast<std::size_t>(b)] = true;
      }
    };
    const auto free_listed = [&](std::uint64_t index) {
      const auto b = block(index);
      for (std::uint64_t n = 0; n < (is_geos(e) ? 255 : 256); ++n) {
        free(entry(b, n));
      }
      free(index);
    };
    if (file.folder) {
      std::set<std::uint64_t> seen;
      for (auto b = file.where; b != 0 && seen.insert(b).second; b = le16(block(b), 2)) {
        free(b);
      }
    } else if (file.more == 3) {
      const auto master = block(file.where);
      for (std::uint64_t n = 0; n < 128; ++n) {
        if (entry(master, n) != 0 && entry(master, n) < map.size()) {
          free_listed(entry(master, n));
        }
      }
      free(file.where);
    } else if (file.more == 2) {
      free_listed(file.where);
    } else {
      free(file.where);
    }
    if (is_geos(e) && !file.folder) {
      free(le16(e, 0x1F)); // the block about it
    }
    disk.write(*source_, at, std::array<std::uint8_t, 1>{0});
    count(disk, folder, -1);
    save_map(disk, map);
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto at = find(folder, file);
    const auto name = new_name(folder, wanted, file.name);
    auto start = source_->bytes(at, 16);
    if (start[0] >> 4 == 5) {
      throw std::runtime_error("it has two forks, which the tool can't rename yet");
    }
    const auto put = [&](std::uint64_t where) {
      start = source_->bytes(where, 16);
      start[0] = static_cast<std::uint8_t>((start[0] & 0xF0) | name.size());
      std::fill(start.begin() + 1, start.end(), std::uint8_t{0});
      std::ranges::copy(name, start.begin() + 1);
      disk.write(*source_, where, start);
    };
    put(at);
    if (file.folder) { // its own block has the name too
      put(file.where * 512 + 4);
    }
    return name;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    const std::uint64_t blocks = le16(head_, 0x29);
    BlockUse use(blocks, "block");
    use.reserve(0, 2);
    use.reserve(le16(head_, 0x27), (blocks + 4095) / 4096); // the map
    std::set<std::uint64_t> seen;
    for (std::uint64_t at = 2; at != 0 && seen.insert(at).second; at = le16(block(at), 2)) {
      use.reserve(at);
    }
    check_folder(faults, use, nullptr, "", 0);
    use.note_shared(faults, true);
    if (faults.mended()) {
      return;
    }
    auto map = load_map();
    if (use.compare_map(faults, 0, blocks, [&](std::uint64_t b) { return map[static_cast<std::size_t>(b)]; })) {
      for (std::size_t b = 0; b < map.size(); ++b) {
        map[b] = !use.taken(b);
      }
      save_map(faults.disk(), map);
    }
  }

private:
  void check_folder(Faults& faults, BlockUse& use, const FileEntry* folder, const std::string& above, int depth) const {
    unsigned files = 0;
    each_entry(folder, [&](std::uint64_t at, unsigned, unsigned) {
      const auto e = source_->bytes(at, 39);
      if (e[0] >> 4 != 0) {
        ++files;
        check_file(faults, use, at, e, above, depth);
      }
      return true;
    });
    const auto count_at = (folder == nullptr ? 2 : folder->where) * 512 + 4 + 0x21;
    const auto said = le16(source_->bytes(count_at, 2), 0);
    if (said != files && !faults.mended() &&
        faults.add(above.empty() ? "" : above.substr(0, above.size() - 1),
                   std::format("it says it has {} files, but has {}", said, files), "they are counted again")) {
      std::array<std::uint8_t, 2> n{};
      put16(n, 0, files);
      faults.disk().write(*source_, count_at, n);
    }
  }

  void check_file(Faults& faults, BlockUse& use, std::uint64_t at, const std::vector<std::uint8_t>& e,
                  const std::string& above, int depth) const {
    const auto path = above + text(e);
    const int storage = e[0] >> 4;
    const std::uint64_t key = le16(e, 0x11), blocks = le16(head_, 0x29);
    if (key < 2 || key >= blocks) {
      if (faults.add(path, "it starts outside the disk", "it is deleted, as there is nothing of it")) {
        faults.disk().write(*source_, at, std::array<std::uint8_t, 1>{0});
      }
      return;
    }
    if (storage == 0xD) {
      FileEntry own;
      own.folder = true;
      own.where = key;
      std::set<std::uint64_t> seen;
      bool fresh = true;
      for (auto b = key; b != 0 && b < blocks && seen.insert(b).second; b = le16(block(b), 2)) {
        fresh = use.claim(b, path) && fresh;
      }
      if (fresh && depth < 32) {
        check_folder(faults, use, &own, path + "/", depth + 1);
      }
      return;
    }
    std::uint64_t used = 0;
    if (storage == 5) { // two forks, each with a kind and a start of its own
      (void)use.claim(key, path);
      ++used;
      const auto forks = block(key);
      for (const std::size_t fork : {0, 256}) {
        used += claim_fork(faults, use, path, forks[fork], le16(forks, fork + 1));
      }
    } else if (storage <= 3) {
      used = claim_fork(faults, use, path, storage, key, is_geos(e));
      if (const auto about = le16(e, 0x1F); is_geos(e) && about > 2 && about < blocks) {
        (void)use.claim(about, path);
        ++used;
      }
    } else { // an area of Pascal's, in one piece
      for (; used < le16(e, 0x13); ++used) {
        (void)use.claim(key + used, path);
      }
    }
    if (used != le16(e, 0x13) && !faults.mended() &&
        faults.add_minor(path, std::format("it says it has {}, but has {}", use.count(le16(e, 0x13)), used),
                         "the number is put right")) {
      std::array<std::uint8_t, 2> n{};
      put16(n, 0, static_cast<unsigned>(used));
      faults.disk().write(*source_, at + 0x13, n);
    }
  }

  // Claims a fork's blocks and its lists of them, and gives how many there are.
  std::uint64_t claim_fork(Faults& faults, BlockUse& use, const std::string& path, int storage, std::uint64_t key,
                           bool geos = false) const {
    if (storage < 1 || storage > 3 || key == 0) {
      return 0;
    }
    (void)use.claim(key, path);
    std::uint64_t used = 1;
    if (storage == 1) {
      return used;
    }
    const auto list = block(key);
    const std::uint64_t most = storage == 3 ? 128 : geos ? 255 : 256; // half of a list of lists is unused
    for (std::uint64_t n = 0; n < most; ++n) {
      const auto b = entry(list, n);
      if (b == 0 || (geos && b == 0xFFFF)) {
        continue;
      }
      if (b >= le16(head_, 0x29)) {
        if (faults.add(path, "its list has a block that is off the disk", "that part is left empty")) {
          for (const std::uint64_t half : {0, 256}) {
            faults.disk().write(*source_, key * 512 + n + half, std::array<std::uint8_t, 1>{0});
          }
        }
        continue;
      }
      if (storage == 3) {
        used += claim_fork(faults, use, path, 2, b, geos);
      } else {
        (void)use.claim(b, path);
        ++used;
      }
    }
    return used;
  }

  // GEOS keeps a block about each of its files, whose number is where other files say where they load; the last number
  // in a list is how many bytes it lists, and a part that isn't there has the number FFFF.
  static bool is_geos(std::span<const std::uint8_t> e) { return e[0x10] >= 0x80 && e[0x10] <= 0x8F; }

  static void put16(std::span<std::uint8_t> d, std::size_t at, unsigned v) {
    d[at] = static_cast<std::uint8_t>(v);
    d[at + 1] = static_cast<std::uint8_t>(v >> 8);
  }
  // Letters, digits and dots, a letter first, 15 at most.
  [[nodiscard]] std::string new_name(const FileEntry* folder, std::string_view wanted, std::string_view but) const {
    auto name = upper(plain_letters(wanted, "/"));
    std::ranges::replace_if(name, [](char c) { return !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')); }, '.');
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    if (name[0] < 'A' || name[0] > 'Z') {
      name.insert(0, "F");
    }
    name.resize(std::min<std::size_t>(name.size(), 15));
    for (const auto& f : list(folder)) {
      if (upper(f.name) == name && f.name != but) {
        throw std::runtime_error("there is a file called \"" + f.name + "\" there already");
      }
    }
    return name;
  }
  [[nodiscard]] static std::array<std::uint8_t, 39> make_entry(const std::string& name, int storage,
                                                               std::string_view date) {
    std::array<std::uint8_t, 39> e{};
    e[0] = static_cast<std::uint8_t>(static_cast<std::size_t>(storage) << 4 | name.size());
    std::ranges::copy(name, e.begin() + 1);
    if (date.size() >= 16) {
      const auto n = [&](std::size_t at, std::size_t count) {
        unsigned v = 0;
        for (const char c : date.substr(at, count)) {
          v = v * 10 + static_cast<unsigned>(c >= '0' && c <= '9' ? c - '0' : 0);
        }
        return v;
      };
      if (const auto year = n(0, 4); year >= 1940 && year < 2040) {
        for (const std::size_t at : {0x18, 0x21}) { // made, and last changed
          put16(e, at, year % 100 << 9 | n(5, 2) << 5 | n(8, 2));
          put16(e, at + 2, n(11, 2) << 8 | n(14, 2));
        }
      }
    }
    e[0x1E] = 0xE3; // it can be read, written, renamed and deleted
    return e;
  }
  [[nodiscard]] std::vector<bool> load_map() const {
    std::vector<bool> map(le16(head_, 0x29));
    const auto bits = source_->bytes(std::uint64_t{le16(head_, 0x27)} * 512, (map.size() + 7) / 8);
    for (std::size_t b = 0; b < map.size(); ++b) {
      map[b] = (bits[b / 8] >> (7 - b % 8) & 1) != 0;
    }
    return map;
  }
  void save_map(EditSource& disk, const std::vector<bool>& map) const {
    const auto at = std::uint64_t{le16(head_, 0x27)} * 512;
    auto bits = source_->bytes(at, (map.size() + 7) / 8);
    for (std::size_t b = 0; b < map.size(); ++b) {
      const auto bit = 0x80 >> (b % 8);
      bits[b / 8] = static_cast<std::uint8_t>(map[b] ? bits[b / 8] | bit : bits[b / 8] & ~bit);
    }
    disk.write(*source_, at, bits);
  }
  static unsigned take(std::vector<bool>& map) {
    const auto it = std::ranges::find(map, true);
    if (it == map.end()) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    *it = false;
    return static_cast<unsigned>(it - map.begin());
  }
  void write_index(EditSource& disk, unsigned at, const std::vector<unsigned>& blocks, std::size_t from) const {
    std::array<std::uint8_t, 512> b{};
    for (std::size_t n = 0; n < 256 && from + n < blocks.size(); ++n) {
      b[n] = static_cast<std::uint8_t>(blocks[from + n]);
      b[n + 256] = static_cast<std::uint8_t>(blocks[from + n] >> 8);
    }
    disk.write(*source_, at * 512ull, b);
  }
  // Calls `each` with every place for a file: where it is, its block and its number there, from 1.
  template <typename F>
  std::uint64_t each_entry(const FileEntry* folder, F&& each) const {
    const std::uint64_t first = folder == nullptr ? 2 : folder->where;
    std::set<std::uint64_t> seen;
    std::uint64_t at = first, last = first;
    while (at != 0 && seen.insert(at).second) {
      for (unsigned i = at == first ? 1 : 0; i < 13; ++i) {
        if (!each(at * 512 + 4 + i * 39, static_cast<unsigned>(at), i + 1)) {
          return at;
        }
      }
      last = at;
      at = le16(block(at), 2);
    }
    return last;
  }
  // Changes how many files a folder says it has.
  void count(EditSource& disk, const FileEntry* folder, int by) const {
    const auto at = (folder == nullptr ? 2 : folder->where) * 512 + 4 + 0x21;
    std::array<std::uint8_t, 2> n{};
    put16(n, 0, static_cast<unsigned>(static_cast<int>(le16(source_->bytes(at, 2), 0)) + by));
    disk.write(*source_, at, n);
  }
  std::pair<unsigned, unsigned> put_entry(EditSource& disk, const FileEntry* folder, std::vector<bool>& map,
                                          std::array<std::uint8_t, 39>& e) const {
    std::optional<std::pair<unsigned, unsigned>> found;
    std::uint64_t where = 0;
    const auto last = each_entry(folder, [&](std::uint64_t at, unsigned b, unsigned number) {
      if (source_->bytes(at, 1)[0] >> 4 == 0) {
        where = at;
        found = {b, number};
      }
      return !found;
    });
    if (!found) {
      if (folder == nullptr) {
        throw std::runtime_error("the disk's top folder is full");
      }
      const auto more = take(map); // another block for the folder
      std::array<std::uint8_t, 512> b{};
      put16(b, 0, static_cast<unsigned>(last));
      disk.write(*source_, more * 512ull, b);
      std::array<std::uint8_t, 2> next{};
      put16(next, 0, more);
      disk.write(*source_, last * 512 + 2, next);
      where = more * 512ull + 4;
      found = {more, 1};
      grow(disk, folder->where);
    }
    put16(e, 0x25, static_cast<unsigned>(folder == nullptr ? 2 : folder->where));
    disk.write(*source_, where, e);
    count(disk, folder, 1);
    return *found;
  }
  // A folder is a block longer: its entry in the folder above says how long it is.
  void grow(EditSource& disk, std::uint64_t key) const {
    const auto h = block(key);
    const auto at = std::uint64_t{le16(h, 4 + 0x23)} * 512 + 4 + (h[4 + 0x25] - 1u) * 39ull;
    auto e = source_->bytes(at, 39);
    if (le16(e, 0x11) == key) {
      put16(e, 0x13, le16(e, 0x13) + 1);
      put16(e, 0x15, le16(e, 0x15) + 512);
      disk.write(*source_, at, e);
    }
  }
  [[nodiscard]] std::uint64_t find(const FileEntry* folder, const FileEntry& file) const {
    std::optional<std::uint64_t> found;
    each_entry(folder, [&](std::uint64_t at, unsigned, unsigned) {
      const auto e = source_->bytes(at, 39);
      if (e[0] >> 4 != 0 && (text(e) == file.name || text(e) + ".rsrc" == file.name)) {
        found = at;
      }
      return !found;
    });
    if (!found) {
      throw std::runtime_error("\"" + file.name + "\" isn't there");
    }
    return *found;
  }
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
