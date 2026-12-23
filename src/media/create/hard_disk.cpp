// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/hard_disk.h"

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <format>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

// The FAT from Microsoft's "FAT: General Overview of On-Disk Format" (1.03), the Amiga's partition table from its own
// include file devices/hardblocks.h, and AmigaDOS from the AmigaDOS Technical Reference Manual.

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kSector = 512;
constexpr std::uint32_t kSectorsPerMegabyte = 2048;

void put_le16(std::span<std::uint8_t> d, std::size_t at, std::uint32_t v) {
  d[at] = static_cast<std::uint8_t>(v);
  d[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
void put_le32(std::span<std::uint8_t> d, std::size_t at, std::uint32_t v) {
  put_le16(d, at, v & 0xFFFF);
  put_le16(d, at + 2, v >> 16);
}
void put_be32(std::span<std::uint8_t> d, std::size_t at, std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) {
    d[at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
  }
}
void put_text(std::span<std::uint8_t> d, std::size_t at, std::string_view text, std::size_t size) {
  for (std::size_t i = 0; i < size; ++i) {
    d[at + i] = static_cast<std::uint8_t>(i < text.size() ? text[i] : ' ');
  }
}

// ---- FAT ----

struct FatShape {
  int bits = 16;
  std::uint32_t per_cluster = 0, reserved = 0, root = 0, table = 0, clusters = 0; // sectors, but the clusters
};

std::optional<FatShape> fat_shape(std::uint32_t sectors, int bits) {
  // near the limits, systems don't agree which of the three it is
  constexpr std::uint32_t kLeast16 = 4101, kMost12 = 4068, kLeast32 = 65541, kMost16 = 65508, kMost32 = 0x0FFFFFF0;
  constexpr std::uint32_t kGigabyte = 1024 * kSectorsPerMegabyte;
  const std::uint32_t smallest = bits == 12                                 ? 8
                                 : bits == 16                               ? 4
                                 : sectors <= 8 * std::uint64_t{kGigabyte}  ? 8
                                 : sectors <= 16 * std::uint64_t{kGigabyte} ? 16
                                 : sectors <= 32 * std::uint64_t{kGigabyte} ? 32
                                                                            : 64;
  FatShape s;
  s.bits = bits;
  s.reserved = bits == 32 ? 32 : 1;
  s.root = bits == 32 ? 0 : 32; // 512 entries
  for (s.per_cluster = smallest; s.per_cluster <= 64; s.per_cluster *= 2) {
    if (sectors <= s.reserved + s.root + s.per_cluster) {
      return std::nullopt;
    }
    const auto most = (sectors - s.reserved - s.root) / s.per_cluster; // were there no tables
    s.table = static_cast<std::uint32_t>(((most + std::uint64_t{2}) * static_cast<unsigned>(bits) + 8 * kSector - 1) /
                                         (8 * kSector));
    if (sectors <= s.reserved + s.root + 2 * s.table) {
      return std::nullopt;
    }
    s.clusters = (sectors - s.reserved - s.root - 2 * s.table) / s.per_cluster;
    const auto least = bits == 12 ? 1 : bits == 16 ? kLeast16 : kLeast32;
    const auto largest = bits == 12 ? kMost12 : bits == 16 ? kMost16 : kMost32;
    if (s.clusters >= least && s.clusters <= largest) {
      return s;
    }
  }
  return std::nullopt;
}

FatShape fat_shape(std::uint32_t sectors, DiskSystem system) {
  constexpr std::uint32_t kMost16 = 2047 * kSectorsPerMegabyte;
  constexpr std::uint32_t kUsual12 = 4068 * 8; // up to about 16 MB, as DOS does; larger ones are FAT12 only if asked
  for (const auto& [bits, own] :
       {std::pair{12, DiskSystem::Fat12}, std::pair{16, DiskSystem::Fat16}, std::pair{32, DiskSystem::Fat32}}) {
    if ((system != DiskSystem::Fat && system != own) || (bits != 32 && sectors > kMost16) ||
        (system == DiskSystem::Fat && bits == 12 && sectors > kUsual12)) {
      continue;
    }
    if (const auto s = fat_shape(sectors, bits)) {
      return *s;
    }
  }
  throw std::runtime_error(std::format("{} MB is a size that filing system can't have", sectors / kSectorsPerMegabyte));
}

SparseImage format_fat(DiskSystem system, std::uint64_t size, const FormatOptions& o) {
  const auto sectors = static_cast<std::uint32_t>(std::min<std::uint64_t>(size / kSector, 0xFFFFFFFF));
  const auto s = fat_shape(sectors, system);
  const bool wide = s.bits == 32;
  const auto letters = upper(plain_letters(o.name, "\"*+,./:;<=>?[\\]|"));
  const auto label = letters.substr(0, 11);

  SparseImage out;
  out.size = std::uint64_t{sectors} * kSector;
  Bytes start(std::size_t{s.reserved} * kSector);
  const std::size_t code = wide ? 0x5A : 0x3E;
  start[0] = 0xEB; // over what follows
  start[1] = static_cast<std::uint8_t>(code - 2);
  start[2] = 0x90;
  put_text(start, 3, "VITRINE", 8);
  put_le16(start, 11, kSector);
  start[13] = static_cast<std::uint8_t>(s.per_cluster);
  put_le16(start, 14, s.reserved);
  start[16] = 2;
  put_le16(start, 17, wide ? 0 : 512);
  if (sectors < 65536 && !wide) {
    put_le16(start, 19, sectors);
  } else {
    put_le32(start, 32, sectors);
  }
  start[21] = 0xF8;
  put_le16(start, 22, wide ? 0 : s.table);
  put_le16(start, 24, o.sectors);
  put_le16(start, 26, o.heads);
  put_le32(start, 28, o.hidden);
  std::size_t rest = 36;
  if (wide) {
    put_le32(start, 36, s.table);
    put_le32(start, 44, 2); // the top folder's first cluster
    put_le16(start, 48, 1); // the sector with how much is free
    put_le16(start, 50, 6); // a second copy of this one
    rest = 64;
  }
  start[rest] = 0x80;     // the drive's number
  start[rest + 2] = 0x29; // the three that follow are there
  put_le32(start, rest + 3, o.serial);
  put_text(start, rest + 7, label.empty() ? "NO NAME" : label, 11);
  put_text(start, rest + 18, std::format("FAT{}", s.bits), 8);
  put_boot_message(std::span(start).first(kSector), code, code + 40);
  if (wide) {
    put_le32(start, kSector, 0x41615252);
    put_le32(start, kSector + 484, 0x61417272);
    put_le32(start, kSector + 488, s.clusters - 1); // all but the top folder's
    put_le32(start, kSector + 492, 3);
    put_le32(start, kSector + 508, 0xAA550000);
    std::copy_n(start.begin(), 2 * kSector, start.begin() + 6 * kSector);
  }
  out.pieces.emplace_back(0, std::move(start));

  Bytes table(std::size_t{s.table} * kSector);
  if (wide) {
    put_le32(table, 0, 0x0FFFFFF8);
    put_le32(table, 4, 0x0FFFFFFF);
    put_le32(table, 8, 0x0FFFFFFF); // the top folder
  } else {
    table[0] = 0xF8;
    std::fill_n(table.begin() + 1, s.bits == 12 ? 2 : 3, std::uint8_t{0xFF});
  }
  const auto first = std::uint64_t{s.reserved} * kSector;
  out.pieces.emplace_back(first, table);
  out.pieces.emplace_back(first + table.size(), table);
  Bytes top(std::size_t{wide ? s.per_cluster : s.root} * kSector);
  if (!label.empty()) {
    put_text(top, 0, label, 11);
    top[11] = 0x08;
    put_le16(top, 24, 1 << 5 | 1); // the first of 1980
  }
  out.pieces.emplace_back(first + 2 * table.size(), std::move(top));
  return out;
}

// ---- the Amiga's ----

// Puts the number at `at` that makes a block's add up to zero.
void put_sum(std::span<std::uint8_t> block, std::size_t at) {
  put_be32(block, at, 0);
  std::uint32_t sum = 0;
  for (std::size_t i = 0; i < block.size(); i += 4) {
    sum += static_cast<std::uint32_t>(block[i]) << 24 | static_cast<std::uint32_t>(block[i + 1]) << 16 |
           static_cast<std::uint32_t>(block[i + 2]) << 8 | block[i + 3];
  }
  put_be32(block, at, 0u - sum);
}

std::uint32_t dos_type(DiskSystem system) { return 0x444F5300u | (system == DiskSystem::AmigaFfs ? 1 : 0); }

SparseImage format_amiga(DiskSystem system, std::uint64_t size, const FormatOptions& o) {
  constexpr std::uint32_t kPerPage = 127 * 32; // blocks a page of the map tells of
  constexpr std::uint32_t kInRoot = 25, kInExtension = 127;
  const auto blocks = static_cast<std::uint32_t>(std::min<std::uint64_t>(size / kSector, 0xFFFFFFFF));
  if (blocks < 100 || size >= std::uint64_t{4} << 30) {
    throw std::runtime_error("an AmigaDOS volume is less than 4 GB, and more than 50 KB");
  }
  const auto root = (blocks + 1) / 2;
  const auto pages = (blocks - 2 + kPerPage - 1) / kPerPage;
  const auto extensions = pages > kInRoot ? (pages - kInRoot + kInExtension - 1) / kInExtension : 0;
  const auto first_page = root + 1, first_extension = first_page + pages, end = first_extension + extensions;

  SparseImage out;
  out.size = std::uint64_t{blocks} * kSector;
  Bytes boot(2 * kSector);
  put_be32(boot, 0, dos_type(system));
  out.pieces.emplace_back(0, std::move(boot));

  Bytes middle(std::size_t{end - root} * kSector); // the root, the map and what lists its pages
  const auto block = [&](std::uint32_t n) {
    return std::span(middle).subspan(std::size_t{n - root} * kSector, kSector);
  };
  const auto r = block(root);
  put_be32(r, 0, 2);            // a header
  put_be32(r, 12, 72);          // how many lists of names
  put_be32(r, 312, 0xFFFFFFFF); // the map is right
  for (std::uint32_t i = 0; i < std::min(pages, kInRoot); ++i) {
    put_be32(r, 316 + 4 * i, first_page + i);
  }
  put_be32(r, 416, extensions != 0 ? first_extension : 0);
  auto name = o.name;
  std::erase_if(name, [](char c) { return c == ':' || c == '/' || c < ' ' || c > '~'; });
  name.resize(std::min<std::size_t>(name.size(), 30));
  if (name.empty()) {
    name = "Empty";
  }
  r[432] = static_cast<std::uint8_t>(name.size());
  std::ranges::copy(name, r.begin() + 433);
  put_be32(r, 508, 1); // a root
  put_sum(r, 20);
  for (std::uint32_t n = 0; n < extensions; ++n) {
    const auto x = block(first_extension + n);
    for (std::uint32_t i = 0; i < kInExtension && kInRoot + n * kInExtension + i < pages; ++i) {
      put_be32(x, 4 * i, first_page + kInRoot + n * kInExtension + i);
    }
    put_be32(x, 508, n + 1 < extensions ? first_extension + n + 1 : 0);
  }
  for (std::uint32_t p = 0; p < pages; ++p) {
    const auto x = block(first_page + p);
    for (std::uint32_t i = 0; i < kPerPage; ++i) {
      const auto b = 2 + p * kPerPage + i;
      if (b < blocks && (b < root || b >= end)) {
        auto& byte = x[4 + i / 32 * 4 + (3 - i % 32 / 8)];
        byte = static_cast<std::uint8_t>(byte | 1 << (i % 8));
      }
    }
    put_sum(x, 0);
  }
  out.pieces.emplace_back(std::uint64_t{root} * kSector, std::move(middle));
  return out;
}

// ---- partitions ----

struct Span {
  std::uint32_t first, count; // cylinders
};

// The cylinders of each, from `from` on: those with a size have it, and the others share what is left.
std::vector<Span> share_out(const NewHardDisk& disk, std::uint32_t from, std::uint32_t cylinders,
                            std::uint32_t per_cylinder) {
  std::vector<Span> out;
  std::uint64_t asked = 0, open = 0;
  const auto length = [&](const NewPartition& p) {
    return (std::uint64_t{p.megabytes} * kSectorsPerMegabyte + per_cylinder - 1) / per_cylinder;
  };
  for (const auto& p : disk.partitions) {
    asked += length(p);
    open += p.megabytes == 0 ? 1 : 0;
  }
  const std::uint64_t room = cylinders - from;
  if (asked + open > room) {
    // the table takes a little of the disk, so partitions that add up to all of it lose that
    if (open != 0 || asked > room + disk.partitions.size() + from) {
      throw std::runtime_error("the partitions are larger than the disk");
    }
  }
  const auto each = open != 0 ? (room - asked) / open : 0;
  auto at = from;
  for (std::size_t i = 0; i < disk.partitions.size(); ++i) {
    const auto& p = disk.partitions[i];
    const bool last = i + 1 == disk.partitions.size();
    const std::uint64_t left = cylinders - at;
    const auto wanted = p.megabytes != 0 ? length(p) : last ? left : each;
    const auto count = static_cast<std::uint32_t>(std::min(wanted, left));
    if (count == 0) {
      throw std::runtime_error("the partitions are larger than the disk");
    }
    out.push_back({at, count});
    at += count;
  }
  return out;
}

void add(SparseImage& to, std::uint64_t at, SparseImage part) {
  for (auto& [place, bytes] : part.pieces) {
    to.pieces.emplace_back(at + place, std::move(bytes));
  }
}

// Starts the partition that is marked: moves itself to 0600, reads that partition's first sector to 7C00 with up to
// five tries, and goes there. Without one, or if it can't be read, the BIOS goes on to what else it can start.
constexpr auto kStartPartition = std::to_array<std::uint8_t>({
    0xFA, 0x31, 0xC0, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0xFB, 0x8E, 0xD8, 0x8E, 0xC0, 0xFC, // stack at 7C00, segments 0
    0x89, 0xE6, 0xBF, 0x00, 0x06, 0xB9, 0x00, 0x01, 0xF3, 0xA5,                         // 512 bytes to 0600
    0xEA, 0x1D, 0x06, 0x00, 0x00,                                                       // go on there
    0xBE, 0xBE, 0x07, 0xB1, 0x04,                                                       // si: the table; four of them
    0x80, 0x3C, 0x80, 0x74, 0x09, 0x83, 0xC6, 0x10, 0xE2, 0xF6,                         // find the one marked 80
    0xCD, 0x18, 0xEB, 0xFE,                                                             // none: int 18
    0xBD, 0x05, 0x00,                                                                   // tries
    0x8A, 0x74, 0x01, 0x8B, 0x4C, 0x02, 0xB2, 0x80,                                     // its head, cylinder and sector
    0xB8, 0x01, 0x02, 0xBB, 0x00, 0x7C, 0xCD, 0x13, 0x73, 0x09,                         // read it; done?
    0x31, 0xC0, 0xCD, 0x13, 0x4D, 0x75, 0xE7, 0xEB, 0xDE,                               // reset, and again
    0x81, 0x3E, 0xFE, 0x7D, 0x55, 0xAA, 0x75, 0xD6,                                     // is it one that starts?
    0xEA, 0x00, 0x7C, 0x00, 0x00,
});

} // namespace

void put_boot_message(std::span<std::uint8_t> sector, std::size_t code_at, std::size_t message_at) {
  constexpr std::string_view kMessage = "This disk doesn't start a computer. Change it and press a key.\r\n";
  auto code = std::to_array<std::uint8_t>({
      0xFA, 0x31, 0xC0, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0xFB, // cli; xor ax,ax; mov ss,ax; mov sp,7C00; sti
      0x8E, 0xD8, 0xBE, 0x00, 0x7C, 0xFC,                   // mov ds,ax; mov si,the message; cld
      0xAC, 0x08, 0xC0, 0x74, 0x09,                         // next: lodsb; or al,al; jz done
      0xB4, 0x0E, 0xBB, 0x07, 0x00, 0xCD, 0x10, 0xEB, 0xF2, // mov ah,0E; mov bx,7; int 10; jmp next
      0x31, 0xC0, 0xCD, 0x16, 0xCD, 0x19,                   // done: xor ax,ax; int 16; int 19
  });
  constexpr std::size_t kMessagePlace = 12; // in the code
  put_le16(code, kMessagePlace, static_cast<std::uint32_t>(0x7C00 + message_at));
  std::ranges::copy(code, sector.begin() + static_cast<std::ptrdiff_t>(code_at));
  std::ranges::copy(kMessage, sector.begin() + static_cast<std::ptrdiff_t>(message_at));
  sector[510] = 0x55;
  sector[511] = 0xAA;
}

std::vector<std::uint8_t> SparseImage::whole() const {
  Bytes out(static_cast<std::size_t>(size));
  for (const auto& [at, bytes] : pieces) {
    std::ranges::copy(bytes, out.begin() + static_cast<std::ptrdiff_t>(at));
  }
  return out;
}

std::vector<NewPartition> parse_partitions(std::string_view text) {
  constexpr std::string_view kBetween = " ,";
  constexpr auto kSystems = std::to_array<std::pair<std::string_view, DiskSystem>>({{"fat", DiskSystem::Fat},
                                                                                    {"fat12", DiskSystem::Fat12},
                                                                                    {"fat16", DiskSystem::Fat16},
                                                                                    {"fat32", DiskSystem::Fat32},
                                                                                    {"ofs", DiskSystem::AmigaOfs},
                                                                                    {"ffs", DiskSystem::AmigaFfs}});
  std::vector<NewPartition> out;
  for (auto from = text.find_first_not_of(kBetween); from != std::string_view::npos;
       from = text.find_first_not_of(kBetween, from)) {
    const auto word = text.substr(from, text.find_first_of(kBetween, from) - from);
    from += word.size();
    NewPartition p;
    const auto colon = word.find(':');
    const auto size = word.substr(0, colon);
    if (size != "rest") {
      const auto [end, wrong] = std::from_chars(size.data(), size.data() + size.size(), p.megabytes);
      if (wrong != std::errc{} || end != size.data() + size.size() || p.megabytes == 0 || p.megabytes > (1u << 20)) {
        throw std::invalid_argument("write a partition's size in MB, or \"rest\"");
      }
    }
    if (colon != std::string_view::npos) {
      auto name = word.substr(colon + 1);
      if (const auto second = name.find(':'); second != std::string_view::npos) {
        const auto system =
            std::ranges::find(kSystems, name.substr(second + 1), &std::pair<std::string_view, DiskSystem>::first);
        if (system == kSystems.end()) {
          throw std::invalid_argument("a partition can be fat, fat12, fat16, fat32, ofs or ffs");
        }
        p.system = system->second;
        name = name.substr(0, second);
      }
      p.name = name;
    }
    out.push_back(std::move(p));
  }
  return out;
}

SparseImage format_volume(DiskSystem system, std::uint64_t size, const FormatOptions& options) {
  const bool amiga = system == DiskSystem::AmigaOfs || system == DiskSystem::AmigaFfs;
  return amiga ? format_amiga(system, size, options) : format_fat(system, size, options);
}

SparseImage pc_hard_disk(const NewHardDisk& disk) {
  constexpr std::uint32_t kPerTrack = 63, kMostMegabytes = 128 * 1024;
  if (disk.megabytes < 5 || disk.megabytes > kMostMegabytes) {
    throw std::runtime_error("a PC's hard disk can be 5 MB to 128 GB");
  }
  if (disk.partitions.empty() || disk.partitions.size() > 4) {
    throw std::runtime_error("a PC's hard disk has one to four partitions here");
  }
  const auto wanted = disk.megabytes * kSectorsPerMegabyte;
  // a BIOS that knows no more than 1,024 cylinders gives a larger disk more heads
  const std::uint32_t heads = wanted <= 1024u * 16 * kPerTrack ? 16 : 255;
  const auto per_cylinder = heads * kPerTrack;
  const auto cylinders = (wanted + per_cylinder - 1) / per_cylinder;

  SparseImage out;
  out.size = std::uint64_t{cylinders} * per_cylinder * kSector;
  Bytes start(kSector);
  std::ranges::copy(kStartPartition, start.begin());
  put_le32(start, 0x1B8, disk.serial);
  start[510] = 0x55;
  start[511] = 0xAA;
  const auto place = [&](std::size_t at, std::uint32_t sector) { // as head, sector and cylinder
    auto cylinder = sector / per_cylinder, head = sector / kPerTrack % heads, number = sector % kPerTrack + 1;
    if (cylinder > 1023) { // further than these can say
      cylinder = 1023;
      head = 254;
      number = 63;
    }
    start[at] = static_cast<std::uint8_t>(head);
    start[at + 1] = static_cast<std::uint8_t>(number | (cylinder >> 8) << 6);
    start[at + 2] = static_cast<std::uint8_t>(cylinder);
  };
  const auto spans = share_out(disk, 0, cylinders, per_cylinder);
  for (std::size_t i = 0; i < spans.size(); ++i) {
    const auto& p = disk.partitions[i];
    if (p.system == DiskSystem::AmigaOfs || p.system == DiskSystem::AmigaFfs) {
      throw std::runtime_error("a PC's partitions are FAT");
    }
    // each starts on a track of its own; the first after the one with the table
    const auto first = spans[i].first * per_cylinder + (i == 0 ? kPerTrack : 0);
    const auto count = (spans[i].first + spans[i].count) * per_cylinder - first;
    FormatOptions options{p.name, disk.serial + static_cast<std::uint32_t>(i), first, kPerTrack, heads};
    const auto bits = fat_shape(count, p.system).bits;
    const std::size_t entry = 0x1BE + 16 * i;
    start[entry] = static_cast<std::uint8_t>(i == 0 ? 0x80 : 0);
    place(entry + 1, first);
    const bool far = first + count > 1024 * per_cylinder;
    const int kind = bits == 12 ? 0x01 : bits == 32 ? (far ? 0x0C : 0x0B) : count < 65536 ? 0x04 : far ? 0x0E : 0x06;
    start[entry + 4] = static_cast<std::uint8_t>(kind);
    place(entry + 5, first + count - 1);
    put_le32(start, entry + 8, first);
    put_le32(start, entry + 12, count);
    add(out, std::uint64_t{first} * kSector, format_volume(p.system, std::uint64_t{count} * kSector, options));
  }
  out.pieces.emplace_back(0, std::move(start));
  std::ranges::sort(out.pieces, {}, [](const auto& piece) { return piece.first; });
  return out;
}

SparseImage amiga_hard_disk(const NewHardDisk& disk) {
  constexpr std::uint32_t kPerTrack = 63, kHeads = 16, kPerCylinder = kPerTrack * kHeads;
  constexpr std::uint32_t kOwn = 2;           // cylinders, for the table
  constexpr std::uint32_t kNone = 0xFFFFFFFF; // the end of a list
  constexpr std::size_t kLongs = 64, kBytes = 256;
  if (disk.megabytes < 5 || disk.megabytes > 4095) {
    throw std::runtime_error("an Amiga's hard disk can be 5 to 4095 MB");
  }
  if (disk.partitions.empty() || disk.partitions.size() > 10) {
    throw std::runtime_error("an Amiga's hard disk has one to ten partitions here");
  }
  const auto cylinders = (disk.megabytes * kSectorsPerMegabyte + kPerCylinder - 1) / kPerCylinder;
  SparseImage out;
  out.size = std::uint64_t{cylinders} * kPerCylinder * kSector;
  const auto parts = static_cast<std::uint32_t>(disk.partitions.size());
  Bytes table(std::size_t{1 + parts} * kSector);
  const auto rigid = std::span(table).first(kBytes);
  std::ranges::copy(std::string_view("RDSK"), rigid.begin());
  put_be32(rigid, 4, kLongs);
  put_be32(rigid, 12, 7); // the controller's number
  put_be32(rigid, 16, kSector);
  put_be32(rigid, 20, 0x17); // there is no other disk after it, and its name is there
  put_be32(rigid, 24, kNone);
  put_be32(rigid, 28, 1); // the first partition's block
  for (std::size_t at = 32; at < 64; at += 4) {
    put_be32(rigid, at, kNone);
  }
  put_be32(rigid, 64, cylinders);
  put_be32(rigid, 68, kPerTrack);
  put_be32(rigid, 72, kHeads);
  put_be32(rigid, 76, 1); // interleave
  put_be32(rigid, 80, cylinders);
  put_be32(rigid, 96, cylinders);
  put_be32(rigid, 100, cylinders);
  put_be32(rigid, 104, 3);
  put_be32(rigid, 132, kOwn * kPerCylinder - 1);
  put_be32(rigid, 136, kOwn);
  put_be32(rigid, 140, cylinders - 1);
  put_be32(rigid, 144, kPerCylinder);
  put_be32(rigid, 152, parts);
  put_text(rigid, 160, "VITRINE", 8);
  put_text(rigid, 168, "HARD DISK", 16);
  put_text(rigid, 184, "1", 4);
  put_sum(rigid, 8);

  const auto spans = share_out(disk, kOwn, cylinders, kPerCylinder);
  for (std::uint32_t i = 0; i < parts; ++i) {
    const auto& wanted = disk.partitions[i];
    const auto system = wanted.system == DiskSystem::Fat ? DiskSystem::AmigaFfs : wanted.system;
    if (system != DiskSystem::AmigaFfs && system != DiskSystem::AmigaOfs) {
      throw std::runtime_error("an Amiga's partitions are AmigaDOS here");
    }
    const auto p = std::span(table).subspan(std::size_t{1 + i} * kSector, kBytes);
    std::ranges::copy(std::string_view("PART"), p.begin());
    put_be32(p, 4, kLongs);
    put_be32(p, 12, 7);
    put_be32(p, 16, i + 1 < parts ? i + 2 : kNone);
    put_be32(p, 20, i == 0 ? 1 : 0); // the Amiga can start from the first
    const auto drive = std::format("DH{}", i);
    p[36] = static_cast<std::uint8_t>(drive.size());
    std::ranges::copy(drive, p.begin() + 37);
    const auto environment = std::to_array<std::uint32_t>({16, kSector / 4, 0, kHeads, 1, kPerTrack, 2, 0, 0,
                                                           spans[i].first, spans[i].first + spans[i].count - 1, 30, 0,
                                                           0x1FE00, 0x7FFFFFFE, 0, dos_type(system)});
    for (std::size_t n = 0; n < environment.size(); ++n) {
      put_be32(p, 128 + 4 * n, environment[n]);
    }
    put_sum(p, 8);
    add(out, std::uint64_t{spans[i].first} * kPerCylinder * kSector,
        format_volume(system, std::uint64_t{spans[i].count} * kPerCylinder * kSector, {wanted.name, disk.serial}));
  }
  out.pieces.emplace_back(0, std::move(table));
  std::ranges::sort(out.pieces, {}, [](const auto& piece) { return piece.first; });
  return out;
}

} // namespace vitrine::media
