// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <functional>
#include <map>
#include <set>

// The Macintosh's two early filing systems: MFS, of the first 400K disks, which has no real folders, and HFS, whose
// folders and files are in a B-tree. From Inside Macintosh, volume II chapter 4, and Files chapter 2. A file has two
// forks; a resource fork is listed beside its file as "name.rsrc".

namespace vitrine::media {
namespace {

constexpr std::uint64_t kInformation = 1024; // the volume's own block
constexpr std::uint64_t kSector = 512;

std::string mac_text(std::span<const std::uint8_t> text) {
  static constexpr std::array<std::uint16_t, 128> kRoman = {
      0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5,
      0x00E7, 0x00E9, 0x00E8, 0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4,
      0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC, 0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6,
      0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8, 0x221E, 0x00B1, 0x2264, 0x2265,
      0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8, 0x00BF,
      0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5,
      0x0152, 0x0153, 0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044,
      0x00A4, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
      0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4, 0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9,
      0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};
  std::string s;
  for (const auto b : text) {
    const unsigned c = b < 0x80 ? b : kRoman[b - 0x80u];
    if (c < 0x20 || c == 0x7F) {
      s += std::format("{{{:02X}}}", c);
    } else if (c < 0x80) {
      s += static_cast<char>(c);
    } else if (c < 0x800) {
      s += static_cast<char>(0xC0 | c >> 6);
      s += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      s += static_cast<char>(0xE0 | c >> 12);
      s += static_cast<char>(0x80 | (c >> 6 & 0x3F));
      s += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return s;
}

std::string pascal(std::span<const std::uint8_t> d, std::size_t at, std::size_t longest) {
  return mac_text(d.subspan(at + 1, std::min<std::size_t>(d[at], longest)));
}

std::string mac_date(std::uint32_t seconds) { // since 1904, by the Macintosh's own clock
  if (seconds == 0) {
    return {};
  }
  const auto days = std::chrono::sys_days{std::chrono::January / 1 / 1904} + std::chrono::days{seconds / 86400};
  const std::chrono::year_month_day d{days};
  const auto rest = seconds % 86400;
  return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", static_cast<int>(d.year()),
                     static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day()), rest / 3600, rest / 60 % 60,
                     rest % 60);
}

std::string type_and_creator(std::span<const std::uint8_t> finder) {
  if (be32(finder, 0) == 0) {
    return {};
  }
  return "type " + mac_text(finder.first(4)) + ", creator " + mac_text(finder.subspan(4, 4));
}

// A fork: the whole of it in the runs that hold it.
struct Fork {
  std::uint64_t size = 0;
  std::vector<Range> runs; // in bytes of the disk
  std::string problem;
};

class MacFiles : public FilingSystem {
public:
  explicit MacFiles(std::shared_ptr<const Source> source) : source_(std::move(source)) {}

  [[nodiscard]] bool can_check() const override { return true; }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    if (file.where >= forks_.size()) {
      return data;
    }
    const auto& f = forks_[static_cast<std::size_t>(file.where)];
    data.problem = f.problem;
    std::uint64_t left = std::min(f.size, source_->size());
    for (const auto& run : f.runs) {
      const auto count = std::min(run.length, left);
      auto part = read_run(*source_, run.offset, count);
      for (const auto& b : part.bad) {
        data.bad.push_back({data.bytes.size() + b.offset, b.length});
      }
      if (data.problem.empty()) {
        data.problem = part.problem;
      }
      data.bytes.insert(data.bytes.end(), part.bytes.begin(), part.bytes.end());
      left -= count;
    }
    if (left != 0 && data.problem.empty()) {
      data.problem = "its list of blocks ends before its length";
    }
    return data;
  }

protected:
  void check_forks(Faults& faults, BlockUse& use, std::uint64_t allocation_start, std::uint64_t allocation_block,
                   const std::vector<FileEntry>& entries) const {
    for (const auto& entry : entries) {
      if (entry.folder) {
        continue;
      }
      const auto& fork = forks_[static_cast<std::size_t>(entry.where)];
      if (!fork.problem.empty()) {
        faults.add(entry.name, fork.problem);
        continue;
      }
      for (const auto& run : fork.runs) {
        if (run.offset >= source_->size() || run.offset + run.length > source_->size()) {
          faults.add(entry.name, "it runs past the end of the disk");
          continue;
        }
        if (run.offset < allocation_start || allocation_block == 0) {
          continue;
        }
        const auto first = (run.offset - allocation_start) / allocation_block;
        const auto count = (run.length + allocation_block - 1) / allocation_block;
        for (std::uint64_t block = first; block < first + count; ++block) {
          (void)use.claim(block, entry.name);
        }
      }
    }
  }

  // The entries of a file: itself, and its resource fork if it has one.
  void add(std::vector<FileEntry>& out, FileEntry f, Fork data, Fork resource) {
    f.size = data.size;
    f.where = forks_.size();
    forks_.push_back(std::move(data));
    auto r = f;
    out.push_back(std::move(f));
    if (resource.size != 0) {
      r.name += ".rsrc";
      r.size = resource.size;
      r.kind = "resource fork";
      r.where = forks_.size();
      forks_.push_back(std::move(resource));
      out.push_back(std::move(r));
    }
  }

  std::shared_ptr<const Source> source_;
  std::vector<Fork> forks_;
};

class Mfs : public MacFiles {
public:
  explicit Mfs(std::shared_ptr<const Source> source) : MacFiles(std::move(source)) {
    const auto v = source_->bytes(kInformation, kSector);
    const auto directory = be16(v, 14), length = be16(v, 16);
    blocks_ = be16(v, 18);
    block_ = be32(v, 20);
    first_ = be16(v, 28);
    label_ = pascal(v, 36, 27);
    if (be16(v, 0) != 0xD2D7 || block_ == 0 || block_ % kSector != 0 || block_ > 65536 || blocks_ == 0 ||
        blocks_ > 4094 || length == 0 || length > 256) {
      return;
    }
    free_ = std::uint64_t{be16(v, 34)} * block_;
    good_ = true;
    const auto map = source_->bytes(kInformation + 64, blocks_ * 3 / 2 + 2);
    next_.resize(blocks_ + 2);
    for (std::size_t i = 0; i < blocks_; ++i) { // twelve bits each
      const auto at = i * 3 / 2;
      next_[i + 2] = (i & 1) == 0 ? static_cast<std::uint32_t>(map[at]) << 4 | map[at + 1] >> 4
                                  : (map[at] & 15u) << 8 | map[at + 1];
    }
    for (std::uint64_t b = 0; b < length; ++b) {
      const auto d = source_->bytes((directory + b) * kSector, kSector);
      for (std::size_t at = 0; at + 51 < kSector && (d[at] & 0x80) != 0;) {
        const auto e = std::span(d).subspan(at);
        const std::size_t name = e[50];
        if (name == 0 || 51 + name > e.size()) {
          break;
        }
        FileEntry f;
        f.name = pascal(e, 50, 255);
        f.kind = type_and_creator(e.subspan(2, 16));
        f.attributes = (e[0] & 1) != 0 ? "locked" : "";
        f.date = mac_date(be32(e, 46));
        add(list_, std::move(f), fork(be16(e, 22), be32(e, 24)), fork(be16(e, 32), be32(e, 34)));
        at += (51 + name + 1) & ~std::size_t{1};
      }
    }
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "Macintosh MFS"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override { return list_; }

  void check(Faults& faults) const override {
    const auto v = source_->bytes(kInformation, kSector);
    const auto directory = be16(v, 14), length = be16(v, 16);
    BlockUse use(blocks_, "block");
    const auto allocation_start = std::uint64_t{first_} * kSector;
    if (directory * kSector >= allocation_start) {
      use.reserve((directory * kSector - allocation_start) / block_, (length * kSector + block_ - 1) / block_);
    }
    check_forks(faults, use, allocation_start, block_, list_);
    use.note_shared(faults, false);
  }

private:
  [[nodiscard]] Fork fork(std::uint32_t start, std::uint32_t size) const {
    Fork f;
    f.size = size;
    std::set<std::uint32_t> seen;
    for (std::uint64_t held = 0; held < size; held += block_) {
      if (start < 2 || start >= next_.size() || !seen.insert(start).second) {
        f.problem = "its chain of blocks is broken";
        break;
      }
      f.runs.push_back({first_ * kSector + std::uint64_t{start - 2} * block_, block_});
      start = next_[start];
    }
    return f;
  }

  bool good_ = false;
  std::uint32_t blocks_ = 0, block_ = 0;
  std::uint64_t first_ = 0, free_ = 0;
  std::string label_;
  std::vector<std::uint32_t> next_;
  std::vector<FileEntry> list_;
};

class Hfs : public MacFiles {
public:
  explicit Hfs(std::shared_ptr<const Source> source) : MacFiles(std::move(source)) {
    const auto v = source_->bytes(kInformation, kSector);
    block_ = be32(v, 20);
    first_ = be16(v, 28);
    if (be16(v, 0) != 0x4244 || block_ == 0 || block_ % kSector != 0 || be16(v, 18) == 0 || be16(v, 124) == 0x482B) {
      return; // 0x482B: only a wrapper round an HFS Plus volume
    }
    good_ = true;
    free_ = std::uint64_t{be16(v, 34)} * block_;
    allocation_blocks_ = static_cast<std::uint16_t>(be16(v, 18));
    label_ = pascal(v, 36, 27);
    const auto extents = fork(std::span(v).subspan(134), be32(v, 130), 0, 0);
    own_extents_ = extents;
    each_leaf(extents, [&](std::span<const std::uint8_t> r) {
      if (r.size() >= 20 && r[0] == 7) {
        more_[{be32(r, 2), r[1], be16(r, 6)}].assign(r.begin() + 8, r.begin() + 20);
      }
    });
    const auto catalogue = fork(std::span(v).subspan(150), be32(v, 146), 4, 0);
    own_catalogue_ = catalogue;
    each_leaf(catalogue, [&](std::span<const std::uint8_t> r) { catalogue_record(r); });
  }

  [[nodiscard]] bool plausible() const { return good_; }
  [[nodiscard]] std::string name() const override { return "Macintosh HFS"; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override { return free_; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    const auto it = folders_.find(folder == nullptr ? 2 : static_cast<std::uint32_t>(folder->more));
    return it != folders_.end() ? it->second : std::vector<FileEntry>();
  }

  void check(Faults& faults) const override {
    const auto allocation_start = std::uint64_t{first_} * kSector;
    BlockUse use(allocation_blocks_, "block");
    const auto reserve = [&](const Fork& fork) {
      for (const auto& run : fork.runs) {
        if (run.offset < allocation_start || run.offset >= source_->size()) {
          continue;
        }
        const auto first = (run.offset - allocation_start) / block_;
        const auto count = (run.length + block_ - 1) / block_;
        use.reserve(first, count);
      }
    };
    reserve(own_extents_);
    reserve(own_catalogue_);

    std::set<std::uint64_t> seen;
    std::vector<FileEntry> entries;
    const std::function<void(const FileEntry*)> walk = [&](const FileEntry* folder) {
      for (const auto& entry : list(folder)) {
        if (entry.folder) {
          if (seen.insert(entry.where).second) {
            walk(&entry);
          }
        } else {
          entries.push_back(entry);
        }
      }
    };
    walk(nullptr);
    check_forks(faults, use, allocation_start, block_, entries);
    use.note_shared(faults, false);
  }

private:
  void catalogue_record(std::span<const std::uint8_t> r) {
    const std::size_t key = r[0];
    if (key < 6 || key + 1 >= r.size() || 7u + r[6] > key + 1) {
      return;
    }
    const auto parent = be32(r, 2);
    const auto d = r.subspan((key + 2) & ~std::size_t{1});
    FileEntry f;
    f.name = pascal(r, 6, 31);
    if (d.size() >= 70 && d[0] == 1) {
      f.folder = true;
      f.more = be32(d, 6);
      f.date = mac_date(be32(d, 14));
      folders_[parent].push_back(std::move(f));
    } else if (d.size() >= 98 && d[0] == 2) {
      const auto number = be32(d, 20);
      f.kind = type_and_creator(d.subspan(4, 16));
      f.attributes = (d[2] & 1) != 0 ? "locked" : "";
      f.date = mac_date(be32(d, 48));
      add(folders_[parent], std::move(f), fork(d.subspan(74), be32(d, 26), number, 0),
          fork(d.subspan(86), be32(d, 36), number, 0xFF));
    }
  }

  // A fork from its first three runs, the rest found among the extents already read.
  [[nodiscard]] Fork fork(std::span<const std::uint8_t> runs, std::uint32_t size, std::uint32_t number,
                          std::uint8_t which) const {
    Fork f;
    f.size = size;
    std::uint64_t held = 0;
    std::uint32_t blocks = 0;
    while (held < size) {
      std::uint32_t here = 0;
      for (std::size_t i = 0; i < 12 && held < size; i += 4) {
        const auto count = be16(runs, i + 2);
        if (count != 0) {
          f.runs.push_back({first_ * kSector + std::uint64_t{be16(runs, i)} * block_, std::uint64_t{count} * block_});
          held += std::uint64_t{count} * block_;
          here += count;
        }
      }
      blocks += here;
      const auto it = more_.find({number, which, blocks});
      if (held < size && (here == 0 || it == more_.end())) {
        f.problem = "part of its list of blocks is missing";
        break;
      }
      if (held < size) {
        runs = it->second;
      }
    }
    return f;
  }

  // Calls `each` for every record of a B-tree's leaves, in order.
  template <typename F>
  void each_leaf(const Fork& tree, F&& each) const {
    std::vector<std::uint8_t> t;
    for (const auto& run : tree.runs) {
      const auto part =
          source_->bytes(run.offset, static_cast<std::size_t>(std::min<std::uint64_t>(run.length, 64u << 20)));
      t.insert(t.end(), part.begin(), part.end());
    }
    if (t.size() < kSector) {
      return;
    }
    std::set<std::uint32_t> seen;
    for (auto node = be32(t, 24);
         node != 0 && (std::uint64_t{node} + 1) * kSector <= t.size() && seen.insert(node).second;) {
      const auto n = std::span(t).subspan(std::size_t{node} * kSector, kSector);
      const std::size_t records = be16(n, 10);
      for (std::size_t i = 0; i < records && 2 * (i + 2) <= kSector - 14; ++i) {
        const std::size_t from = be16(n, kSector - 2 * (i + 1)), to = be16(n, kSector - 2 * (i + 2));
        if (n[8] == 0xFF && from >= 14 && to > from + 7 && to <= kSector) {
          each(n.subspan(from, to - from));
        }
      }
      node = be32(n, 0);
    }
  }

  bool good_ = false;
  std::uint32_t block_ = 0;
  std::uint16_t allocation_blocks_ = 0;
  std::uint64_t first_ = 0, free_ = 0;
  std::string label_;
  Fork own_extents_;
  Fork own_catalogue_;
  std::map<std::tuple<std::uint32_t, std::uint8_t, std::uint32_t>, std::vector<std::uint8_t>> more_;
  std::map<std::uint32_t, std::vector<FileEntry>> folders_;
};

} // namespace

std::unique_ptr<FilingSystem> open_mac(std::shared_ptr<const Source> source) {
  if (source->size() < 4 * kSector) {
    return nullptr;
  }
  const auto mark = be16(source->bytes(kInformation, 2), 0);
  if (mark == 0xD2D7) {
    auto files = std::make_unique<Mfs>(std::move(source));
    return files->plausible() ? std::move(files) : nullptr;
  }
  if (mark == 0x4244) {
    auto files = std::make_unique<Hfs>(std::move(source));
    return files->plausible() ? std::move(files) : nullptr;
  }
  return nullptr;
}

} // namespace vitrine::media
