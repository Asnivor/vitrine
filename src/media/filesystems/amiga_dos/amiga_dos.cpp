// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <set>

// AmigaDOS's own filing systems, the old (OFS) and the fast (FFS), on floppies and on hard disk partitions. From the
// AmigaDOS Technical Reference Manual's chapter on the disk structure.

namespace vitrine::media {
namespace {

// Offsets from a block's end, as a header block of any size has them.
constexpr std::size_t kSecondaryType = 4, kExtension = 8, kHashChain = 16, kName = 80, kDate = 92, kComment = 184,
                      kSize = 188, kProtect = 192, kLastPointer = 204;
constexpr std::uint32_t kHeader = 2, kList = 16;

std::string latin1(std::span<const std::uint8_t> text) {
  std::string out;
  for (const std::uint8_t c : text) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
      out += std::format("{{{:02X}}}", c);
    } else if (c < 0x80) {
      out += static_cast<char>(c);
    } else {
      out += static_cast<char>(0xC0 | c >> 6);
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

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
        f.attributes = protection(word(*e, kProtect));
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

private:
  using Block = std::vector<std::uint8_t>;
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
    return latin1(std::span(b).subspan(at + 1, std::min<std::size_t>(b[at], longest)));
  }
  [[nodiscard]] static std::string protection(std::uint32_t bits) {
    // the first four are set to forbid, the rest to say so
    std::string s;
    static constexpr std::string_view kLetters = "hsparwed";
    for (std::size_t i = 0; i < 8; ++i) {
      const bool set = (bits >> (7 - i) & 1) != 0;
      s += set == (i < 4) ? kLetters[i] : '-';
    }
    return s == "----rwed" ? std::string() : s;
  }
  [[nodiscard]] static std::string date(const Block& b) {
    const auto days = word(b, kDate), minutes = word(b, kDate - 4), ticks = word(b, kDate - 8);
    if (days == 0 || days > 60000 || minutes >= 1440 || ticks >= 3000) {
      return {};
    }
    const std::chrono::year_month_day d{std::chrono::sys_days{std::chrono::January / 1 / 1978} +
                                        std::chrono::days{days}};
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", static_cast<int>(d.year()),
                       static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day()), minutes / 60, minutes % 60,
                       ticks / 50);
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
