// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/amiga_dos/amiga_text.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <set>
#include <stdexcept>

// AmigaDOS's own filing systems, the old (OFS) and the fast (FFS), on floppies and on hard disk partitions. From the
// AmigaDOS Technical Reference Manual's chapter on the disk structure.

namespace vitrine::media {
namespace {

// Offsets from a block's end, as a header block of any size has them.
constexpr std::size_t kSecondaryType = 4, kExtension = 8, kHashChain = 16, kName = 80, kDate = 92, kComment = 184,
                      kSize = 188, kProtect = 192, kLastPointer = 204;
constexpr std::uint32_t kHeader = 2, kList = 16;

class AmigaDos : public FilingSystem {
public:
  AmigaDos(std::shared_ptr<const Source> source, std::size_t block) : source_(std::move(source)), block_(block) {
    type_ = source_->bytes(0, 4)[3];
    blocks_ = source_->size() / block_;
    root_ = (2 + blocks_ - 1) / 2;
  }

  [[nodiscard]] bool plausible() const {
    const auto start = source_->bytes(0, 4);
    if (start[0] != 'D' || start[1] != 'O' || start[2] != 'S' || start[3] > 5 || blocks_ < 8) {
      return false;
    }
    const auto r = header(root_);
    return r && word(*r, kSecondaryType) == 1;
  }

  [[nodiscard]] std::string name() const override {
    static constexpr std::array<const char*, 6> kNames = {"AmigaDOS OFS",
                                                          "AmigaDOS FFS",
                                                          "AmigaDOS OFS, international",
                                                          "AmigaDOS FFS, international",
                                                          "AmigaDOS OFS, directory cache",
                                                          "AmigaDOS FFS, directory cache"};
    return kNames[type_ % kNames.size()];
  }
  [[nodiscard]] std::string label() const override {
    const auto r = header(root_);
    return r ? text(*r, kName, 30) : std::string();
  }

  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    const auto r = header(root_);
    if (!r || word(*r, 200) == 0) {
      return std::nullopt; // the bitmap isn't valid
    }
    std::vector<std::uint32_t> pages;
    for (std::size_t i = 0; i < 25; ++i) {
      pages.push_back(word(*r, 196 - 4 * i));
    }
    std::set<std::uint32_t> seen;
    for (auto more = word(*r, 96); more != 0 && more < blocks_ && seen.insert(more).second;) {
      const auto x = source_->bytes(std::uint64_t{more} * block_, block_);
      for (std::size_t i = 0; i + 8 <= block_; i += 4) {
        pages.push_back(be32(x, i));
      }
      more = be32(x, block_ - 4);
    }
    std::uint64_t free = 0, number = 2;
    for (const auto page : pages) {
      if (page == 0 || page >= blocks_ || number >= blocks_) {
        break;
      }
      const auto x = source_->bytes(std::uint64_t{page} * block_, block_);
      for (std::size_t i = 4; i < block_ && number < blocks_; i += 4) {
        const auto bits = be32(x, i);
        for (int b = 0; b < 32 && number < blocks_; ++b, ++number) {
          free += bits >> b & 1;
        }
      }
    }
    return free * (fast() ? block_ : block_ - 24);
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> files;
    const auto h = header(folder != nullptr ? folder->where : root_);
    if (!h) {
      return files;
    }
    std::set<std::uint64_t> seen;
    for (std::size_t slot = 24; slot <= block_ - kLastPointer; slot += 4) {
      for (std::uint64_t at = be32(*h, slot); at != 0 && seen.insert(at).second;) {
        const auto e = header(at);
        if (!e) {
          break;
        }
        const auto type = static_cast<std::int32_t>(word(*e, kSecondaryType));
        FileEntry f;
        f.name = text(*e, kName, 30);
        f.folder = type == 2;
        f.size = type == -3 ? word(*e, kSize) : 0;
        f.kind = type == 3 ? "soft link" : type == 4 || type == -4 ? "hard link" : "";
        f.comment = text(*e, kComment, 79);
        f.attributes = amiga_protection(word(*e, kProtect));
        f.date = date(*e);
        f.where = at;
        files.push_back(std::move(f));
        at = word(*e, kHashChain);
      }
    }
    std::ranges::sort(files, {}, [](const FileEntry& f) { return std::pair(!f.folder, f.name); });
    return files;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    auto h = header(file.where);
    if (h && !file.kind.empty()) {
      data.problem = "it is a link";
      return data;
    }
    std::set<std::uint64_t> seen{file.where};
    const std::size_t part = fast() ? block_ : block_ - 24;
    while (h && data.bytes.size() < file.size) {
      for (std::size_t from_end = kLastPointer; from_end <= block_ - 24 && data.bytes.size() < file.size;
           from_end += 4) {
        const std::uint64_t at = word(*h, from_end);
        if (at == 0 || at >= blocks_) {
          data.problem = "a block of it is missing";
          return data;
        }
        const auto have = data.bytes.size();
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(part, file.size - have));
        std::vector<std::uint8_t> x(block_);
        bool good = source_->read(at * block_, x);
        if (!fast()) {
          good = good && be32(x, 0) == 8 && be32(x, 12) == count && sums_to_zero(x);
        }
        if (!good) {
          data.bad.push_back({have, count});
        }
        const auto from = x.begin() + static_cast<std::ptrdiff_t>(block_ - part);
        data.bytes.insert(data.bytes.end(), from, from + static_cast<std::ptrdiff_t>(count));
      }
      const std::uint64_t more = word(*h, kExtension);
      if (data.bytes.size() >= file.size || more == 0) {
        break;
      }
      if (!seen.insert(more).second) {
        data.problem = "its list of blocks loops";
        return data;
      }
      h = header(more, kList);
    }
    if (data.bytes.size() < file.size) {
      data.problem = std::format("only {} of its {} bytes are on the disk", data.bytes.size(), file.size);
    }
    return data;
  }

  [[nodiscard]] bool has_folders() const override { return true; }
  [[nodiscard]] bool can_change() const override { return type_ < 4 && free_bytes().has_value(); }

  std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const override {
    auto map = load_map();
    const auto name = new_name(folder, file.name);
    const auto parent = folder != nullptr ? folder->where : root_;
    const std::size_t part = fast() ? block_ : block_ - 24, listed = block_ / 4 - 56;
    const std::uint64_t own = take(map);
    Block head = named(own, kHeader, name, file.date);
    set(head, kSecondaryType, static_cast<std::uint32_t>(-3));
    set(head, kSize, static_cast<std::uint32_t>(file.bytes.size()));
    set(head, 12, static_cast<std::uint32_t>(parent));
    std::uint64_t at = own; // the header being filled, or the extension
    std::size_t in_list = 0;
    std::uint64_t before = 0; // the last data block, waiting for the next one's number
    Block last;
    const auto finish = [&](std::uint64_t where, Block& b) {
      sum(b);
      disk.write(*source_, where * block_, b);
    };
    for (std::size_t from = 0, n = 1; from < file.bytes.size(); from += part, ++n) {
      if (in_list == listed) {
        const auto more = take(map);
        set(head, kExtension, static_cast<std::uint32_t>(more));
        put32(head, 8, static_cast<std::uint32_t>(in_list));
        finish(at, head);
        head = Block(block_);
        put32(head, 0, kList);
        put32(head, 4, static_cast<std::uint32_t>(more));
        set(head, 12, static_cast<std::uint32_t>(own));
        set(head, kSecondaryType, static_cast<std::uint32_t>(-3));
        at = more;
        in_list = 0;
      }
      const auto data = take(map);
      if (from == 0) {
        put32(head, 16, static_cast<std::uint32_t>(data));
      }
      set(head, kLastPointer + 4 * in_list, static_cast<std::uint32_t>(data));
      ++in_list;
      const auto count = std::min(part, file.bytes.size() - from);
      Block b(block_);
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(from), count,
                  b.begin() + static_cast<std::ptrdiff_t>(block_ - part));
      if (fast()) {
        disk.write(*source_, data * block_, b);
        continue;
      }
      if (before != 0) {
        put32(last, 16, static_cast<std::uint32_t>(data));
        sum(last);
        disk.write(*source_, before * block_, last);
      }
      put32(b, 0, 8);
      put32(b, 4, static_cast<std::uint32_t>(own));
      put32(b, 8, static_cast<std::uint32_t>(n));
      put32(b, 12, static_cast<std::uint32_t>(count));
      before = data;
      last = std::move(b);
    }
    if (before != 0) {
      sum(last);
      disk.write(*source_, before * block_, last);
    }
    put32(head, 8, static_cast<std::uint32_t>(in_list));
    finish(at, head);
    hang(disk, parent, own, name);
    save_map(disk, map);
    return amiga_text(name);
  }

  std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view wanted) const override {
    auto map = load_map();
    const auto name = new_name(folder, wanted);
    const auto parent = folder != nullptr ? folder->where : root_;
    const auto own = take(map);
    auto b = named(own, kHeader, name, {});
    set(b, kSecondaryType, 2);
    set(b, 12, static_cast<std::uint32_t>(parent));
    sum(b);
    disk.write(*source_, own * block_, b);
    hang(disk, parent, own, name);
    save_map(disk, map);
    return amiga_text(name);
  }

  void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const override {
    if (!file.kind.empty()) {
      throw std::runtime_error("it is a link, which the tool can't delete yet");
    }
    auto map = load_map();
    unhang(disk, folder != nullptr ? folder->where : root_, file);
    auto h = header(file.where);
    std::set<std::uint64_t> seen;
    const auto free = [&](std::uint64_t at) {
      if (at >= 2 && at < blocks_) {
        map[static_cast<std::size_t>(at)] = true;
      }
    };
    for (auto at = file.where; h && seen.insert(at).second;) {
      free(at);
      for (std::size_t from_end = kLastPointer; !file.folder && from_end <= block_ - 24; from_end += 4) {
        free(word(*h, from_end));
      }
      at = word(*h, kExtension);
      h = at != 0 ? header(at, kList) : std::nullopt;
    }
    save_map(disk, map);
  }

  std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                     std::string_view wanted) const override {
    const auto name = new_name(folder, wanted, file.where);
    const auto parent = folder != nullptr ? folder->where : root_;
    unhang(disk, parent, file);
    auto b = header(file.where);
    if (!b) {
      throw std::runtime_error("its header can't be read");
    }
    set_name(*b, name);
    set(*b, kHashChain, 0);
    sum(*b);
    disk.write(*source_, file.where * block_, *b);
    hang(disk, parent, file.where, name);
    return amiga_text(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(blocks_, "block");
    use.reserve(0, 2);
    use.reserve(root_);
    check_folder(faults, use, root_, "", 0);
    if (!faults.mended()) {
      check_map(faults, use);
    }
  }

private:
  using Name = std::vector<std::uint8_t>; // in Latin-1
  using Map = std::vector<bool>;          // by block: whether it is free
  using Block = std::vector<std::uint8_t>;

  static void put32(std::span<std::uint8_t> b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
      b[at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
    }
  }
  static void set(std::vector<std::uint8_t>& b, std::size_t from_end, std::uint32_t v) {
    put32(b, b.size() - from_end, v);
  }
  // Puts a block's checksum right; `at`: where it keeps it.
  static void sum(std::vector<std::uint8_t>& b, std::size_t at = 20) {
    put32(b, at, 0);
    std::uint32_t total = 0;
    for (std::size_t i = 0; i < b.size(); i += 4) {
      total += be32(b, i);
    }
    put32(b, at, 0u - total);
  }
  static void set_name(std::vector<std::uint8_t>& b, const Name& name) {
    const auto at = b.end() - static_cast<std::ptrdiff_t>(kName);
    std::fill_n(at, 31, std::uint8_t{0});
    *at = static_cast<std::uint8_t>(name.size());
    std::ranges::copy(name, at + 1);
  }
  [[nodiscard]] std::vector<std::uint8_t> named(std::uint64_t own, std::uint32_t type, const Name& name,
                                                std::string_view date) const {
    std::vector<std::uint8_t> b(block_);
    put32(b, 0, type);
    put32(b, 4, static_cast<std::uint32_t>(own));
    set_name(b, name);
    const auto [days, minutes, ticks] = amiga_time(date);
    set(b, kDate, days);
    set(b, kDate - 4, minutes);
    set(b, kDate - 8, ticks);
    return b;
  }
  [[nodiscard]] std::uint8_t capital(std::uint8_t c) const {
    const bool international = type_ >= 2 && c >= 0xE0 && c <= 0xFE && c != 0xF7;
    return static_cast<std::uint8_t>((c >= 'a' && c <= 'z') || international ? c - 32 : c);
  }
  [[nodiscard]] std::size_t slot_of(const Name& name) const {
    std::uint32_t h = static_cast<std::uint32_t>(name.size());
    for (const auto c : name) {
      h = (h * 13 + capital(c)) & 0x7FF;
    }
    return 24 + h % (block_ / 4 - 56) * 4;
  }
  [[nodiscard]] Name new_name(const FileEntry* folder, std::string_view wanted, std::uint64_t but = 0) const {
    Name name;
    for (std::size_t i = 0; i < wanted.size() && name.size() < 30; ++i) {
      const auto c = static_cast<std::uint8_t>(wanted[i]);
      if ((c == 0xC2 || c == 0xC3) && i + 1 < wanted.size()) {
        name.push_back(static_cast<std::uint8_t>((c & 3) << 6 | (static_cast<std::uint8_t>(wanted[++i]) & 0x3F)));
      } else if (c >= 0x80) {
        while (i + 1 < wanted.size() && (static_cast<std::uint8_t>(wanted[i + 1]) & 0xC0) == 0x80) {
          ++i;
        }
        name.push_back('_');
      } else {
        name.push_back(c < 0x20 || c == 0x7F || c == ':' || c == '/' ? '_' : c);
      }
    }
    if (name.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    const auto above = header(folder != nullptr ? folder->where : root_);
    std::set<std::uint64_t> seen;
    for (std::uint64_t at = above ? be32(*above, slot_of(name)) : 0; at != 0 && seen.insert(at).second;) {
      const auto e = header(at);
      if (!e) {
        break;
      }
      const auto own = std::span(*e).last(kName);
      if (at != but && std::ranges::equal(
                           own.subspan(1, std::min<std::size_t>(own[0], 30)), name, {},
                           [this](auto c) { return capital(c); }, [this](auto c) { return capital(c); })) {
        throw std::runtime_error("there is a file called \"" + amiga_text(name) + "\" there already");
      }
      at = word(*e, kHashChain);
    }
    return name;
  }
  // Into the folder's table of names; those in the same slot are a chain.
  void hang(EditSource& disk, std::uint64_t parent, std::uint64_t own, const Name& name) const {
    auto h = header(parent);
    if (!h) {
      throw std::runtime_error("the folder can't be read");
    }
    auto at = parent;
    auto where = slot_of(name);
    std::set<std::uint64_t> seen;
    while (be32(*h, where) != 0 && seen.insert(at).second) {
      at = be32(*h, where);
      h = header(at);
      if (!h) {
        throw std::runtime_error("the folder is damaged");
      }
      where = block_ - kHashChain;
    }
    put32(*h, where, static_cast<std::uint32_t>(own));
    sum(*h);
    disk.write(*source_, at * block_, *h);
  }
  void unhang(EditSource& disk, std::uint64_t parent, const FileEntry& file) const {
    const auto gone = header(file.where);
    const auto next = gone ? word(*gone, kHashChain) : 0;
    auto at = parent;
    auto h = header(parent);
    for (std::size_t slot = 24; h && slot <= block_ - kLastPointer; slot += 4) {
      auto where = slot;
      auto b = h;
      std::set<std::uint64_t> seen;
      for (at = parent; b && be32(*b, where) != 0 && seen.insert(at).second;) {
        if (be32(*b, where) == file.where) {
          put32(*b, where, next);
          sum(*b);
          disk.write(*source_, at * block_, *b);
          return;
        }
        at = be32(*b, where);
        b = header(at);
        where = block_ - kHashChain;
      }
    }
    throw std::runtime_error("\"" + file.name + "\" isn't there");
  }
  // The blocks the map of free ones is in.
  // `any`: even when the disk says that the map isn't right.
  [[nodiscard]] std::vector<std::uint32_t> map_pages(bool any = false) const {
    std::vector<std::uint32_t> pages;
    const auto r = header(root_);
    if (!r || (!any && word(*r, 200) == 0)) {
      throw std::runtime_error("the disk's map of free blocks isn't right: its Amiga must put that right first");
    }
    for (std::size_t i = 0; i < 25; ++i) {
      pages.push_back(word(*r, 196 - 4 * i));
    }
    std::set<std::uint32_t> seen;
    for (auto more = word(*r, 96); more != 0 && more < blocks_ && seen.insert(more).second;) {
      const auto x = source_->bytes(std::uint64_t{more} * block_, block_);
      for (std::size_t i = 0; i + 8 <= block_; i += 4) {
        pages.push_back(be32(x, i));
      }
      more = be32(x, block_ - 4);
    }
    const auto end = std::ranges::find_if(pages, [&](std::uint32_t p) { return p == 0 || p >= blocks_; });
    pages.erase(end, pages.end());
    return pages;
  }
  [[nodiscard]] Map load_map(bool any = false) const {
    Map map(static_cast<std::size_t>(blocks_));
    std::size_t n = 2;
    for (const auto page : map_pages(any)) {
      const auto x = source_->bytes(std::uint64_t{page} * block_, block_);
      for (std::size_t i = 4; i < block_; i += 4) {
        for (int b = 0; b < 32 && n < map.size(); ++b, ++n) {
          map[n] = (be32(x, i) >> b & 1) != 0;
        }
      }
    }
    return map;
  }
  void save_map(EditSource& disk, const Map& map, bool any = false) const {
    std::size_t n = 2;
    for (const auto page : map_pages(any)) {
      auto x = source_->bytes(std::uint64_t{page} * block_, block_);
      const auto before = x;
      for (std::size_t i = 4; i < block_; i += 4) {
        auto bits = be32(x, i);
        for (int b = 0; b < 32 && n < map.size(); ++b, ++n) {
          bits = (bits & ~(1u << b)) | (map[n] ? 1u << b : 0u);
        }
        put32(x, i, bits);
      }
      if (x != before || !sums_to_zero(x)) {
        sum(x, 0);
        disk.write(*source_, std::uint64_t{page} * block_, x);
      }
    }
  }

  // ---- checking ----

  // A directory cache would have to be put right too: the disks that have one are only looked at.
  [[nodiscard]] std::string mend(const char* how) const { return type_ < 4 ? how : ""; }

  [[nodiscard]] static Name name_of(const Block& b) {
    const auto own = std::span(b).last(kName);
    return {own.begin() + 1, own.begin() + 1 + std::min<std::ptrdiff_t>(own[0], 30)};
  }

  void write_header(EditSource& disk, std::uint64_t at, Block b) const {
    sum(b);
    disk.write(*source_, at * block_, b);
  }

  // `above`: its path with a slash after it, or empty for the root.
  void check_folder(Faults& faults, BlockUse& use, std::uint64_t own, const std::string& above, int depth) const {
    const auto h = header(own);
    if (!h) {
      return;
    }
    const auto folder = above.empty() ? std::string{} : above.substr(0, above.size() - 1);
    if (type_ >= 4) { // the folder's cache: a chain of blocks
      std::set<std::uint64_t> seen;
      for (std::uint64_t at = word(*h, kExtension); at != 0 && at < blocks_ && seen.insert(at).second;) {
        (void)use.claim(at, folder);
        at = be32(source_->bytes(at * block_, block_), 16);
      }
    }
    for (std::size_t slot = 24; slot <= block_ - kLastPointer; slot += 4) {
      std::uint64_t before = own; // the block with the link that is being followed, and where in it
      std::size_t link = slot;
      std::set<std::uint64_t> seen;
      for (std::uint64_t at = be32(*h, slot); at != 0;) {
        const auto e = header(at);
        const bool again = !seen.insert(at).second;
        if (!e || again) {
          if (faults.add(folder,
                         again ? std::string("its list of names loops")
                               : std::format("a name in it leads to block {}, which isn't a file's or a folder's", at),
                         mend("the list ends there; files that came after it are looked for and put back"))) {
            auto b = *header(before);
            put32(b, link, 0);
            write_header(faults.disk(), before, std::move(b));
          }
          break;
        }
        const auto name = name_of(*e);
        const auto path = above + amiga_text(name);
        if (slot_of(name) != slot &&
            faults.add(path, "it is in the wrong place in its folder: the Amiga lists it, but can't open it",
                       mend("it is moved to where it belongs"))) {
          auto& disk = faults.disk();
          auto b = *header(before);
          put32(b, link, word(*e, kHashChain));
          write_header(disk, before, std::move(b));
          auto moved = *e;
          set(moved, kHashChain, 0);
          write_header(disk, at, std::move(moved));
          hang(disk, own, at, name);
          return; // the lists aren't what they were
        }
        check_entry(faults, use, at, *e, own, path, depth);
        before = at;
        link = block_ - kHashChain;
        at = word(*e, kHashChain);
      }
    }
  }

  void check_entry(Faults& faults, BlockUse& use, std::uint64_t at, const Block& e, std::uint64_t folder,
                   const std::string& path, int depth) const {
    const auto type = static_cast<std::int32_t>(word(e, kSecondaryType));
    const bool first = use.claim(at, path);
    const bool own_wrong = be32(e, 4) != at;
    if ((own_wrong || word(e, 12) != folder) &&
        faults.add(path,
                   own_wrong ? "its header says that it is another block" : "it says that it is in another folder",
                   mend("that is put right"))) {
      auto b = *header(at);
      put32(b, 4, static_cast<std::uint32_t>(at));
      set(b, 12, static_cast<std::uint32_t>(folder));
      write_header(faults.disk(), at, std::move(b));
    }
    if (type == 2) {
      if (first && depth < 32) {
        check_folder(faults, use, at, path + "/", depth + 1);
      }
    } else if (type == -3 && first) {
      check_file(faults, use, at, path);
    }
  }

  void check_file(Faults& faults, BlockUse& use, std::uint64_t own, const std::string& path) const {
    auto h = header(own);
    if (!h) {
      return;
    }
    const std::uint64_t size = word(*h, kSize), part = fast() ? block_ : block_ - 24;
    std::uint64_t held = 0;
    std::set<std::uint64_t> seen{own};
    auto at = own; // the header, and then each block that goes on with the list
    std::size_t listed = 0, from_end = kLastPointer;
    for (;;) {
      listed = 0;
      for (from_end = kLastPointer; from_end <= block_ - 24; from_end += 4) {
        const std::uint64_t data = word(*h, from_end);
        if (data < 2 || data >= blocks_) {
          break;
        }
        (void)use.claim(data, path);
        held += part;
        ++listed;
      }
      const std::uint64_t more = word(*h, kExtension);
      const bool full = from_end > block_ - 24;
      auto next = full && more != 0 && seen.insert(more).second ? header(more, kList) : std::nullopt;
      if (!next) {
        break;
      }
      (void)use.claim(more, path);
      h = std::move(next);
      at = more;
    }
    if (held >= size ||
        !faults.add(path,
                    std::format("only {} of its {} bytes can be found: its list of blocks is damaged", held, size),
                    mend("its length is put right"))) {
      return;
    }
    auto& disk = faults.disk();
    for (; from_end <= block_ - 24; from_end += 4) {
      set(*h, from_end, 0);
    }
    set(*h, kExtension, 0);
    put32(*h, 8, static_cast<std::uint32_t>(listed));
    write_header(disk, at, *h);
    auto head = *header(own);
    set(head, kSize, static_cast<std::uint32_t>(held));
    write_header(disk, own, std::move(head));
  }

  void check_map(Faults& faults, BlockUse& use) const {
    const auto r = header(root_);
    if (!r) {
      return;
    }
    const auto pages = map_pages(true);
    for (const auto page : pages) {
      use.reserve(page);
    }
    std::set<std::uint32_t> seen;
    for (auto more = word(*r, 96); more != 0 && more < blocks_ && seen.insert(more).second;) {
      use.reserve(more);
      more = be32(source_->bytes(std::uint64_t{more} * block_, block_), block_ - 4);
    }
    if (pages.size() * (block_ / 4 - 1) * 32 < blocks_ - 2) {
      use.note_shared(faults, false);
      faults.add({}, "its map of free blocks isn't all there: nothing can be saved on it");
      return;
    }
    const bool unfinished = word(*r, 200) == 0;
    const bool damaged = std::ranges::any_of(
        pages, [&](std::uint32_t p) { return !sums_to_zero(source_->bytes(std::uint64_t{p} * block_, block_)); });
    const auto map = load_map(true);
    if (!unfinished && !damaged) {
      find_lost(faults, use, map);
    }
    use.note_shared(faults, type_ < 4);
    if (faults.mended()) {
      return; // what is in the files that came back isn't known yet
    }
    const auto* how = "it is made anew from the files";
    bool write = false;
    if (unfinished) {
      write = faults.add({}, "its map of free blocks was never finished: the Amiga stopped while it was writing", how);
    } else if (damaged) {
      write = faults.add({}, "its map of free blocks is damaged", how);
    } else {
      write = use.compare_map(faults, 2, blocks_, [&](std::uint64_t b) { return map[static_cast<std::size_t>(b)]; });
    }
    if (!write) {
      return;
    }
    Map fresh(map.size());
    for (std::size_t b = 2; b < fresh.size(); ++b) {
      fresh[b] = !use.taken(b);
    }
    save_map(faults.disk(), fresh, true);
    auto root = *header(root_);
    set(root, 200, 0xFFFFFFFF);
    write_header(faults.disk(), root_, std::move(root));
  }

  // A file in no folder, on blocks the map has as used, wasn't deleted: its folder has lost it.
  void find_lost(Faults& faults, BlockUse& use, const Map& map) const {
    const auto lost = [&](std::uint64_t b) {
      if (map[static_cast<std::size_t>(b)] || use.taken(b)) {
        return false;
      }
      const auto e = header(b);
      const auto type = e ? static_cast<std::int32_t>(word(*e, kSecondaryType)) : 0;
      return e && be32(*e, 4) == b && (type == 2 || type == -3) && is_folder(word(*e, 12)) && use.taken(word(*e, 12));
    };
    for (std::uint64_t b = 2; b < blocks_; ++b) {
      if (!lost(b)) {
        continue;
      }
      auto e = *header(b);
      const auto name = name_of(e);
      const auto parent = std::uint64_t{word(e, 12)};
      Faults inside; // what is wrong in it is said once it is back
      check_entry(inside, use, b, e, parent, amiga_text(name), 0);
      if (faults.add(amiga_text(name), "it is on the disk, but its folder has lost it", mend("it is put back"))) {
        set(e, kHashChain, 0);
        write_header(faults.disk(), b, std::move(e));
        hang(faults.disk(), parent, b, name);
      }
    }
  }
  [[nodiscard]] bool is_folder(std::uint64_t at) const {
    const auto h = header(at);
    return h && (word(*h, kSecondaryType) == 1 || word(*h, kSecondaryType) == 2);
  }

  // A free block: from the root on, then from the start.
  std::uint64_t take(Map& map) const {
    for (std::size_t i = 0; i < map.size(); ++i) {
      const auto at = (static_cast<std::size_t>(root_) + i) % map.size();
      if (map[at]) {
        map[at] = false;
        return at;
      }
    }
    throw std::runtime_error("there isn't enough room on the disk");
  }
  [[nodiscard]] bool fast() const { return (type_ & 1) != 0; }
  [[nodiscard]] static std::uint32_t word(const Block& b, std::size_t from_end) { return be32(b, b.size() - from_end); }
  [[nodiscard]] static bool sums_to_zero(const Block& b) {
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < b.size(); i += 4) {
      sum += be32(b, i);
    }
    return sum == 0;
  }
  // A header block that is whole: its type right and its checksum good.
  [[nodiscard]] std::optional<Block> header(std::uint64_t at, std::uint32_t type = kHeader) const {
    if (at < 1 || at >= blocks_) {
      return std::nullopt;
    }
    Block b(block_);
    if (!source_->read(at * block_, b) || be32(b, 0) != type || !sums_to_zero(b)) {
      return std::nullopt;
    }
    return b;
  }
  [[nodiscard]] static std::string text(const Block& b, std::size_t from_end, std::size_t longest) {
    const auto at = b.size() - from_end;
    return amiga_text(std::span(b).subspan(at + 1, std::min<std::size_t>(b[at], longest)));
  }
  [[nodiscard]] static std::string date(const Block& b) {
    return amiga_date(word(b, kDate), word(b, kDate - 4), word(b, kDate - 8));
  }

  std::shared_ptr<const Source> source_;
  std::size_t block_;
  std::uint8_t type_ = 0;
  std::uint64_t blocks_ = 0, root_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_amiga_dos(std::shared_ptr<const Source> source) {
  for (const std::size_t block : {512, 1024, 2048, 4096}) {
    if (auto dos = std::make_unique<AmigaDos>(source, block); dos->plausible()) {
      return dos;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
