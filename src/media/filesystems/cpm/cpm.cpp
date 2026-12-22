// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <numeric>

// CP/M's filing system as Amstrad's machines have it: the CPC's data and system formats (told by their sector numbers),
// and the PCW's and Spectrum +3's, whose first sector describes the disk (the +3 manual's "disk specification"). A disk
// is blocks of 1K or more after the reserved tracks, the directory in the first of them; a file is one directory entry
// or several, each with the numbers of up to 16 blocks.

namespace vitrine::media {
namespace {

struct Shape {
  std::uint64_t start = 0;    // of the first block
  std::uint32_t block = 1024; // bytes
  std::uint32_t blocks = 0;
  std::uint32_t directory = 2; // blocks
  const char* name = "";
};

std::optional<Shape> shape_of(const Source& source, const FluxLayout& layout) {
  if (layout.sector_size != 512 || layout.sectors == 0) {
    return std::nullopt;
  }
  const std::uint64_t track = static_cast<std::uint64_t>(layout.sectors) * 512;
  Shape s;
  std::uint64_t size = source.size();
  if (layout.first_sector == 0xC1) {
    s.name = "CP/M (CPC data format)";
  } else if (layout.first_sector == 0x41) {
    s.name = "CP/M (CPC system format)";
    s.start = 2 * track * static_cast<unsigned>(layout.sides);
  } else if (layout.first_sector == 1) {
    const auto d = source.bytes(0, 512);
    // type, sidedness, tracks, sectors, sector size, reserved tracks, block size, directory blocks
    const bool described = d[0] <= 3 && (d[1] & 0x7F) <= 2 && d[2] >= 35 && d[2] <= 85 && d[3] == layout.sectors &&
                           d[4] == 2 && d[5] <= 8 && d[6] >= 3 && d[6] <= 6 && d[7] >= 1 && d[7] <= 16;
    // the +3's own format may be left undescribed: its first ten bytes are then all the same
    const bool blank = layout.sectors == 9 && layout.sides == 1 && layout.cylinders <= 43 &&
                       std::ranges::all_of(std::span(d).first(10), [&](std::uint8_t b) { return b == d[0]; });
    if (!described && !blank) {
      return std::nullopt;
    }
    s.name = "+3DOS or CP/M Plus";
    if (described && !blank) {
      if ((d[1] & 0x7F) == 2) {
        return std::nullopt; // the second side runs backwards: not laid out like this
      }
      s.start = d[5] * track;
      s.block = 128u << d[6];
      s.directory = d[7];
      size = std::min(size, static_cast<std::uint64_t>(d[2]) * ((d[1] & 3) != 0 ? 2u : 1u) * track);
    } else {
      s.start = track; // the PCW's and +3's own 173K
    }
  } else {
    return std::nullopt;
  }
  if (size <= s.start + s.block) {
    return std::nullopt;
  }
  s.blocks = static_cast<std::uint32_t>((size - s.start) / s.block);
  return s;
}

class Cpm : public FilingSystem {
public:
  Cpm(std::shared_ptr<const Source> source, const Shape& shape) : source_(std::move(source)), s_(shape) {
    wide_ = s_.blocks > 256;
    const auto d = source_->bytes(s_.start, std::size_t{s_.directory} * s_.block);
    for (std::size_t i = 0; i + 32 <= d.size(); i += 32) {
      Entry e;
      std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(i), 32, e.begin());
      if (e[0] == 0xE5) {
        continue;
      }
      if (e[0] > 0x21) {
        ++wrong_;
        continue;
      }
      if (e[0] == 0x20) {
        for (std::size_t c = 1; c < 12; ++c) {
          label_ += static_cast<char>(std::clamp<int>(e[c] & 0x7F, 0x20, 0x7E));
        }
        label_.erase(label_.find_last_not_of(' ') + 1);
      } else if (e[0] < 16) {
        const bool letters =
            std::all_of(e.begin() + 1, e.begin() + 12, [](std::uint8_t c) { return (c & 0x7F) >= 0x20 && c != 0x7F; });
        const auto used = blocks_of(e);
        const bool inside = std::ranges::all_of(used, [&](std::uint32_t b) { return b < s_.blocks; });
        wrong_ += letters && inside ? 0 : 1;
        if (letters && inside) {
          std::string key(1, static_cast<char>(e[0]));
          for (std::size_t c = 1; c < 12; ++c) {
            key += static_cast<char>(e[c] & 0x7F);
          }
          files_[key].push_back(e);
        }
      }
    }
    for (auto& [key, extents] : files_) {
      std::ranges::sort(extents, {}, [](const Entry& e) { return number(e); });
    }
  }

  [[nodiscard]] bool plausible() const { return wrong_ * 8 <= static_cast<int>(files_.size()); }
  [[nodiscard]] std::string name() const override { return s_.name; }
  [[nodiscard]] std::string label() const override { return label_; }
  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::vector<bool> used(s_.blocks);
    std::fill_n(used.begin(), std::min(s_.directory, s_.blocks), true);
    for (const auto& [key, extents] : files_) {
      for (const auto& e : extents) {
        for (const auto b : blocks_of(e)) {
          used[b] = used[b] || b != 0;
        }
      }
    }
    return static_cast<std::uint64_t>(std::ranges::count(used, false)) * s_.block;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* /*folder*/) const override {
    std::vector<FileEntry> out;
    std::uint64_t n = 0;
    for (const auto& [key, extents] : files_) {
      FileEntry f;
      std::string name = key.substr(1, 8), extension = key.substr(9, 3);
      name.erase(name.find_last_not_of(' ') + 1);
      extension.erase(extension.find_last_not_of(' ') + 1);
      f.name = extension.empty() ? name : name + "." + extension;
      if (key[0] != 0) {
        f.comment = std::format("user {}", static_cast<int>(key[0]));
      }
      const auto& e = extents.front();
      for (const auto& [at, text] : {std::pair{9u, "read-only"}, std::pair{10u, "hidden"}, std::pair{11u, "archive"}}) {
        if ((e[at] & 0x80) != 0) {
          f.attributes += (f.attributes.empty() ? "" : ", ") + std::string(text);
        }
      }
      f.where = n++;
      f.size = extent_end(extents.back());
      describe(f, extents);
      out.push_back(std::move(f));
    }
    return out;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    FileData data;
    if (file.where >= files_.size()) {
      return data;
    }
    const auto& extents = std::next(files_.begin(), static_cast<std::ptrdiff_t>(file.where))->second;
    data.bytes.resize(static_cast<std::size_t>(extent_end(extents.back())));
    std::vector<bool> filled(data.bytes.size() / s_.block + 1);
    for (const auto& e : extents) {
      const auto first = number(e) / per_entry() * per_entry() * 16384ull;
      const auto used = blocks_of(e);
      for (std::size_t i = 0; i < used.size(); ++i) {
        const auto at = first + i * s_.block;
        if (used[i] == 0 || at >= data.bytes.size()) {
          continue;
        }
        const auto count = std::min<std::size_t>(s_.block, data.bytes.size() - static_cast<std::size_t>(at));
        if (!source_->read(s_.start + std::uint64_t{used[i]} * s_.block,
                           std::span(data.bytes).subspan(static_cast<std::size_t>(at), count))) {
          data.bad.push_back({at, count});
        }
        filled[static_cast<std::size_t>(at / s_.block)] = true;
      }
    }
    if (file.size < data.bytes.size()) { // +3DOS's header knows the length to the byte
      data.bytes.resize(static_cast<std::size_t>(file.size));
      std::erase_if(data.bad, [&](const Range& r) { return r.offset >= file.size; });
    }
    for (std::size_t i = 0; i * s_.block < data.bytes.size(); ++i) {
      if (!filled[i]) {
        data.problem = "it has holes: parts that were never written";
      }
    }
    return data;
  }

private:
  using Entry = std::array<std::uint8_t, 32>;

  // An entry's 16K extent, counting from the file's start.
  [[nodiscard]] static std::uint32_t number(const Entry& e) { return (e[14] & 0x3Fu) * 32 + (e[12] & 0x1Fu); }
  [[nodiscard]] std::vector<std::uint32_t> blocks_of(const Entry& e) const {
    std::vector<std::uint32_t> out;
    for (std::size_t i = 16; i < 32; i += wide_ ? 2 : 1) {
      out.push_back(wide_ ? le16(e, i) : e[i]);
    }
    return out;
  }
  // How many 16K extents one entry covers.
  [[nodiscard]] std::uint32_t per_entry() const { return std::max(1u, (wide_ ? 8u : 16u) * s_.block / 16384); }
  [[nodiscard]] static std::uint64_t extent_end(const Entry& e) {
    return number(e) * 16384ull + std::min<std::uint64_t>(e[15], 128) * 128;
  }
  // What the file's own header says: +3DOS's or AMSDOS's.
  void describe(FileEntry& f, const std::vector<Entry>& extents) const {
    const auto first = blocks_of(extents.front()).front();
    if (first == 0) {
      return;
    }
    const auto h = source_->bytes(s_.start + std::uint64_t{first} * s_.block, 128);
    const auto sum = [&](std::size_t count) {
      return std::accumulate(h.begin(), h.begin() + static_cast<std::ptrdiff_t>(count), 0u);
    };
    if (std::equal(h.begin(), h.begin() + 9, "PLUS3DOS\x1A") && (sum(127) & 0xFF) == h[127]) {
      static constexpr std::array<const char*, 4> kKinds = {"BASIC", "number array", "character array", "CODE"};
      f.kind = std::string("+3DOS ") + (h[15] < 4 ? kKinds[h[15]] : "file");
      if (h[15] == 3) {
        f.kind += std::format(" {},{}", le16(h, 18), le16(h, 16));
      } else if (h[15] == 0 && le16(h, 18) < 10000) {
        f.kind += std::format(" LINE {}", le16(h, 18));
      }
      f.size = std::min<std::uint64_t>(f.size, le32(h, 11));
    } else if (le16(h, 67) == (sum(67) & 0xFFFF) && sum(67) != 0) {
      static constexpr std::array<const char*, 4> kKinds = {"BASIC", "binary", "screen", "ASCII"};
      f.kind = std::string("AMSDOS ") + kKinds[h[18] >> 1 & 3];
      if ((h[18] & 1) != 0) {
        f.kind += ", protected";
      }
      if ((h[18] >> 1 & 3) == 1) {
        f.kind += std::format(" &{:04X},&{:04X},&{:04X}", le16(h, 21), le16(h, 24), le16(h, 26));
      }
    }
  }

  std::shared_ptr<const Source> source_;
  Shape s_;
  bool wide_ = false; // more than 256 blocks: two bytes each
  std::map<std::string, std::vector<Entry>> files_;
  std::string label_;
  int wrong_ = 0;
};

} // namespace

std::unique_ptr<FilingSystem> open_cpm(std::shared_ptr<const Source> source, const FluxLayout& layout) {
  const auto shape = shape_of(*source, layout);
  if (!shape) {
    return nullptr;
  }
  auto cpm = std::make_unique<Cpm>(std::move(source), *shape);
  return cpm->plausible() ? std::move(cpm) : nullptr;
}

} // namespace vitrine::media
