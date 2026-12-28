// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/amiga_dos/amiga_text.h"
#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>

// The Professional File System of the Amiga's hard disks (PFS3). Written from a description of its layout in prose
// (docs/pfs3.md), and from what real volumes hold; no one else's code was read for it.
//
// A volume starts with a reserved area for everything that isn't a file's contents, in blocks of 1K or more. Runs of
// blocks are described by anodes: a length, a start and the number of the next. A file, and a folder, is a chain of
// them.

namespace vitrine::media {
namespace {

constexpr std::uint32_t kPfs1 = 0x50465301, kPfs2 = 0x50465302;
constexpr std::uint32_t kSplitAnodes = 1u << 1, kDirectoryExtension = 1u << 2, kSuperIndex = 1u << 7;
constexpr std::uint32_t kRootAnode = 5;
constexpr std::size_t kBlockHead = 12; // of an index block; an anode block's is 16, a folder's 20

enum : int { kFolder = 2, kSoftLink = 3, kFolderLink = 4, kFile = -3, kFileLink = -4, kRollover = -16 };

struct Anode {
  std::uint32_t length = 0, start = 0, next = 0;
};

class Pfs3 : public FilingSystem {
public:
  Pfs3(std::shared_ptr<const Source> source, std::uint32_t sector) : source_(std::move(source)), sector_(sector) {
    const auto r = source_->bytes(std::uint64_t{2} * sector_, 512);
    type_ = be32(r, 0);
    mode_ = be32(r, 4);
    label_ = amiga_text(std::span(r).subspan(21, std::min<std::size_t>(r[20], 31)));
    last_reserved_ = be32(r, 52);
    first_reserved_ = be32(r, 56);
    reserved_ = be16(r, 64);
    free_ = be32(r, 68);
    kept_free_ = be32(r, 72);
    sectors_ = be32(r, 84);
    if (!plausible()) {
      return;
    }
    indexes_ = (reserved_ - kBlockHead) / 4;
    anodes_ = (reserved_ - 16) / 12;
    if ((mode_ & kSuperIndex) != 0) {
      // the root extension leads to the superindexes, and they to the indexes
      if (const auto x = reserved_block(be32(r, 88), "EX")) {
        for (std::size_t at = 64; at < 128; at += 4) {
          roots_.push_back(be32(*x, at));
        }
      }
    } else {
      for (std::size_t at = 116; at < 512; at += 4) {
        roots_.push_back(be32(r, at));
      }
    }
  }

  [[nodiscard]] bool plausible() const {
    return (type_ == kPfs1 || type_ == kPfs2) && first_reserved_ == 2 && last_reserved_ > first_reserved_ &&
           last_reserved_ < sectors_ && sectors_ <= source_->size() / sector_ + 1 && reserved_ >= 512 &&
           reserved_ <= 32768 && reserved_ % sector_ == 0;
  }

  [[nodiscard]] std::string name() const override { return "PFS3"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    return std::uint64_t{free_ - std::min(free_, kept_free_)} * sector_;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> out;
    each_entry(folder == nullptr ? kRootAnode : static_cast<std::uint32_t>(folder->where), [&](const Entry& e) {
      FileEntry f;
      f.name = e.name;
      f.where = e.anode;
      f.more = e.size;
      f.size = e.size;
      f.folder = e.type == kFolder || e.type == kFolderLink;
      f.date = e.date;
      f.attributes = amiga_protection(e.protection);
      f.comment = e.comment;
      if (e.type == kSoftLink) {
        const auto to = read(f);
        f.kind = "link to " + amiga_text(std::span(to.bytes).first(static_cast<std::size_t>(
                                  std::ranges::find(to.bytes, std::uint8_t{0}) - to.bytes.begin())));
      } else if (e.type == kFolderLink || e.type == kFileLink) {
        f.kind = "hard link";
        f.where = e.link; // the object's own chain; its length is in its own folder's entry
        if (const auto size = linked_size(e)) {
          f.size = f.more = *size;
        }
      } else if (e.type == kRollover) {
        f.kind = "rollover file";
      } else if (e.type != kFile && e.type != kFolder) {
        f.kind = std::format("type {}", e.type);
      }
      if (f.folder) {
        f.size = 0;
      }
      out.push_back(std::move(f));
      return true;
    });
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    const auto size = std::min(file.more, source_->size());
    data.bytes.resize(static_cast<std::size_t>(size));
    std::uint64_t done = 0;
    data.problem = each_run(static_cast<std::uint32_t>(file.where), [&](const Anode& a) {
      const auto count = std::min(std::uint64_t{a.length} * sector_, size - done);
      if (count != 0 &&
          !source_->read(
              std::uint64_t{a.start} * sector_,
              std::span(data.bytes).subspan(static_cast<std::size_t>(done), static_cast<std::size_t>(count)))) {
        data.bad.push_back({done, count});
      }
      done += count;
      return done < size;
    });
    if (data.problem.empty() && done < size) {
      data.problem = "its chain ends before its length";
    }
    data.bytes.resize(static_cast<std::size_t>(done));
    return data;
  }

  [[nodiscard]] bool can_check() const override { return true; }

  void check(Faults& faults) const override {
    BlockUse use(sectors_, "sector");
    if (first_reserved_ <= last_reserved_ && last_reserved_ < sectors_) {
      use.reserve(first_reserved_, last_reserved_ - first_reserved_ + 1);
    }
    std::set<std::uint32_t> folders;
    check_folder(faults, use, kRootAnode, "", 0, folders);
    use.note_shared(faults, false);
    if (faults.mended()) {
      return;
    }
    std::uint64_t free = 0;
    for (std::uint64_t sector = 0; sector < sectors_; ++sector) {
      free += use.taken(sector) ? 0 : 1;
    }
    const std::uint64_t kept = std::min(free_, kept_free_);
    const std::uint64_t counted = free_ - kept;
    if (counted != free) {
      faults.add({}, std::format("it says {} are free, but {} are free of files",
                                 counted == 1 ? "1 sector" : std::format("{} sectors", counted),
                                 free == 1 ? "1 sector" : std::format("{} sectors", free)));
    }
  }

private:
  struct Entry {
    int type = 0;
    std::uint32_t anode = 0, protection = 0, link = 0;
    std::uint64_t size = 0;
    std::string name, comment, date;
  };

  bool check_chain(Faults& faults, BlockUse& use, std::uint32_t number, const std::string& path) const {
    std::set<std::uint32_t> seen;
    while (number != 0) {
      const auto a = anode(number);
      if (!a) {
        faults.add(path, "its chain of blocks is broken");
        return false;
      }
      if (!seen.insert(number).second) {
        faults.add(path, "its chain of blocks loops");
        return false;
      }
      if (a->length != 0) {
        const std::uint64_t start = a->start;
        const std::uint64_t length = a->length;
        if (a->start == 0xFFFFFFFF || start >= sectors_ || length > sectors_ - start) {
          faults.add(path, "its chain of blocks leaves the disk");
          return false;
        }
        for (std::uint64_t sector = start; sector < start + length; ++sector) {
          (void)use.claim(sector, path);
        }
      }
      number = a->next;
    }
    return true;
  }

  void check_folder(Faults& faults, BlockUse& use, std::uint32_t folder, const std::string& above, int depth,
                    std::set<std::uint32_t>& seen_folders) const {
    if (depth >= 32 || !seen_folders.insert(folder).second) {
      return;
    }
    const std::string folder_path = above.empty() ? above : above.substr(0, above.size() - 1);
    const auto problem = each_run(folder, [&](const Anode& run) {
      if (run.start == 0xFFFFFFFF || run.length == 0) {
        return false;
      }
      const std::uint64_t block_count = reserved_ / sector_;
      for (std::uint32_t i = 0; i < run.length; ++i) {
        const std::uint64_t sector =
            static_cast<std::uint64_t>(run.start) + static_cast<std::uint64_t>(i) * block_count;
        if (sector > 0xFFFFFFFF) {
          faults.add(folder_path, "a directory block leaves the disk");
          return false;
        }
        const auto block = reserved_block(static_cast<std::uint32_t>(sector), "DB");
        if (!block) {
          faults.add(folder_path, "a directory block is damaged");
          return false;
        }
        for (std::size_t at = 20; at + 18 <= block->size() && (*block)[at] != 0;) {
          const std::size_t length = (*block)[at];
          if (length < 20 || at + length > block->size()) {
            faults.add(folder_path, "a directory entry is damaged");
            break;
          }
          const auto e = entry(std::span(*block).subspan(at, length));
          if (e) {
            const std::string path = above + e->name;
            if (e->type == kFile || e->type == kRollover || e->type == kSoftLink) {
              if (check_chain(faults, use, e->anode, path)) {
                FileEntry file;
                file.name = e->name;
                file.where = e->anode;
                file.more = e->size;
                const auto data = read(file);
                if (!data.problem.empty()) {
                  faults.add(path, data.problem);
                } else if (!data.bad.empty()) {
                  faults.add(path, "it has unreadable sectors");
                }
              }
            } else if (e->type == kFolder) {
              check_folder(faults, use, e->anode, path + "/", depth + 1, seen_folders);
            }
          }
          at += length;
        }
      }
      return true;
    });
    if (!problem.empty()) {
      faults.add(folder_path, problem);
    }
  }

  // A block of the reserved area, if it is where one can be and is the kind it should be.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> reserved_block(std::uint32_t sector, const char* id) const {
    if (sector < first_reserved_ || sector > last_reserved_) {
      return std::nullopt;
    }
    std::vector<std::uint8_t> block(reserved_);
    if (!source_->read(std::uint64_t{sector} * sector_, block) || block[0] != static_cast<std::uint8_t>(id[0]) ||
        block[1] != static_cast<std::uint8_t>(id[1])) {
      return std::nullopt;
    }
    return block;
  }

  [[nodiscard]] std::optional<Anode> anode(std::uint32_t number) const {
    const bool split = (mode_ & kSplitAnodes) != 0;
    const std::uint32_t sequence = split ? number >> 16 : number / anodes_;
    const std::uint32_t slot = split ? number & 0xFFFF : number % anodes_;
    if (slot >= anodes_) {
      return std::nullopt;
    }
    if (sequence != held_number_) {
      auto index = sequence / indexes_;
      std::uint32_t at = 0;
      if ((mode_ & kSuperIndex) != 0) {
        const auto super = index / indexes_;
        const auto block = super < roots_.size() ? reserved_block(roots_[super], "SB") : std::nullopt;
        if (!block) {
          return std::nullopt;
        }
        at = be32(*block, kBlockHead + 4 * std::size_t{index % indexes_});
      } else if (index < roots_.size()) {
        at = roots_[index];
      }
      const auto block = reserved_block(at, "IB");
      auto held =
          block ? reserved_block(be32(*block, kBlockHead + 4 * std::size_t{sequence % indexes_}), "AB") : std::nullopt;
      if (!held) {
        return std::nullopt;
      }
      held_ = std::move(*held);
      held_number_ = sequence;
    }
    const auto at = 16 + 12 * std::size_t{slot};
    return Anode{be32(held_, at), be32(held_, at + 4), be32(held_, at + 8)};
  }

  // Calls `each` for every run of a chain until it returns false. Returns what is wrong with the chain, or nothing.
  template <typename F>
  std::string each_run(std::uint32_t number, F&& each) const {
    std::set<std::uint32_t> seen;
    while (number != 0) {
      const auto a = anode(number);
      if (!a) {
        return "its chain of blocks is broken";
      }
      if (!seen.insert(number).second) {
        return "its chain of blocks loops";
      }
      if (a->length != 0 && a->start != 0xFFFFFFFF && !each(*a)) {
        return {};
      }
      number = a->next;
    }
    return {};
  }

  // Calls `each` for every entry of a folder until it returns false.
  template <typename F>
  void each_entry(std::uint32_t folder, F&& each) const {
    (void)each_run(folder, [&](const Anode& run) {
      for (std::uint32_t i = 0; i < run.length; ++i) {
        const auto block = reserved_block(run.start + i * (reserved_ / sector_), "DB");
        if (!block) {
          return false;
        }
        for (std::size_t at = 20; at + 18 <= block->size() && (*block)[at] != 0;) {
          const std::size_t length = (*block)[at];
          if (length < 20 || at + length > block->size()) {
            break;
          }
          if (const auto e = entry(std::span(*block).subspan(at, length)); e && !each(*e)) {
            return false;
          }
          at += length;
        }
      }
      return true;
    });
  }

  [[nodiscard]] std::optional<Entry> entry(std::span<const std::uint8_t> d) const {
    Entry e;
    const std::size_t name = d[17];
    if (name == 0 || 18 + name >= d.size()) {
      return std::nullopt;
    }
    e.type = static_cast<std::int8_t>(d[1]);
    e.anode = be32(d, 2);
    e.size = be32(d, 6);
    e.date = amiga_date(be16(d, 10), be16(d, 12), be16(d, 14));
    e.protection = d[16];
    e.name = amiga_text(d.subspan(18, name));
    const std::size_t comment = d[18 + name];
    if (19 + name + comment > d.size()) {
      return e;
    }
    e.comment = amiga_text(d.subspan(19 + name, comment));
    if ((mode_ & kDirectoryExtension) != 0) {
      // more fields at the end, told by a mask in the last word; those that are 0 are left out
      std::array<std::uint32_t, 11> extra = {};
      const auto mask = be16(d, d.size() - 2);
      auto at = d.size() - 2;
      const auto floor = (19 + name + comment + 1) & ~std::size_t{1};
      for (std::size_t i = 0; i < extra.size(); ++i) {
        if ((mask >> i & 1) != 0) {
          if (at < floor + 2) {
            return e; // no room: there is no extension after all
          }
          at -= 2;
          extra[i] = be16(d, at);
        }
      }
      e.link = extra[0] << 16 | extra[1];
      e.protection |= extra[4] << 16 | extra[5];
      e.size |= std::uint64_t{extra[10]} << 32;
    }
    return e;
  }

  // The length of the file a hard link stands for, from the folder its own entry is in.
  [[nodiscard]] std::optional<std::uint64_t> linked_size(const Entry& link) const {
    const auto node = anode(link.anode); // not a run of blocks: the object's folder, the link's, the next link
    std::optional<std::uint64_t> size;
    if (node) {
      each_entry(node->length, [&](const Entry& e) {
        if (e.anode == link.link && e.type != kFileLink && e.type != kFolderLink) {
          size = e.size;
        }
        return !size;
      });
    }
    return size;
  }

  std::shared_ptr<const Source> source_;
  std::uint32_t sector_;
  std::uint32_t type_ = 0, mode_ = 0, last_reserved_ = 0, first_reserved_ = 0, reserved_ = 0, free_ = 0, kept_free_ = 0,
                sectors_ = 0, indexes_ = 1, anodes_ = 1;
  std::string label_;
  std::vector<std::uint32_t> roots_;       // of the anode indexes: the superindexes, or the indexes themselves
  mutable std::vector<std::uint8_t> held_; // the anode block read last
  mutable std::uint32_t held_number_ = 0xFFFFFFFF;
};

} // namespace

std::unique_ptr<FilingSystem> open_pfs3(std::shared_ptr<const Source> source) {
  for (const std::uint32_t sector : {512u, 1024u, 2048u, 4096u}) {
    auto files = std::make_unique<Pfs3>(source, sector);
    if (files->plausible()) {
      return files;
    }
  }
  return nullptr;
}

} // namespace vitrine::media
