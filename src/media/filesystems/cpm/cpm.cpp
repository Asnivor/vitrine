// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "media/check/faults.h"
#include "media/filesystems/filing_system.h"
#include "media/volume/edit_source.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// CP/M's filing system as Amstrad's machines have it: the CPC's data and system formats (told by their sector numbers),
// and the PCW's and Spectrum +3's, whose first sector describes the disk (the +3 manual's "disk specification"). A disk
// is blocks of 1K or more after the reserved tracks, the directory in the first of them; a file is one directory entry
// or several, each with the numbers of up to 16 blocks. The disks of devices/storage/floppy/formats/cpm say nothing
// of themselves, so they are told by a directory in the place where theirs is.

namespace vitrine::media {
namespace {

struct Shape {
  std::uint64_t start = 0;    // of the first block
  std::uint32_t block = 1024; // bytes
  std::uint32_t blocks = 0;
  std::uint32_t directory = 2; // blocks
  std::uint32_t entries = 0;   // that the machine uses of it; 0: all
  bool words = false;          // a block's number has two bytes, few as they are
  bool hc_basic = false;       // CpmDiskFormat::hc_basic
  bool tpm_dates = false;      // entries that hold the dates of others (E1)
  std::string name;
};

// The Korvet's: the first sector has the parameters CP/M's BIOS keeps for a disk (CP/M 2.2 Alteration Guide, the disk
// parameter block), from byte 16 on.
std::optional<Shape> korvet_shape(const Source& source, const FluxLayout& layout) {
  constexpr std::uint32_t kEntry = 32;
  if (layout.sectors != 5 || layout.first_sector != 1) {
    return std::nullopt;
  }
  const auto d = source.bytes(0, 32);
  const std::uint32_t records = le16(d, 16);
  const std::uint32_t shift = d[18];
  if (records * 128 != 5 * 1024 || shift < 3 || shift > 5) {
    return std::nullopt;
  }
  Shape s;
  s.name = "CP/M (Korvet)";
  s.start = std::uint64_t{le16(d, 29) & 0xFF} * records * 128;
  s.block = 128u << shift;
  s.directory = (le16(d, 23) + 1) * kEntry / s.block;
  if (source.size() <= s.start + s.block || s.directory == 0) {
    return std::nullopt;
  }
  s.blocks = std::min(le16(d, 21) + 1, static_cast<std::uint32_t>((source.size() - s.start) / s.block));
  return s;
}

std::optional<Shape> shape_of(const Source& source, const FluxLayout& layout) {
  if (layout.sector_size == 1024) {
    return korvet_shape(source, layout);
  }
  if (layout.sector_size != 512 || layout.sectors == 0) {
    return std::nullopt;
  }
  const std::uint64_t track = static_cast<std::uint64_t>(layout.sectors) * 512;
  Shape s;
  std::uint64_t size = source.size();
  if (layout.first_sector == 0 && layout.sectors == 10 && layout.sides == 1) {
    s.name = "Xtal DOS (Tatung Einstein)"; // CP/M's directory after two tracks; block numbers as on its larger disks
    s.start = 2 * track;
    s.block = 2048;
    s.directory = 1;
    s.words = true;
  } else if (layout.first_sector == 0xC1) {
    s.name = "CP/M (CPC data format)";
  } else if (layout.first_sector == 0x41) {
    s.name = "CP/M (CPC system format)";
    s.start = 2 * track * static_cast<unsigned>(layout.sides);
  } else if (layout.first_sector == 1) {
    const auto d = source.bytes(0, 512);
    // type, sidedness, tracks, sectors, sector size, reserved tracks, block size, directory blocks
    // the Lynx's: two reserved tracks, the maker's name in the first sector (MAME's software list has 15)
    static constexpr std::string_view kLynx = "Lynx disks, Copyright";
    if (layout.sectors == 10 && layout.sides == 1 && layout.cylinders == 40 &&
        !std::ranges::search(std::span(d).first(64), kLynx, {}, [](std::uint8_t c) {
           return static_cast<char>(c);
         }).empty()) {
      s.name = "CP/M (Lynx)";
      s.start = 2 * track;
      s.blocks = static_cast<std::uint32_t>((size - s.start) / s.block);
      return s;
    }
    // the Elwro 800 Junior's CP/J: the system starts with two jumps, or its tracks are as FORMAT left them
    if (layout.sectors == 9 && layout.sides == 2 && layout.cylinders >= 80) {
      constexpr std::uint8_t kJump = 0xC3;
      const bool system = d[0] == kJump && d[2] == 0xBA && d[3] == kJump && d[5] == 0xBA;
      if (system || std::ranges::all_of(d, [](std::uint8_t b) { return b == 0xE5; })) {
        s.name = "CP/J (Elwro 800 Junior)";
        s.start = 2 * track;
        s.block = 2048;
        s.directory = 4;
        s.words = true;
        s.blocks = static_cast<std::uint32_t>((size - s.start) / s.block);
        return s;
      }
    }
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

constexpr std::uint32_t kHcHeader = 9; // on ICE Felix's BASIC disks, before a file's own bytes

class Cpm : public FilingSystem {
public:
  Cpm(std::shared_ptr<const Source> source, const Shape& shape) : source_(std::move(source)), s_(shape) {
    wide_ = s_.words || s_.blocks > 256;
    const auto d = source_->bytes(s_.start, slots() * 32);
    for (std::size_t i = 0; i + 32 <= d.size(); i += 32) {
      Entry e;
      std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(i), 32, e.begin());
      if (e[0] == 0xE5 || (s_.tpm_dates && e[0] == 0xE1)) {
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
      if (s_.hc_basic) {
        f.name = key.substr(1, 11);
        f.name.erase(f.name.find_last_not_of(' ') + 1);
      }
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

  // (a file that HC BASIC takes needs its header, which only the machine writes)
  [[nodiscard]] bool can_change() const override { return !s_.hc_basic; }

  std::string add(EditSource& disk, const FileEntry* /*folder*/, const NewFile& file) const override {
    const auto name = new_name(file.name);
    std::vector<bool> used(s_.blocks);
    std::fill_n(used.begin(), std::min(s_.directory, s_.blocks), true);
    for (const auto& [key, extents] : files_) {
      for (const auto& e : extents) {
        for (const auto b : blocks_of(e)) {
          used[b] = true;
        }
      }
    }
    std::vector<std::uint32_t> blocks;
    const auto need = (file.bytes.size() + s_.block - 1) / s_.block;
    for (std::uint32_t b = 0; b < s_.blocks && blocks.size() < need; ++b) {
      if (!used[b]) {
        blocks.push_back(b);
      }
    }
    if (blocks.size() < need) {
      throw std::runtime_error("there isn't enough room on the disk");
    }
    for (std::size_t i = 0; i < need; ++i) {
      std::vector<std::uint8_t> x(s_.block, 0x1A); // the end of a text
      const auto from = i * s_.block;
      std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(from),
                  std::min<std::size_t>(s_.block, file.bytes.size() - from), x.begin());
      disk.write(*source_, s_.start + std::uint64_t{blocks[i]} * s_.block, x);
    }
    const auto records = static_cast<std::uint32_t>((file.bytes.size() + 127) / 128);
    const std::size_t in_entry = wide_ ? 8 : 16;
    std::size_t place = 0;
    for (std::size_t first = 0; first == 0 || first < need; first += in_entry) {
      Entry e{};
      std::ranges::copy(name, e.begin() + 1);
      const auto count = std::min(in_entry, need - first);
      const auto end =
          std::min<std::uint32_t>(records, static_cast<std::uint32_t>((first + in_entry) * s_.block / 128));
      const auto extent = end == 0 ? 0 : (end - 1) / 128; // the last 16K that this entry has any of
      e[12] = static_cast<std::uint8_t>(extent & 31);
      e[14] = static_cast<std::uint8_t>(extent >> 5);
      e[15] = static_cast<std::uint8_t>(end - extent * 128);
      for (std::size_t i = 0; i < count; ++i) {
        const auto b = blocks[first + i];
        e[16 + i * (wide_ ? 2 : 1)] = static_cast<std::uint8_t>(b);
        if (wide_) {
          e[17 + i * 2] = static_cast<std::uint8_t>(b >> 8);
        }
      }
      while (place < slots() && source_->bytes(slot(place), 1)[0] != 0xE5) {
        ++place;
      }
      if (place == slots()) {
        throw std::runtime_error("the disk's directory is full");
      }
      disk.write(*source_, slot(place), e);
    }
    return shown(name);
  }

  void remove(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file) const override {
    each_entry(file, [&](std::uint64_t at) { disk.write(*source_, at, std::array<std::uint8_t, 1>{0xE5}); });
  }

  std::string rename(EditSource& disk, const FileEntry* /*folder*/, const FileEntry& file,
                     std::string_view wanted) const override {
    if (wanted == file.name) {
      return file.name;
    }
    const auto name = new_name(wanted);
    each_entry(file, [&](std::uint64_t at) {
      auto kept = source_->bytes(at + 1, 11);
      for (std::size_t i = 0; i < 11; ++i) {
        kept[i] = static_cast<std::uint8_t>((kept[i] & 0x80) | name[i]); // the top bits are its attributes
      }
      disk.write(*source_, at + 1, kept);
    });
    return shown(name);
  }

  [[nodiscard]] bool can_check() const override { return true; }

  // There is no map of what is free: the machine makes one from the directory.
  void check(Faults& faults) const override {
    BlockUse use(s_.blocks, "block");
    use.reserve(0, s_.directory);
    std::map<std::string, std::vector<Entry>> parts;
    for (std::size_t n = 0; n < slots(); ++n) {
      Entry e;
      std::ranges::copy(source_->bytes(slot(n), 32), e.begin());
      if (e[0] >= 16) {
        continue; // nothing, or a label, a password or the time
      }
      Name name{};
      std::transform(e.begin() + 1, e.begin() + 12, name.begin(),
                     [](std::uint8_t c) { return static_cast<std::uint8_t>(c & 0x7F); });
      const auto path = shown(name);
      const auto forget = [&] { faults.disk().write(*source_, slot(n), std::array<std::uint8_t, 1>{0xE5}); };
      if (std::ranges::any_of(name, [](std::uint8_t c) { return c < 0x20 || c == 0x7F; })) {
        if (faults.add(std::format("entry {} of the directory", n + 1), "its name isn't one", "it is deleted")) {
          forget();
        }
        continue;
      }
      const auto blocks = blocks_of(e);
      auto& others = parts[std::string(1, static_cast<char>(e[0])) + path];
      const auto twin = std::ranges::find(others, number(e), [](const Entry& o) { return number(o); });
      if (twin != others.end()) {
        const bool same = blocks_of(*twin) == blocks;
        if (faults.add(path, "the directory has the same part of it twice", same ? "the second is deleted" : "")) {
          forget();
        }
        continue;
      }
      others.push_back(e);
      const auto outside = [&](std::uint32_t b) { return b >= s_.blocks; };
      if (std::ranges::any_of(blocks, outside)) {
        if (faults.add(path, "part of it is said to be outside the disk", "that part is left empty")) {
          for (std::size_t i = 0; i < blocks.size(); ++i) {
            if (outside(blocks[i])) {
              const auto at = slot(n) + 16 + i * (wide_ ? 2 : 1);
              faults.disk().write(*source_, at, std::vector<std::uint8_t>(wide_ ? 2 : 1));
            }
          }
        }
        continue;
      }
      for (const auto b : blocks) {
        if (b != 0) {
          (void)use.claim(b, path);
        }
      }
    }
    use.note_shared(faults, true);
  }

private:
  using Name = std::array<std::uint8_t, 11>;

  [[nodiscard]] std::size_t slots() const {
    const auto room = std::size_t{s_.directory} * s_.block / 32;
    return s_.entries != 0 ? std::min<std::size_t>(s_.entries, room) : room;
  }
  [[nodiscard]] std::uint64_t slot(std::size_t n) const { return s_.start + n * 32; }
  [[nodiscard]] static std::string shown(const Name& name) {
    std::string stem(name.begin(), name.begin() + 8), extension(name.begin() + 8, name.end());
    stem.erase(stem.find_last_not_of(' ') + 1);
    extension.erase(extension.find_last_not_of(' ') + 1);
    return extension.empty() ? stem : stem + "." + extension;
  }
  [[nodiscard]] Name new_name(std::string_view wanted) const {
    constexpr std::string_view kForbidden = ".<>,;:=?*[]()/|\\!&%";
    const auto [stem, extension] = split_name(wanted);
    const auto base = upper(plain_letters(stem, kForbidden)), end = upper(plain_letters(extension, kForbidden));
    if (base.empty()) {
      throw std::runtime_error("a file needs a name");
    }
    Name name{};
    name.fill(' ');
    std::copy_n(base.begin(), std::min<std::size_t>(base.size(), 8), name.begin());
    std::copy_n(end.begin(), std::min<std::size_t>(end.size(), 3), name.begin() + 8);
    if (files_.contains(std::string(1, '\0') + std::string(name.begin(), name.end()))) {
      throw std::runtime_error("there is a file called \"" + shown(name) + "\" on it already");
    }
    return name;
  }
  // Where each directory entry of a file is.
  template <typename F>
  void each_entry(const FileEntry& file, F&& each) const {
    if (file.where >= files_.size()) {
      throw std::runtime_error("\"" + file.name + "\" isn't on it");
    }
    const auto& key = std::next(files_.begin(), static_cast<std::ptrdiff_t>(file.where))->first;
    for (std::size_t n = 0; n < slots(); ++n) {
      const auto e = source_->bytes(slot(n), 12);
      bool own = e[0] == static_cast<std::uint8_t>(key[0]);
      for (std::size_t c = 1; c < 12; ++c) {
        own = own && (e[c] & 0x7F) == key[c];
      }
      if (own) {
        each(slot(n));
      }
    }
  }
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
    if (s_.hc_basic) {
      // the Interface 1's header: the type, the length, where from, the program's length and the line it starts at
      static constexpr std::array<const char*, 4> kKinds = {"BASIC", "number array", "character array", "CODE"};
      if (h[0] >= kKinds.size()) {
        return;
      }
      f.kind = kKinds[h[0]];
      if (h[0] == 0 && le16(h, 7) < 10000) {
        f.kind += std::format(" LINE {}", le16(h, 7));
      } else if (h[0] == 3) {
        f.kind += std::format(" {},{}", le16(h, 3), le16(h, 1));
      }
      f.size = std::min<std::uint64_t>(f.size, le16(h, 1) + std::uint64_t{kHcHeader});
      return;
    }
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

// Its source isn't the disk itself, so nothing may be written to it.
class CpmCopy final : public Cpm {
public:
  using Cpm::Cpm;
  [[nodiscard]] bool can_change() const override { return false; }
  [[nodiscard]] bool can_check() const override { return false; }
};

// A disk's data area with each track's sectors in the filing system's order.
class SkewedSource : public Source {
public:
  SkewedSource(std::shared_ptr<const Source> whole, const devices::CpmDiskFormat& format)
      : whole_(std::move(whole)), format_(format), order_(devices::cpm_sector_order(format)),
        start_(devices::cpm_data_start(format)), sector_(static_cast<std::uint64_t>(format.sector_size)) {}
  [[nodiscard]] std::uint64_t size() const override { return whole_->size() - std::min(start_, whole_->size()); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    bool good = true;
    while (!out.empty()) {
      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), sector_ - offset % sector_));
      good = whole_->read(place(offset), out.first(count)) && good;
      offset += count;
      out = out.subspan(count);
    }
    return good;
  }
  [[nodiscard]] std::uint64_t where(std::uint64_t offset) const override { return whole_->where(place(offset)); }

private:
  [[nodiscard]] std::uint64_t place(std::uint64_t offset) const {
    return devices::cpm_sector_place(format_, order_, static_cast<std::size_t>(offset / sector_)) + offset % sector_;
  }

  std::shared_ptr<const Source> whole_;
  const devices::CpmDiskFormat& format_; // one of the table's
  std::vector<std::size_t> order_;
  std::uint64_t start_, sector_;
};

} // namespace

std::unique_ptr<FilingSystem> open_portable_cpm(std::shared_ptr<const Source> source) {
  std::uint64_t largest = 0;
  for (const auto& format : devices::cpm_disk_formats()) {
    largest = std::max<std::uint64_t>(largest, format.image_bytes());
  }
  if (source->size() > largest) {
    return nullptr;
  }
  const auto* format = devices::identify_cpm_sectors(source->bytes(0, static_cast<std::size_t>(source->size())));
  if (format == nullptr) {
    return nullptr;
  }
  auto area = std::make_shared<SkewedSource>(std::move(source), *format);
  Shape shape;
  shape.block = format->block;
  shape.blocks = static_cast<std::uint32_t>((area->size() + format->block - 1) / format->block);
  shape.directory = format->directory_blocks;
  shape.entries = format->entries; // a Kaypro's has old sectors after them
  shape.name = "CP/M (" + std::string(format->name) + ")";
  shape.words = format->wide;
  shape.hc_basic = format->hc_basic;
  shape.tpm_dates = format->tpm_dates;
  if (shape.hc_basic) {
    shape.name = std::string(format->name);
  }
  auto cpm = std::make_unique<Cpm>(std::move(area), shape);
  return cpm->plausible() ? std::move(cpm) : nullptr;
}

std::unique_ptr<FilingSystem> open_cpm(std::shared_ptr<const Source> source, const FluxLayout& layout) {
  const auto shape = shape_of(*source, layout);
  if (!shape) {
    return nullptr;
  }
  auto cpm = std::make_unique<Cpm>(std::move(source), *shape);
  return cpm->plausible() ? std::move(cpm) : nullptr;
}

std::unique_ptr<FilingSystem> open_cpm_copy(std::shared_ptr<const Source> source, std::uint64_t start) {
  Shape shape;
  shape.name = "CP/M";
  shape.start = start;
  if (source->size() <= start + std::uint64_t{shape.directory} * shape.block) {
    return nullptr;
  }
  shape.blocks = static_cast<std::uint32_t>((source->size() - start) / shape.block);
  auto cpm = std::make_unique<CpmCopy>(std::move(source), shape);
  return cpm->plausible() && !cpm->list(nullptr).empty() ? std::move(cpm) : nullptr;
}

} // namespace vitrine::media
