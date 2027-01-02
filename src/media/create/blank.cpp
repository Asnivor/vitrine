// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/hard_disk/profile/profile_image.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <initializer_list>
#include <stdexcept>
#include <string>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr auto kBlanks = std::to_array<Blank>({
    {"c64", "d64", "Commodore 1541 disk", "C64, C128, VIC-20, Plus/4; 170K", true},
    {"c128", "d71", "Commodore 1571 disk", "C128, both sides; 340K", true},
    {"1581", "d81", "Commodore 1581 disk", "C64, C128, C65; 800K", true},
    {"amiga", "adf", "Amiga disk", "the fast filing system, Kickstart 2 on; 880K", true},
    {"amiga-ofs", "adf", "Amiga disk, old filing system", "every Kickstart; 880K", true},
    {"st", "st", "Atari ST disk", "two sides; 720K", true},
    {"st-ss", "st", "Atari ST disk, one side", "360K", true},
    {"msx", "dsk", "MSX disk", "two sides; 720K", true},
    {"msx-ss", "dsk", "MSX disk, one side", "360K", true},
    {"pc-160", "img", "PC disk, 160K", "5.25-inch, one side, DOS 1", true},
    {"pc-180", "img", "PC disk, 180K", "5.25-inch, one side", true},
    {"pc-320", "img", "PC disk, 320K", "5.25-inch, DOS 1.1", true},
    {"pc-360", "img", "PC disk, 360K", "5.25-inch", true},
    {"pc-720", "img", "PC disk, 720K", "3.5-inch", true},
    {"pc-1200", "img", "PC disk, 1.2M", "5.25-inch, high density", true},
    {"pc-1440", "img", "PC disk, 1.44M", "3.5-inch, high density", true},
    {"plus3", "dsk", "Spectrum +3 disk", "also the PCW's 180K drive; 173K"},
    {"cpc", "dsk", "Amstrad CPC disk", "data format; 178K"},
    {"trdos", "trd", "TR-DOS disk", "Beta 128, 80 tracks, two sides; 640K", true},
    {"mdr", "mdr", "Spectrum microdrive cartridge", "254 sectors; 127K", true},
    {"opd", "opd", "Opus Discovery disk", "40 tracks, one side; 178K", true},
    {"d80", "d80", "Didaktik 80 disk", "MDOS, 80 tracks, two sides; 713K", true},
    {"ql", "img", "Sinclair QL floppy disk", "80 tracks, two sides; 720K", true},
    {"ql-mdv", "mdv", "Sinclair QL Microdrive cartridge", "255 sectors; 126K", true},
    {"plusd", "mgt", "+D, DISCiPLE or SAM Coupé disk", "800K"},
    {"bbc", "ssd", "BBC Micro disc", "DFS, 80 tracks; 200K", true},
    {"bbc-ds", "dsd", "BBC Micro disc, both sides", "DFS, drives 0 and 2; 400K", true},
    {"adfs-m", "adf", "Acorn BBC Master disc", "ADFS M, 80 tracks, one side; 320K", true},
    {"adfs-l", "adl", "Acorn BBC Master disc", "ADFS L, 80 tracks, two sides; 640K", true},
    {"adfs-d", "adf", "Acorn Archimedes disc", "ADFS D, 80 tracks, two sides; 800K", true},
    {"apple2", "do", "Apple II disk, DOS 3.3", "for files; it doesn't start a machine; 140K"},
    {"prodos", "po", "Apple II disk, ProDOS", "5.25-inch, for files; 140K", true},
    {"prodos-800", "po", "Apple II or IIGS disk, ProDOS", "3.5-inch, for files; 800K", true},
    {"laser2001", "img", "Laser 2001 disk", "not formatted: Laser DOS's FORMAT does that; 140K"},
    {"dragon", "vdk", "Dragon disk", "DragonDOS and SuperDOS, 40 tracks, one side; 175K"},
    {"dragon-ds", "vdk", "Dragon disk, both sides", "DragonDOS and SuperDOS, 80 tracks; 720K"},
    {"os9", "vdk", "OS-9 disk", "Dragon and Color Computer, for files, 40 tracks, two sides; 360K", true},
    {"coco", "dsk", "Color Computer disk", "Disk BASIC, 35 tracks; 153K"},
    {"atari", "atr", "Atari 8-bit disk, DOS 2", "single density, for files; 90K"},
    {"sparta", "atr", "Atari 8-bit disk, SpartaDOS", "single density, for files; 90K", true},
    {"ti99", "dsk", "TI-99/4A disk", "40 tracks, one side; 90K", true},
    {"ti99-ds", "dsk", "TI-99/4A disk, both sides", "40 tracks; 180K", true},
    {"adam", "dsk", "Coleco Adam disk", "for files; 160K", true},
    {"adam-ddp", "ddp", "Coleco Adam data pack", "for files; 256K", true},
    {"ucsd", "po", "Apple II Pascal disk", "for files; 140K", true},
    {"flex", "dsk", "FLEX disk", "SWTPC, 40 tracks, for files; 98K", true},
    {"northstar", "nsi", "North Star disk", "North Star DOS, double density; 175K"},
    {"tap", "tap", "Spectrum tape", "TAP"},
    {"tzx", "tzx", "Spectrum tape", "TZX"},
    {"cdt", "cdt", "Amstrad CPC tape", "CDT"},
    {"uef", "uef", "BBC Micro or Electron tape", "UEF"},
    {"c64-tape", "tap", "Commodore 64 tape", "TAP"},
    {"poly88-tape", "cas", "Poly-88 tape", "CAS"},
    {"psx-card", "mcr", "PlayStation memory card", "15 blocks; 128K"},
    {"mega-cd-memory", "brm", "Mega-CD backup RAM", "the unit's own; 8K"},
    {"mega-cd-cartridge", "brm", "Mega-CD Backup RAM cartridge", "128K"},
    {"vmu", "vmu", "Dreamcast Visual Memory", "200 blocks; 128K"},
    {"saturn-memory", "bkr", "Saturn backup memory", "the console's own; 32K"},
    {"saturn-cartridge", "bcr", "Saturn Backup Memory cartridge", "512K"},
    {"st-hard-disk", "hd", "Atari ST hard disk", "partitioned and formatted; Atari's TOS needs a driver put on it",
     true, true, 5, 1024},
    {"pc-hard-disk", "img", "PC hard disk", "partitioned and formatted for DOS or Windows; SYS makes it start", true,
     true, 5, 131072, 4},
    {"amiga-hard-disk", "hdf", "Amiga hard disk", "partitioned and formatted (FFS), for Kickstart 2 on", true, true, 5,
     4095, 10},
    {"prodos-hard-disk", "hdv", "Apple II hard disk, ProDOS", "one volume of up to 32 MB", true, true, 1, 32},
    {"adfs-hard-disk", "hdf", "Acorn hard disk (IDE)",
     "formatted for ADFS (E format): A3020, A4000, A5000, Risc PC and A7000", true, true, 10, 500},
    {"adfs-st506", "hdf", "Acorn hard disk (ST-506)",
     "formatted for ADFS (E format): Archimedes 440, 410/1, 420/1 and 440/1", true, true, 10, 64},
    {"profile-5", "profile", "Lisa hard disk, 5 MB", "a ProFile; the Office System's installer formats it"},
    {"profile-10", "profile", "Lisa hard disk, 10 MB", "as inside a 2/10; not formatted"},
    {"hard-disk", "img", "Hard disk", "raw and not partitioned: the machine's own tools do that", false, true, 1, 2048},
});

void text(Bytes& d, std::size_t at, std::string_view s, std::size_t size, char pad) {
  for (std::size_t i = 0; i < size; ++i) {
    d[at + i] = static_cast<std::uint8_t>(i < s.size() ? s[i] : pad);
  }
}

// The label with only the characters every machine has, in capitals.
std::string plain(std::string_view label, std::size_t longest) {
  std::string out;
  for (const char c : label) {
    if (out.size() < longest && c >= ' ' && c < 0x7F) {
      out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    }
  }
  while (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}

void le16(Bytes& d, std::size_t at, unsigned v) {
  d[at] = static_cast<std::uint8_t>(v);
  d[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

void be16(Bytes& d, std::size_t at, unsigned v) {
  d[at] = static_cast<std::uint8_t>(v >> 8);
  d[at + 1] = static_cast<std::uint8_t>(v);
}

void be32(Bytes& d, std::size_t at, std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) {
    d[at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
  }
}

// ---- Commodore's ----

// The two characters that tell the drive one disk from another.
std::array<std::uint8_t, 2> disk_id(std::uint32_t serial) {
  constexpr std::string_view kCharacters = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  return {static_cast<std::uint8_t>(kCharacters[serial / 36 % 36]),
          static_cast<std::uint8_t>(kCharacters[serial % 36])};
}

Bytes commodore_1541(const BlankOptions& o, bool two_sides) {
  const auto sectors_on = [](int track) {
    const int t = (track - 1) % 35 + 1;
    return t < 18 ? 21 : t < 25 ? 19 : t < 31 ? 18 : 17;
  };
  const auto place = [&](int track, int sector) {
    std::size_t at = 0;
    for (int t = 1; t < track; ++t) {
      at += static_cast<std::size_t>(sectors_on(t));
    }
    return (at + static_cast<std::size_t>(sector)) * 256;
  };
  Bytes d(place(two_sides ? 71 : 36, 0));
  const auto bam = place(18, 0), directory = place(18, 1), second = two_sides ? place(53, 0) : 0;
  d[bam] = 18;
  d[bam + 1] = 1;
  d[bam + 2] = 'A';
  d[bam + 3] = two_sides ? 0x80 : 0;
  for (int t = 1; t <= (two_sides ? 70 : 35); ++t) {
    // the second side's directory track is kept free of files
    const int used = t == 18 ? 2 : t == 53 ? sectors_on(t) : 0;
    const auto map = ((1u << sectors_on(t)) - 1) & ~((1u << used) - 1);
    const auto count = static_cast<std::uint8_t>(sectors_on(t) - used);
    std::size_t at = bam + 4 * static_cast<std::size_t>(t) + 1;
    if (t > 35) {
      d[bam + 0xDD + static_cast<std::size_t>(t - 36)] = count;
      at = second + 3 * static_cast<std::size_t>(t - 36);
    } else {
      d[at - 1] = count;
    }
    for (std::size_t i = 0; i < 3; ++i) {
      d[at + i] = static_cast<std::uint8_t>(map >> (8 * i));
    }
  }
  std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(bam) + 0x90, 27, std::uint8_t{0xA0});
  text(d, bam + 0x90, plain(o.label, 16), 16, static_cast<char>(0xA0));
  std::ranges::copy(disk_id(o.serial), d.begin() + static_cast<std::ptrdiff_t>(bam) + 0xA2);
  text(d, bam + 0xA5, "2A", 2, ' ');
  d[directory + 1] = 0xFF;
  return d;
}

Bytes commodore_1581(const BlankOptions& o) {
  Bytes d(80 * 40 * 256);
  const auto track40 = [](std::size_t sector) { return (39 * 40 + sector) * 256; };
  const auto id = disk_id(o.serial);
  const auto header = track40(0);
  d[header] = 40;
  d[header + 1] = 3;
  d[header + 2] = 'D';
  std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(header) + 4, 25, std::uint8_t{0xA0});
  text(d, header + 4, plain(o.label, 16), 16, static_cast<char>(0xA0));
  std::ranges::copy(id, d.begin() + static_cast<std::ptrdiff_t>(header) + 0x16);
  text(d, header + 0x19, "3D", 2, ' ');
  for (std::size_t half = 0; half < 2; ++half) {
    const auto map = track40(1 + half);
    d[map] = half == 0 ? 40 : 0;
    d[map + 1] = half == 0 ? 2 : 0xFF;
    d[map + 2] = 'D';
    d[map + 3] = static_cast<std::uint8_t>(~'D');
    std::ranges::copy(id, d.begin() + static_cast<std::ptrdiff_t>(map) + 4);
    d[map + 6] = 0xC0; // verify writes, check header checksums
    for (std::size_t t = 0; t < 40; ++t) {
      const auto at = map + 0x10 + 6 * t;
      std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(at), 6, std::uint8_t{0xFF});
      d[at] = 40;
      if (half == 0 && t == 39) { // the directory's own: the header, the two maps and the first directory sector
        d[at] = 36;
        d[at + 1] = 0xF0;
      }
    }
  }
  d[track40(3) + 1] = 0xFF;
  return d;
}

// ---- the Amiga's ----

Bytes amiga(const BlankOptions& o, bool fast) {
  constexpr std::size_t kBlocks = 1760, kRoot = 880, kBlock = 512;
  Bytes d(kBlocks * kBlock);
  text(d, 0, "DOS", 3, ' ');
  d[3] = fast ? 1 : 0;
  const auto checksum = [&](std::size_t block, std::size_t field) {
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < kBlock; i += 4) {
      const auto at = block * kBlock + i;
      sum += static_cast<std::uint32_t>(d[at]) << 24 | static_cast<std::uint32_t>(d[at + 1]) << 16 |
             static_cast<std::uint32_t>(d[at + 2]) << 8 | d[at + 3];
    }
    be32(d, block * kBlock + field, 0 - sum);
  };
  const auto root = kRoot * kBlock;
  be32(d, root, 2);         // a header block
  be32(d, root + 12, 72);   // its hash table's size
  be32(d, root + 312, ~0u); // the map of free blocks is right
  be32(d, root + 316, kRoot + 1);
  // (a drive's name can have any letters; an empty one can't be used)
  std::string name(o.label.empty() ? std::string_view("Empty") : o.label);
  std::erase_if(name, [](char c) { return c == ':' || c == '/' || c < ' ' || c > '~'; });
  name.resize(std::min<std::size_t>(name.size(), 30));
  if (name.empty()) {
    name = "Empty";
  }
  d[root + 432] = static_cast<std::uint8_t>(name.size());
  std::ranges::copy(name, d.begin() + static_cast<std::ptrdiff_t>(root) + 433);
  be32(d, root + 508, 1); // a root block
  checksum(kRoot, 20);
  const auto map = (kRoot + 1) * kBlock;
  for (std::size_t block = 2; block < kBlocks; ++block) {
    if (block != kRoot && block != kRoot + 1) {
      const auto n = block - 2;
      d[map + 4 + n / 32 * 4 + (3 - n % 32 / 8)] |= static_cast<std::uint8_t>(1 << (n % 8));
    }
  }
  checksum(kRoot + 1, 0);
  return d;
}

// ---- the Dragon's ----

constexpr std::size_t kVdkHeader = 12, kDragonSector = 256, kDragonSectors = 18;

// A VDK's header, and room for the sectors after it.
Bytes vdk(std::size_t cylinders, std::size_t sides) {
  Bytes d(kVdkHeader + cylinders * sides * kDragonSectors * kDragonSector);
  text(d, 0, "dk", 2, ' ');
  le16(d, 2, kVdkHeader);
  d[4] = d[5] = 0x10; // the format's version
  d[6] = 'V';
  d[8] = static_cast<std::uint8_t>(cylinders);
  d[9] = static_cast<std::uint8_t>(sides);
  return d;
}

// As DSKINIT leaves it: the directory on track 20, its copy on track 16, and their own sectors taken.
Bytes dragon_dos(bool two_sides) {
  constexpr std::size_t kEntry = 25, kMapBytes = 0xB4;
  const std::size_t cylinders = two_sides ? 80 : 40;
  const std::size_t track_sectors = two_sides ? 2 * kDragonSectors : kDragonSectors;
  auto d = vdk(cylinders, two_sides ? 2 : 1);
  for (const std::size_t track : {std::size_t{16}, std::size_t{20}}) {
    const auto start = kVdkHeader + track * track_sectors * kDragonSector;
    for (std::size_t sector = 0; sector < cylinders * track_sectors; ++sector) {
      const auto on = sector / track_sectors;
      const auto within = sector % track_sectors;
      if ((on == 16 || on == 20) && within < kDragonSectors) {
        continue;
      }
      const auto byte = sector / 8;
      d[start + (byte < kMapBytes ? byte : kDragonSector + byte - kMapBytes)] |=
          static_cast<std::uint8_t>(1u << (sector % 8));
    }
    d[start + 0xFC] = static_cast<std::uint8_t>(cylinders);
    d[start + 0xFD] = static_cast<std::uint8_t>(track_sectors);
    d[start + 0xFE] = static_cast<std::uint8_t>(~cylinders);
    d[start + 0xFF] = static_cast<std::uint8_t>(~track_sectors);
    for (std::size_t sector = 2; sector < kDragonSectors; ++sector) {
      for (std::size_t n = 0; n < 10; ++n) {
        d[start + sector * kDragonSector + n * kEntry] = 0x89; // never used, and the directory's end
      }
    }
  }
  return d;
}

// OS-9's, as its FORMAT makes a Dragon's: the first track kept for starting the machine, then the top directory.
Bytes os9(const BlankOptions& o) {
  constexpr std::size_t kTotal = 1440, kDescriptor = 18, kDirectorySectors = 7;
  auto d = vdk(40, 2);
  const auto put = [&](std::size_t at, std::initializer_list<unsigned> bytes) {
    at += kVdkHeader;
    for (const auto b : bytes) {
      d[at++] = static_cast<std::uint8_t>(b);
    }
  };
  const auto name = [&](std::size_t at, std::string_view letters) {
    text(d, kVdkHeader + at, letters, letters.size(), ' ');
    d[kVdkHeader + at + letters.size() - 1] |= 0x80;
  };
  // the sectors, a track's, the map's bytes, a bit's sectors, the top directory; its owner; everyone may use it
  put(0, {0, kTotal >> 8, kTotal & 0xFF, 18, 0, kTotal / 8, 0, 1, 0, 0, kDescriptor, 0, 0, 0xFF});
  put(14, {o.serial >> 8 & 0xFF, o.serial & 0xFF, 3, 0, 18}); // the disk's number; double density, two sides
  std::string label(o.label);
  std::erase_if(label, [](char c) { return c < ' ' || c > '~'; });
  label.resize(std::min<std::size_t>(label.size(), 32));
  name(0x1F, label.empty() ? std::string_view("Files") : std::string_view(label));
  // the drive it was made in: RBF, a 5.25-inch one of 40 tracks and two sides, its interleave and segment size
  put(0x3F, {1, 1, 0, 0x20, 1, 0, 40, 2, 0, 0, 18, 0, 18, 2, 8});
  for (std::size_t s = 0; s < kDescriptor + 1 + kDirectorySectors; ++s) {
    d[kVdkHeader + kDragonSector + s / 8] |= static_cast<std::uint8_t>(0x80 >> (s % 8));
  }
  put(kDescriptor * kDragonSector, {0xBF, 0, 0, 80, 1, 1, 0, 0, 2, 0, 0, 0, 64, 80, 1, 1, 0, 0, kDescriptor + 1, 0,
                                    kDirectorySectors});
  const auto directory = (kDescriptor + 1) * kDragonSector;
  name(directory, "..");
  put(directory + 31, {kDescriptor});
  name(directory + 32, ".");
  put(directory + 63, {kDescriptor});
  return d;
}

// ---- DOS, TOS and MSX-DOS ----

struct Fat {
  std::string_view id;
  int tracks, sides, sectors, cluster, root, table;
  std::uint8_t media;
};
constexpr auto kFats = std::to_array<Fat>({
    {"st", 80, 2, 9, 2, 112, 5, 0xF9},
    {"st-ss", 80, 1, 9, 2, 112, 5, 0xF8},
    {"msx", 80, 2, 9, 2, 112, 3, 0xF9},
    {"msx-ss", 80, 1, 9, 2, 112, 2, 0xF8},
    {"pc-160", 40, 1, 8, 1, 64, 1, 0xFE},
    {"pc-180", 40, 1, 9, 1, 64, 2, 0xFC},
    {"pc-320", 40, 2, 8, 2, 112, 1, 0xFF},
    {"pc-360", 40, 2, 9, 2, 112, 2, 0xFD},
    {"pc-720", 80, 2, 9, 2, 112, 3, 0xF9},
    {"pc-1200", 80, 2, 15, 1, 224, 7, 0xF9},
    {"pc-1440", 80, 2, 18, 1, 224, 9, 0xF0},
});

Bytes fat(const Fat& f, const BlankOptions& o) {
  constexpr std::size_t kSector = 512;
  const auto total = static_cast<unsigned>(f.tracks * f.sides * f.sectors);
  Bytes d(total * kSector);
  if (f.id.starts_with("pc")) {
    d[0] = 0xEB;
    d[1] = 0x3C;
    d[2] = 0x90;
    text(d, 3, "VITRINE", 8, ' ');
    put_boot_message(std::span(d).first(kSector), 0x3E, 0x63);
  } else if (f.id.starts_with("msx")) {
    d[0] = 0xEB;
    d[1] = 0xFE;
    d[2] = 0x90;
    text(d, 3, "VITRINE", 8, ' ');
    d[0x1E] = 0xD0; // where the ROM calls it: RET NC, for no program to start
    d[0x1F] = 0xC9;
  } else {
    // TOS sees a changed disk by this number
    for (std::size_t i = 0; i < 3; ++i) {
      d[8 + i] = static_cast<std::uint8_t>(o.serial >> (8 * i));
    }
  }
  le16(d, 11, kSector);
  d[13] = static_cast<std::uint8_t>(f.cluster);
  le16(d, 14, 1);
  d[16] = 2;
  le16(d, 17, static_cast<unsigned>(f.root));
  le16(d, 19, total);
  d[21] = f.media;
  le16(d, 22, static_cast<unsigned>(f.table));
  le16(d, 24, static_cast<unsigned>(f.sectors));
  le16(d, 26, static_cast<unsigned>(f.sides));
  for (std::size_t copy = 0; copy < 2; ++copy) {
    const auto at = (1 + copy * static_cast<std::size_t>(f.table)) * kSector;
    d[at] = f.media;
    d[at + 1] = 0xFF;
    d[at + 2] = 0xFF;
  }
  if (const auto label = plain(o.label, 11); !label.empty()) {
    const auto at = (1 + 2 * static_cast<std::size_t>(f.table)) * kSector;
    text(d, at, label, 11, ' ');
    d[at + 11] = 0x08;
  }
  return d;
}

// An ST's hard disk: Atari's root sector, and partitions of up to 256 MB, which TOS 1.04 can use. TOS wants two sectors
// to a cluster and counts at most 32,766 clusters, so a large partition has large sectors.
Bytes atari_hard_disk(const BlankOptions& o) {
  constexpr std::uint32_t kBlock = 512;
  constexpr std::uint32_t kLargest = (256u << 20) / kBlock;
  constexpr std::uint32_t kSmallest = 9216; // fewer blocks would be fewer clusters than sixteen bits are for
  if (o.megabytes < 5 || o.megabytes > 1024) {
    throw std::runtime_error("an Atari ST hard disk can be 5 to 1024 MB");
  }
  const std::uint32_t blocks = o.megabytes << 11;
  Bytes d(std::size_t{blocks} * kBlock);
  be32(d, 0x1C2, blocks);
  std::uint32_t at = 2;
  for (std::size_t entry = 0x1C6; entry < 0x1F6 && blocks - at >= kSmallest; entry += 12) {
    const auto size = std::min(blocks - at, kLargest - 2);
    d[entry] = entry == 0x1C6 ? 0x81 : 0x01; // there, and the first one starts the machine
    text(d, entry + 1, size < 0x8000 ? "GEM" : "BGM", 3, ' ');
    be32(d, entry + 4, at);
    be32(d, entry + 8, size);
    std::uint32_t sector = kBlock;
    while (size / (sector / kBlock) / 2 > 32766) {
      sector *= 2;
    }
    const auto sectors = size / (sector / kBlock);
    const auto table = (sectors / 2 + 2) * 2 / sector + 1;
    const auto boot = std::size_t{at} * kBlock;
    const auto serial = o.serial + static_cast<std::uint32_t>(entry);
    for (std::size_t i = 0; i < 3; ++i) {
      d[boot + 8 + i] = static_cast<std::uint8_t>(serial >> (8 * i));
    }
    le16(d, boot + 11, sector);
    d[boot + 13] = 2;
    le16(d, boot + 14, 1);
    d[boot + 16] = 2;
    le16(d, boot + 17, 512);
    le16(d, boot + 19, sectors);
    d[boot + 21] = 0xF8;
    le16(d, boot + 22, table);
    for (std::uint32_t copy = 0; copy < 2; ++copy) {
      const auto fat = boot + std::size_t{1 + copy * table} * sector;
      d[fat] = 0xF8;
      std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(fat) + 1, 3, std::uint8_t{0xFF});
    }
    if (const auto label = plain(o.label, 11); !label.empty() && entry == 0x1C6) {
      const auto place = boot + std::size_t{1 + 2 * table} * sector;
      text(d, place, label, 11, ' ');
      d[place + 11] = 0x08;
    }
    at += size;
  }
  return d;
}

// A hard disk for Acorn's ADFS as RISC OS 3 formats one: FileCore's new map with an E-format root directory (RISC OS 3
// Programmer's Reference Manual, volume 2, "FileCore": disc records, the boot block, the new map and directories).
class AdfsHardDisk {
public:
  struct Shape {
    std::uint32_t sector_shift; // log2 of a sector's bytes
    std::uint32_t sectors;
    std::uint32_t heads;
    std::uint32_t most_megabytes;
  };
  static constexpr Shape kIde{9, 63, 16, 500};
  static constexpr Shape kSt506{8, 32, 8, 64}; // 1024 cylinders at most

  AdfsHardDisk(const BlankOptions& o, const Shape& shape)
      : sector_shift_(shape.sector_shift), sector_(1u << shape.sector_shift), zone_units_(sector_ * 8 - kHeaderBits) {
    if (o.megabytes < 10 || o.megabytes > shape.most_megabytes) {
      throw std::runtime_error(std::format("this hard disk can be 10 to {} MB", shape.most_megabytes));
    }
    unit_shift_ = o.megabytes > 250 ? 10 : 9;
    const std::uint64_t wanted = std::uint64_t{o.megabytes} << 20;
    zones_ = static_cast<std::uint32_t>(((wanted >> unit_shift_) + kRecordBits) / zone_units_);
    const std::uint64_t size = std::uint64_t{zones_ * zone_units_ - kRecordBits} << unit_shift_;
    const std::uint64_t cylinder = std::uint64_t{shape.sectors} * shape.heads * sector_;
    data_.resize(static_cast<std::size_t>((size + cylinder - 1) / cylinder * cylinder));
    root_ = kSystemObject << 8 | (1 + 2 * zones_); // in sectors, from one, inside the object that holds the map

    std::string name = plain(o.label, 10);
    if (name.empty()) {
      name = "HardDisc";
    }
    record_[0x00] = static_cast<std::uint8_t>(sector_shift_);
    record_[0x01] = static_cast<std::uint8_t>(shape.sectors);
    record_[0x02] = static_cast<std::uint8_t>(shape.heads);
    record_[0x04] = kIdBits;
    record_[0x05] = static_cast<std::uint8_t>(unit_shift_);
    record_[0x09] = static_cast<std::uint8_t>(zones_);
    le16(record_, 0x0A, kHeaderBits); // the bits of a zone's map that aren't for allocation
    le32(record_, 0x0C, root_);
    le32(record_, 0x10, static_cast<std::uint32_t>(size));
    le16(record_, 0x14, o.serial & 0xFFFF);
    text(record_, 0x16, name, 10, ' ');
  }

  Bytes make() {
    boot_block();
    map();
    root_directory();
    return std::move(data_);
  }

private:
  static constexpr std::uint32_t kIdBits = 15;                              // of a fragment's number
  static constexpr std::uint32_t kHeaderBits = 32;                          // the zone's checks and free link
  static constexpr std::uint32_t kRecordBits = 60 * 8;                      // zone 0's map also has the disc record
  static constexpr std::uint32_t kSystemObject = 2;                         // the boot block, the map and the root
  static constexpr std::size_t kBootBlock = 0xC00;
  static constexpr std::size_t kBootBytes = 512;
  static constexpr std::size_t kDirectory = 0x800;

  static void le32(Bytes& d, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
      d[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
  }
  static std::uint32_t word(const Bytes& d, std::size_t at) {
    return d[at] | static_cast<std::uint32_t>(d[at + 1]) << 8 | static_cast<std::uint32_t>(d[at + 2]) << 16 |
           static_cast<std::uint32_t>(d[at + 3]) << 24;
  }
  static std::uint8_t fold(std::uint32_t v) { return static_cast<std::uint8_t>(v ^ v >> 8 ^ v >> 16 ^ v >> 24); }

  // Where the first copy of the map starts: at the beginning of the middle zone.
  [[nodiscard]] std::size_t map_place() const {
    return static_cast<std::size_t>(zones_ / 2 * zone_units_ - kRecordBits) << unit_shift_;
  }

  void boot_block() {
    le32(data_, kBootBlock, 0x20000000); // the end of the list of defects, of which there are none
    std::ranges::copy(record_, data_.begin() + kBootBlock + 0x1C0);
    std::uint32_t sum = 0;
    for (std::size_t i = kBootBytes - 1; i-- > 0;) {
      sum = (sum & 0xFF) + (sum >> 8) + data_[kBootBlock + i];
    }
    data_[kBootBlock + kBootBytes - 1] = static_cast<std::uint8_t>(sum);
  }

  // A fragment: its number (or, in a free one, the way to the next) in its first bits, and a one in its last.
  static void fragment(Bytes& zone, std::uint32_t bit, std::uint32_t length, std::uint32_t id) {
    for (std::uint32_t i = 0; i < kIdBits; ++i) {
      if ((id >> i & 1) != 0) {
        zone[(bit + i) / 8] |= static_cast<std::uint8_t>(1u << ((bit + i) % 8));
      }
    }
    const std::uint32_t last = bit + length - 1;
    zone[last / 8] |= static_cast<std::uint8_t>(1u << (last % 8));
  }

  [[nodiscard]] std::uint32_t units(std::size_t bytes) const {
    const auto needed = static_cast<std::uint32_t>((bytes + (std::size_t{1} << unit_shift_) - 1) >> unit_shift_);
    return std::max(needed, kIdBits + 1);
  }

  void map() {
    for (std::uint32_t number = 0; number < zones_; ++number) {
      Bytes zone(sector_);
      std::uint32_t bit = kHeaderBits;
      if (number == 0) {
        std::ranges::copy(record_, zone.begin() + 4);
        bit += kRecordBits;
        zone[3] = 0xFF; // these bytes of all the zones make &FF together
      }
      std::uint32_t used = 0;
      if (number == 0) {
        used = units(kBootBlock + kBootBytes);
      } else if (number == zones_ / 2) {
        used = units(std::size_t{2} * zones_ * sector_ + kDirectory);
      }
      if (used != 0) {
        fragment(zone, bit, used, kSystemObject);
        bit += used;
      }
      fragment(zone, bit, sector_ * 8 - bit, 0);
      le16(zone, 1, 0x8000 | (bit - 8)); // to the first free fragment, counted from here
      std::uint64_t sum = 0;
      for (std::size_t at = sector_; at > 0;) {
        at -= 4;
        sum = (sum & 0xFFFFFFFF) + (sum >> 32) + word(zone, at);
      }
      zone[0] = fold(static_cast<std::uint32_t>(sum));
      for (std::uint32_t copy = 0; copy < 2; ++copy) {
        const std::size_t place = map_place() + std::size_t{copy * zones_ + number} * sector_;
        std::ranges::copy(zone, data_.begin() + static_cast<std::ptrdiff_t>(place));
      }
    }
  }

  void root_directory() {
    constexpr std::size_t kTail = kDirectory - 41;
    Bytes d(kDirectory);
    text(d, 1, "Nick", 4, ' ');
    d[kTail + 3] = static_cast<std::uint8_t>(root_);
    d[kTail + 4] = static_cast<std::uint8_t>(root_ >> 8);
    d[kTail + 5] = static_cast<std::uint8_t>(root_ >> 16);
    d[kTail + 6] = '$';
    d[kTail + 25] = '$';
    text(d, kTail + 36, "Nick", 4, ' ');
    // the check byte is over the entries that there are and the tail, up to its last word
    std::uint32_t check = 0;
    const auto add = [&check](std::uint32_t value) { check = std::rotr(check, 13) ^ value; };
    add(word(d, 0));
    add(d[4]);
    for (std::size_t at = kTail + 1; at < kDirectory - 4; at += 4) {
      add(word(d, at));
    }
    d[kDirectory - 1] = fold(check);
    const std::size_t place = map_place() + std::size_t{2} * zones_ * sector_;
    std::ranges::copy(d, data_.begin() + static_cast<std::ptrdiff_t>(place));
  }

  std::uint32_t sector_shift_;
  std::uint32_t sector_;
  std::uint32_t zone_units_; // a zone's allocation units: a bit each in its sector of the map
  Bytes data_;
  Bytes record_ = Bytes(60);
  std::uint32_t unit_shift_ = 9; // log2 of the bytes that a bit of the map stands for
  std::uint32_t zones_ = 0;
  std::uint32_t root_ = 0;
};

Bytes adfs_hard_disk(const BlankOptions& o) { return AdfsHardDisk(o, AdfsHardDisk::kIde).make(); }
Bytes adfs_st506(const BlankOptions& o) { return AdfsHardDisk(o, AdfsHardDisk::kSt506).make(); }

// ---- ADFS floppy discs ----

std::uint8_t adfs_old_sum(std::span<const std::uint8_t> bytes) {
  unsigned sum = 255;
  for (std::size_t i = 255; i-- > 0;) {
    sum = (sum & 0xFF) + (sum >> 8) + bytes[i];
  }
  return static_cast<std::uint8_t>(sum);
}

void adfs_old_directory(Bytes& d, std::size_t at, std::uint32_t parent) {
  d[at] = d[at + 0x4FA] = 0; // how often it was changed
  text(d, at + 1, "Hugo", 4, ' ');
  text(d, at + 0x4FB, "Hugo", 4, ' ');
  text(d, at + 0x4CC, "$", 10, '\r');
  for (std::size_t i = 0; i < 3; ++i) {
    d[at + 0x4D6 + i] = static_cast<std::uint8_t>(parent >> (8 * i));
  }
  text(d, at + 0x4D9, "$", 19, '\r');
}

std::uint32_t adfs_new_check(Bytes& d, std::size_t at) {
  constexpr std::size_t kTail = 0x800 - 41;
  std::uint32_t check = 0;
  const auto add = [&check](std::uint32_t value) { check = std::rotr(check, 13) ^ value; };
  add(d[at] | static_cast<std::uint32_t>(d[at + 1]) << 8 | static_cast<std::uint32_t>(d[at + 2]) << 16 |
      static_cast<std::uint32_t>(d[at + 3]) << 24);
  add(d[at + 4]);
  for (std::size_t n = kTail + 1; n < 0x800 - 4; n += 4) {
    add(d[at + n] | static_cast<std::uint32_t>(d[at + n + 1]) << 8 | static_cast<std::uint32_t>(d[at + n + 2]) << 16 |
        static_cast<std::uint32_t>(d[at + n + 3]) << 24);
  }
  return check;
}

std::uint8_t adfs_fold(std::uint32_t value) {
  return static_cast<std::uint8_t>(value ^ value >> 8 ^ value >> 16 ^ value >> 24);
}

Bytes adfs_floppy(const BlankOptions& o, char format) {
  const bool l = format == 'l';
  const bool d_format = format == 'd';
  const std::size_t sectors = d_format ? 3200 : l ? 2560 : 1280;
  Bytes d(d_format ? 819200 : l ? 655360 : 327680);

  for (std::size_t i = 0; i < 3; ++i) {
    d[0xFC + i] = static_cast<std::uint8_t>(sectors >> (8 * i));
  }

  std::string name = plain(o.label, 10);
  if (name.empty()) {
    name = "Blank";
  }
  for (std::size_t i = 0; i < name.size(); ++i) {
    d[i % 2 == 0 ? 0xF7 + i / 2 : 0x1F6 + i / 2] = static_cast<std::uint8_t>(name[i]);
  }

  const std::uint32_t root = d_format ? 4 : 2;
  const std::size_t directory = d_format ? 0x800 : 0x500;
  const std::size_t free_start = d_format ? 12 : 7;
  const std::uint32_t free_length = static_cast<std::uint32_t>(sectors - free_start);
  for (std::size_t i = 0; i < 3; ++i) {
    d[i] = static_cast<std::uint8_t>(free_start >> (8 * i));
    d[0x100 + i] = static_cast<std::uint8_t>(free_length >> (8 * i));
  }
  d[0x1FE] = 3;

  d[0xFF] = adfs_old_sum(std::span(d).first(256));
  d[0x1FF] = adfs_old_sum(std::span(d).subspan(256, 256));

  if (d_format) {
    const std::size_t at = root * 256;
    text(d, at + 1, "Nick", 4, ' ');
    d[at] = d[at + directory - 6] = 0;
    constexpr std::size_t kTail = 0x800 - 41;
    for (std::size_t i = 0; i < 3; ++i) {
      d[at + kTail + 3 + i] = static_cast<std::uint8_t>(root >> (8 * i));
    }
    d[at + kTail + 6] = '$';
    d[at + kTail + 25] = '$';
    text(d, at + kTail + 36, "Nick", 4, ' ');
    d[at + directory - 1] = adfs_fold(adfs_new_check(d, at));
  } else {
    const std::size_t at = root * 256;
    adfs_old_directory(d, at, root);
  }

  if (l) {
    // An .adl stores 80 tracks with side 0 and side 1 interleaved, track 0 side 0, track 0 side 1, and so on.
    Bytes physical(d.size());
    for (std::size_t track = 0; track < 80; ++track) {
      for (std::size_t side = 0; side < 2; ++side) {
        const std::size_t from = (side * 80 + track) * 16 * 256;
        const std::size_t to = (track * 2 + side) * 16 * 256;
        std::ranges::copy(d.begin() + static_cast<std::ptrdiff_t>(from),
                          d.begin() + static_cast<std::ptrdiff_t>(from + 16 * 256),
                          physical.begin() + static_cast<std::ptrdiff_t>(to));
      }
    }
    d = std::move(physical);
  }

  return d;
}

// ---- the Spectrum's, the CPC's, the SAM's, the BBC's ----

Bytes trdos(const BlankOptions& o) {
  Bytes d(80 * 2 * 16 * 256);
  const std::size_t info = 8 * 256;
  d[info + 0xE2] = 1;    // the first free track; its sector is 0
  d[info + 0xE3] = 0x16; // 80 tracks, two sides
  le16(d, info + 0xE5, 159 * 16);
  d[info + 0xE7] = 0x10; // TR-DOS's mark
  text(d, info + 0xEA, "", 9, ' ');
  text(d, info + 0xF5, plain(o.label, 8), 8, ' ');
  return d;
}

Bytes dfs(const BlankOptions& o, bool two_sides) {
  constexpr std::size_t kTrack = 10 * 256;
  Bytes d(80 * kTrack * (two_sides ? 2 : 1));
  const auto title = plain(o.label, 12);
  // (a DSD holds each track of the first side and then of the second)
  for (std::size_t at = 0; at < (two_sides ? 2 * kTrack : kTrack); at += kTrack) {
    text(d, at, title, 8, ' ');
    text(d, at + 256, title.size() > 8 ? std::string_view(title).substr(8) : std::string_view(), 4, ' ');
    d[at + 256 + 6] = 800 >> 8;
    d[at + 256 + 7] = 800 & 0xFF;
  }
  return d;
}

// ---- the Spectrum's other drives and the QL ----

// As the Interface 1's FORMAT makes one, with every sector good.
Bytes zx_microdrive(const BlankOptions& o) {
  constexpr std::size_t kSector = 543, kSectors = 254;
  Bytes d(kSector * kSectors + 1); // the last byte: not write protected
  const auto label = plain(o.label, 10);
  for (std::size_t n = 0; n < kSectors; ++n) {
    const auto at = n * kSector;
    d[at] = 1;                                           // a header
    d[at + 1] = static_cast<std::uint8_t>(kSectors - n); // the numbers fall
    text(d, at + 4, label.empty() ? "blank" : label, 10, ' ');
    unsigned sum = 0;
    for (std::size_t i = 0; i < 14; ++i) {
      sum = (sum + d[at + i]) % 255;
    }
    d[at + 14] = static_cast<std::uint8_t>(sum);
  }
  return d;
}

Bytes opus_dos(const BlankOptions& o) {
  constexpr std::size_t kBlock = 256, kBlocks = 40 * 18, kEntry = 16;
  Bytes d(kBlocks * kBlock, 0xE5);
  // The Discovery's ROM calls the first block to learn the disk's shape: it copies the tracks, the sectors and the
  // flags into the drive's table at IX.
  constexpr std::array<std::uint8_t, 31> kShape = {
      0x18, 0x05,                                                 // JR to the code
      40,   18,   0x40, 0x00, 0x00,                               // the shape, at HL
      0x7E, 0x23, 0xDD, 0x77, 0x00, 0x7E, 0x23, 0xDD, 0x77, 0x01, // LD A,(HL); INC HL; LD (IX+0),A; the next
      0x7E, 0xE6, 0xD0, 0x57, 0xDD, 0x7E, 0x02, 0xE6, 0x2F, 0xB2, // the flags' own bits, with the table's
      0xDD, 0x77, 0x02, 0xC9};
  std::fill_n(d.begin(), kBlock, std::uint8_t{0});
  std::ranges::copy(kShape, d.begin());
  const auto label = plain(o.label, 10);
  const auto entry = [&](std::size_t n, unsigned first, unsigned last) {
    const auto at = kBlock + n * kEntry;
    le16(d, at, 0x00FF);
    le16(d, at + 2, first);
    le16(d, at + 4, last);
    text(d, at + 6, label.empty() ? "blank" : label, 10, ' ');
  };
  entry(0, 0, 6);                // the first block and the directory's six
  entry(1, kBlocks - 1, 0xFFFF); // the end of the directory
  return d;
}

// MDOS's, for the Didaktik 80.
Bytes mdos(const BlankOptions& o) {
  constexpr std::size_t kSector = 512, kSectors = 80 * 2 * 9;
  constexpr std::size_t kTable = 1, kTables = 5, kPerTable = 341, kFirstFile = 14;
  constexpr unsigned kReserved = 0xDDD;
  Bytes d(kSectors * kSector, 0xE5);
  std::fill_n(d.begin(), (kTable + kTables) * kSector, std::uint8_t{0});
  // The two drives' shapes, as the interface keeps them, then the disk's: flags, tracks, sectors.
  constexpr std::array<std::uint8_t, 8> kShape = {0x81, 0x18, 80, 9, 0, 0x18, 80, 9};
  std::ranges::copy(kShape, d.begin() + 0x80);
  std::ranges::copy(kShape, d.begin() + 0xB0);
  const auto label = plain(o.label, 10);
  text(d, 0xC0, label.empty() ? "blank" : label, 10, 0);
  le16(d, 0xCA, o.serial & 0xFFFF);
  text(d, 0xCC, "SDOS", 4, ' ');
  for (std::size_t n = 0; n < kTables * kPerTable; ++n) { // twelve bits for each sector: 0, free
    if (n >= kFirstFile && n < kSectors) {
      continue;
    }
    const auto at = (kTable + n / kPerTable) * kSector + n % kPerTable / 2 * 3;
    if (n % kPerTable % 2 == 0) {
      d[at] = kReserved & 0xFF;
      d[at + 1] |= static_cast<std::uint8_t>(kReserved >> 8 << 4);
    } else {
      d[at + 1] |= static_cast<std::uint8_t>(kReserved >> 8);
      d[at + 2] = kReserved & 0xFF;
    }
  }
  return d;
}

// The QL's, as the Trump Card's FORMAT makes one.
Bytes qdos(const BlankOptions& o) {
  constexpr std::size_t kSector = 512, kSectors = 1440, kCylinder = 18, kTrack = 9, kGroup = 3, kSkew = 5;
  constexpr std::size_t kOrder = 40, kMap = 96, kHeader = 64;
  Bytes d(kSectors * kSector);
  text(d, 0, "QL5A", 4, ' ');
  const auto label = plain(o.label, 10);
  text(d, 4, label.empty() ? "blank" : label, 10, ' ');
  be16(d, 14, o.serial & 0xFFFF);
  be16(d, 20, kSectors - 2 * kGroup); // free, good and all
  be16(d, 22, kSectors);
  be16(d, 24, kSectors);
  be16(d, 26, kTrack);
  be16(d, 28, kCylinder);
  be16(d, 30, 80);
  be16(d, 32, kGroup);
  be16(d, 36, kHeader); // the directory ends after its header
  be16(d, 38, kSkew);
  // Where each sector of a cylinder is (80h: the other side), and which one each place holds.
  std::array<std::size_t, kCylinder> places{};
  for (std::size_t n = 0; n < kCylinder; ++n) {
    const auto side = n / kGroup % 2;
    const auto sector = n / (2 * kGroup) + n % kGroup * kGroup;
    d[kOrder + n] = static_cast<std::uint8_t>((side != 0 ? 0x80 : 0) | sector);
    places[n] = side * kTrack + sector;
    d[kOrder + kCylinder + places[n]] = static_cast<std::uint8_t>(n);
  }
  std::fill(d.begin() + kOrder + 2 * kCylinder, d.begin() + kMap, std::uint8_t{0xFF});
  for (std::size_t group = 0; group < kSectors / kGroup; ++group) {
    const auto at = kMap + group * 3;
    d[at] = group == 0 ? 0xF8 : group == 1 ? 0x00 : 0xFD; // the map itself, the directory, free
    if (group > 1) {
      d[at + 1] = 0xFF;
      d[at + 2] = 0xFF;
    }
  }
  Bytes disk(d.size());
  for (std::size_t n = 0; n < kSectors; ++n) {
    const auto cylinder = n / kCylinder;
    const auto place = places[n % kCylinder];
    const auto there = cylinder * kCylinder + place / kTrack * kTrack + (place % kTrack + cylinder * kSkew) % kTrack;
    std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(n * kSector), kSector,
                disk.begin() + static_cast<std::ptrdiff_t>(there * kSector));
  }
  return disk;
}

// The QL's own cartridges, as its FORMAT makes one, in QLAY's image.
Bytes ql_cartridge(const BlankOptions& o) {
  constexpr std::size_t kLength = 686, kSectors = 255, kHeader = 12, kBlock = 40, kData = 52, kSector = 512;
  constexpr std::size_t kDirectory = kSectors - 14; // as far from sector 0 as a file's sectors are from each other
  Bytes d(kLength * kSectors);
  const auto label = plain(o.label, 10);
  const auto checksum = [&](std::size_t at, std::size_t size) {
    unsigned sum = 0x0F0F;
    for (std::size_t n = 0; n < size; ++n) {
      sum += d[at + n];
    }
    le16(d, at + size, sum & 0xFFFF);
  };
  for (std::size_t n = 0; n < kSectors; ++n) {
    const auto at = n * kLength, number = kSectors - 1 - n; // they fall along the tape
    for (const auto part : {kHeader, kBlock, kData}) {
      d[at + part - 2] = d[at + part - 1] = 0xFF;
    }
    d[at + kHeader] = 0xFF;
    d[at + kHeader + 1] = static_cast<std::uint8_t>(number);
    text(d, at + kHeader + 2, label.empty() ? "blank" : label, 10, ' ');
    be16(d, at + kHeader + 12, o.serial & 0xFFFF);
    checksum(at + kHeader, 14);
    d[at + kBlock] = number == 0 ? 0x80 : number == kDirectory ? 0x00 : 0xFD;
    checksum(at + kBlock, 2);
    const auto data = at + kData;
    if (number == 0) { // the map: each sector's file and block, and the sector that was taken last
      for (std::size_t s = 0; s < kSectors; ++s) {
        d[data + s * 2] = s == 0 ? 0xF8 : s == kDirectory ? 0x00 : 0xFD;
      }
      be16(d, data + kSector - 2, kDirectory * 2);
    } else if (number == kDirectory) {
      be32(d, data, 64); // it is as long as its header
    } else {
      for (std::size_t i = 0; i < kSector; ++i) {
        d[data + i] = i % 2 == 0 ? 0xAA : 0x55;
      }
    }
    checksum(data, kSector);
    std::fill_n(d.begin() + static_cast<std::ptrdiff_t>(data + kSector + 2), kLength - kData - kSector - 2,
                std::uint8_t{0x5A});
  }
  return d;
}

// ---- Apple's and Atari's ----

Bytes apple_dos(const BlankOptions& o) {
  Bytes d(35 * 16 * 256);
  const auto at = [](std::size_t track, std::size_t sector) { return (track * 16 + sector) * 256; };
  const auto vtoc = at(17, 0);
  d[vtoc + 1] = 17;
  d[vtoc + 2] = 15;
  d[vtoc + 3] = 3; // DOS 3.3
  d[vtoc + 6] = static_cast<std::uint8_t>(o.serial == 1 ? 254 : 1 + o.serial % 254);
  d[vtoc + 0x27] = 122;
  d[vtoc + 0x30] = 17;
  d[vtoc + 0x31] = 1;
  d[vtoc + 0x34] = 35;
  d[vtoc + 0x35] = 16;
  le16(d, vtoc + 0x36, 256);
  for (std::size_t track = 1; track < 35; ++track) { // (a file can't use track 0: its number means the end)
    if (track != 17) {
      d[vtoc + 0x38 + 4 * track] = 0xFF;
      d[vtoc + 0x39 + 4 * track] = 0xFF;
    }
  }
  for (std::size_t sector = 15; sector > 1; --sector) {
    d[at(17, sector) + 1] = 17;
    d[at(17, sector) + 2] = static_cast<std::uint8_t>(sector - 1);
  }
  return d;
}

Bytes prodos(const BlankOptions& o, unsigned blocks) {
  Bytes d(static_cast<std::size_t>(blocks) * 512);
  for (unsigned b = 2; b < 6; ++b) {
    le16(d, b * 512, b == 2 ? 0 : b - 1);
    le16(d, b * 512 + 2, b == 5 ? 0 : b + 1);
  }
  std::string name;
  for (const char c : plain(o.label, 40)) { // letters, digits and full stops, a letter first
    const bool letter = c >= 'A' && c <= 'Z';
    if (name.size() < 15 && (letter || (!name.empty() && ((c >= '0' && c <= '9') || c == '.' || c == ' ')))) {
      name += c == ' ' ? '.' : c;
    }
  }
  if (name.empty()) {
    name = "BLANK";
  }
  const std::size_t header = 2 * 512 + 4;
  d[header] = static_cast<std::uint8_t>(0xF0 | name.size());
  std::ranges::copy(name, d.begin() + header + 1);
  d[header + 30] = 0xC3; // may be read, written, renamed and destroyed
  d[header + 31] = 0x27;
  d[header + 32] = 0x0D;
  le16(d, header + 35, 6);
  le16(d, header + 37, blocks);
  const unsigned first = 6 + (blocks + 4095) / 4096; // after the map
  for (unsigned b = first; b < blocks; ++b) {
    d[6 * 512 + b / 8] |= static_cast<std::uint8_t>(0x80 >> (b % 8));
  }
  return d;
}

Bytes atari_dos() {
  constexpr std::size_t kSectors = 720, kSector = 128, kHeader = 16;
  Bytes d(kHeader + kSectors * kSector);
  le16(d, 0, 0x0296);
  le16(d, 2, kSectors * kSector / 16);
  le16(d, 4, kSector);
  const auto vtoc = kHeader + 359 * kSector;
  d[vtoc] = 2;
  le16(d, vtoc + 1, 707);
  le16(d, vtoc + 3, 707);
  for (std::size_t s = 4; s < kSectors; ++s) {
    if (s < 360 || s > 368) {
      d[vtoc + 10 + s / 8] |= static_cast<std::uint8_t>(0x80 >> (s % 8));
    }
  }
  return d;
}

// SpartaDOS 2, as its XINIT makes one without a DOS file.
Bytes sparta_dos(const BlankOptions& o) {
  constexpr std::size_t kSectors = 720, kSector = 128, kHeader = 16;
  constexpr std::size_t kMap = 4, kFolderMap = 5, kFolder = 6; // sectors, from 1
  constexpr std::size_t kEntry = 23;
  Bytes d(kHeader + kSectors * kSector);
  le16(d, 0, 0x0296);
  le16(d, 2, kSectors * kSector / 16);
  le16(d, 4, kSector);
  // Three boot sectors, which load at 3000h. SpartaDOS knows its disks by the 80h, a part of the jump.
  constexpr std::array<std::uint8_t, 9> kBoot = {0x00, 0x03, 0x00, 0x30, 0xE0, 0x07, 0x4C, 0x80, 0x30};
  std::ranges::copy(kBoot, d.begin() + kHeader);
  d[kHeader + 0x80] = 0x38; // SEC, RTS: there is nothing to start
  d[kHeader + 0x81] = 0x60;
  le16(d, kHeader + 9, kFolderMap);
  le16(d, kHeader + 11, kSectors);
  le16(d, kHeader + 13, kSectors - kFolder - 1); // XINIT counts a sector too few
  d[kHeader + 15] = 1;                           // a sector of map
  le16(d, kHeader + 16, kMap);
  le16(d, kHeader + 18, 0x25); // where the next file's data is looked for, and the next folder
  le16(d, kHeader + 20, kFolder + 1);
  text(d, kHeader + 22, plain(o.label, 8), 8, ' ');
  d[kHeader + 30] = 40; // tracks
  d[kHeader + 31] = kSector;
  d[kHeader + 32] = 0x20; // version 2
  d[kHeader + 33] = 6;    // buffers
  d[kHeader + 34] = 1;
  le16(d, kHeader + 35, 0xFFFF);
  d[kHeader + 39] = static_cast<std::uint8_t>(o.serial);
  const auto map = kHeader + (kMap - 1) * kSector;
  for (std::size_t n = kFolder + 1; n < kSectors; ++n) {
    d[map + n / 8] |= static_cast<std::uint8_t>(0x80 >> (n % 8));
  }
  le16(d, kHeader + (kFolderMap - 1) * kSector + 4, kFolder);
  const auto folder = kHeader + (kFolder - 1) * kSector; // its first entry is itself
  d[folder] = 0x28;
  le16(d, folder + 3, kEntry);
  text(d, folder + 6, "MAIN", 11, ' ');
  return d;
}

// ---- the Color Computer's, Texas Instruments', Coleco's and others ----

// DSKINI leaves nothing but FFh: a table and a directory without entries.
Bytes coco_disk_basic() { return Bytes(35 * 18 * 256, 0xFF); }

// As Disk Manager 2 makes one, in single density: the TI controller has no other.
Bytes ti99_dos(const BlankOptions& o, std::size_t sides) {
  constexpr std::size_t kSector = 256, kTracks = 40, kTrackSectors = 9, kMap = 56;
  const std::size_t sectors = sides * kTracks * kTrackSectors;
  Bytes d(sectors * kSector, 0xE5);
  std::fill_n(d.begin(), 2 * kSector, std::uint8_t{0});
  const auto label = plain(o.label, 10);
  text(d, 0, label.empty() ? "BLANK" : label, 10, ' ');
  be16(d, 10, static_cast<unsigned>(sectors));
  d[12] = kTrackSectors;
  text(d, 13, "DSK", 3, ' ');
  d[16] = ' '; // not protected
  d[17] = kTracks;
  d[18] = static_cast<std::uint8_t>(sides);
  d[19] = 1;      // density
  d[kMap] = 0x03; // the disk's own two sectors
  std::fill(d.begin() + static_cast<std::ptrdiff_t>(kMap + sectors / 8), d.begin() + kSector, std::uint8_t{0xFF});
  return d;
}

// The Adam's EOS, as on disks and data packs of the time.
Bytes adam_eos(const BlankOptions& o, bool data_pack) {
  constexpr std::size_t kBlock = 1024, kEntry = 26;
  const std::size_t blocks = data_pack ? 256 : 160;
  Bytes d(blocks * kBlock);
  const auto entry = [&](std::size_t n, std::string_view name, std::uint8_t attributes, unsigned start,
                         unsigned length) {
    const auto at = kBlock + n * kEntry;
    text(d, at, std::string(name) + '\x03', 12, 0);
    d[at + 12] = attributes;
    le16(d, at + 13, start);
    le16(d, at + 17, length);
    return at;
  };
  constexpr std::array<std::uint8_t, 3> kToWriter = {0xC3, 0xE7, 0xFC}; // an Adam started with it goes to SmartWriter
  std::ranges::copy(kToWriter, d.begin());
  const auto label = plain(o.label, 11);
  const auto volume = entry(0, label.empty() ? "BLANK" : label, 0x81, 0, 0); // a directory of one block
  constexpr std::array<std::uint8_t, 4> kMark = {0x55, 0xAA, 0x00, 0xFF};
  std::ranges::copy(kMark, d.begin() + static_cast<std::ptrdiff_t>(volume + 13));
  le16(d, volume + 17, static_cast<unsigned>(blocks));
  le16(d, entry(1, "BOOT", 0x88, 0, 1) + 19, 1);
  const auto directory = entry(2, "DIRECTORY", 0xC8, 1, 1);
  le16(d, directory + 19, 1);
  le16(d, directory + 21, kBlock);
  entry(3, "BLOCKS LEFT", 0x01, 2, static_cast<unsigned>(blocks - 2));
  if (data_pack) {
    return d;
  }
  // A disk's file holds each track's eight sectors in the order they pass: 0, 5, 2, 7, 4, 1, 6, 3.
  constexpr std::size_t kSector = 512, kTrack = 8;
  Bytes disk(d.size());
  for (std::size_t n = 0; n < d.size() / kSector; ++n) {
    const auto there = n / kTrack * kTrack + n % kTrack * 5 % kTrack;
    std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(n * kSector), kSector,
                disk.begin() + static_cast<std::ptrdiff_t>(there * kSector));
  }
  return disk;
}

// The UCSD p-System's, as Apple Pascal's Filer zeroes one.
Bytes ucsd_pascal(const BlankOptions& o) {
  constexpr std::size_t kBlock = 512, kBlocks = 280, kDirectory = 2 * kBlock;
  Bytes d(kBlocks * kBlock);
  le16(d, kDirectory + 2, 6); // the first block for files
  std::string label = plain(o.label, 7);
  std::erase_if(label, [](char c) { return std::string_view(" $=?,:#").find(c) != std::string_view::npos; });
  if (label.empty()) {
    label = "BLANK";
  }
  d[kDirectory + 6] = static_cast<std::uint8_t>(label.size());
  std::ranges::copy(label, d.begin() + kDirectory + 7);
  le16(d, kDirectory + 14, kBlocks);
  return d;
}

// FLEX, without the loader that its NEWDISK puts in the first sector.
Bytes flex_dos(const BlankOptions& o) {
  constexpr std::size_t kSector = 256, kTracks = 40, kTrackSectors = 10;
  constexpr std::size_t kInformation = 2 * kSector; // track 0, sector 3
  Bytes d(kTracks * kTrackSectors * kSector);
  const auto label = plain(o.label, 11);
  text(d, kInformation + 16, label.empty() ? "BLANK" : label, 11, 0);
  be16(d, kInformation + 27, o.serial & 0xFFFF);
  d[kInformation + 29] = 1; // the first free sector and the last
  d[kInformation + 30] = 1;
  d[kInformation + 31] = kTracks - 1;
  d[kInformation + 32] = kTrackSectors;
  be16(d, kInformation + 33, (kTracks - 1) * kTrackSectors);
  d[kInformation + 35] = 1; // the date
  d[kInformation + 36] = 1;
  d[kInformation + 37] = 80;
  d[kInformation + 38] = kTracks - 1;
  d[kInformation + 39] = kTrackSectors;
  for (std::size_t n = 4; n + 1 < d.size() / kSector; ++n) {
    if (n + 1 != kTrackSectors) { // the directory is a chain to the end of track 0, and the free sectors another
      d[n * kSector] = static_cast<std::uint8_t>((n + 1) / kTrackSectors);
      d[n * kSector + 1] = static_cast<std::uint8_t>((n + 1) % kTrackSectors + 1);
    }
  }
  return d;
}

// North Star DOS's IN command fills the disk with spaces.
Bytes north_star_dos() { return Bytes(350 * 512, ' '); }

Bytes bytes(std::string_view s) { return {s.begin(), s.end()}; }

} // namespace

std::span<const Blank> blanks() { return kBlanks; }

const Blank* find_blank(std::string_view id) {
  const auto it = std::ranges::find(kBlanks, id, &Blank::id);
  return it != kBlanks.end() ? &*it : nullptr;
}

SparseImage blank_image(const Blank& blank, const BlankOptions& o) {
  if (blank.partitions == 0) {
    SparseImage out;
    if (blank.id == "hard-disk" && o.megabytes >= 1 && o.megabytes <= 2048) {
      out.size = std::uint64_t{o.megabytes} << 20;
      return out;
    }
    auto image = make_blank(blank, o);
    out.size = image.size();
    out.pieces.emplace_back(0, std::move(image));
    return out;
  }
  NewHardDisk disk{o.megabytes, {o.partitions.begin(), o.partitions.end()}, o.serial};
  if (disk.partitions.empty()) {
    disk.partitions.emplace_back();
  }
  if (disk.partitions.front().name.empty()) {
    disk.partitions.front().name = o.label;
  }
  return blank.id == "amiga-hard-disk" ? amiga_hard_disk(disk) : pc_hard_disk(disk);
}

std::vector<std::uint8_t> make_blank(const Blank& blank, const BlankOptions& o) {
  using namespace std::string_view_literals;
  const auto id = blank.id;
  if (const auto f = std::ranges::find(kFats, id, &Fat::id); f != kFats.end()) {
    return fat(*f, o);
  }
  if (id == "c64" || id == "c128") {
    return commodore_1541(o, id == "c128");
  }
  if (id == "1581") {
    return commodore_1581(o);
  }
  if (id == "amiga" || id == "amiga-ofs") {
    return amiga(o, id == "amiga");
  }
  if (id == "plus3" || id == "cpc") {
    // CP/M's empty directory is the filler a format leaves; the first sector's number says which kind it is
    auto geometry = devices::DiskGeometry::plus3();
    geometry.first_sector_id = id == "cpc" ? 0xC1 : 1;
    return devices::edsk_from_flux(devices::flux_from_raw_sectors(Bytes(40 * 9 * 512, 0xE5), geometry));
  }
  if (id == "trdos") {
    return trdos(o);
  }
  if (id == "plusd") {
    return Bytes(819200);
  }
  if (id == "bbc" || id == "bbc-ds") {
    return dfs(o, id == "bbc-ds");
  }
  if (id == "adfs-m" || id == "adfs-l" || id == "adfs-d") {
    return adfs_floppy(o, id.back());
  }
  if (id == "apple2") {
    return apple_dos(o);
  }
  if (id == "laser2001") {
    return Bytes(std::size_t{40} * 14 * 256);
  }
  if (id == "prodos" || id == "prodos-800") {
    return prodos(o, id == "prodos" ? 280 : 1600);
  }
  if (id == "dragon" || id == "dragon-ds") {
    return dragon_dos(id == "dragon-ds");
  }
  if (id == "os9") {
    return os9(o);
  }
  if (id == "atari") {
    return atari_dos();
  }
  if (id == "sparta") {
    return sparta_dos(o);
  }
  if (id == "mdr") {
    return zx_microdrive(o);
  }
  if (id == "opd") {
    return opus_dos(o);
  }
  if (id == "d80") {
    return mdos(o);
  }
  if (id == "ql") {
    return qdos(o);
  }
  if (id == "ql-mdv") {
    return ql_cartridge(o);
  }
  if (id == "coco") {
    return coco_disk_basic();
  }
  if (id == "ti99" || id == "ti99-ds") {
    return ti99_dos(o, id == "ti99" ? 1 : 2);
  }
  if (id == "adam" || id == "adam-ddp") {
    return adam_eos(o, id == "adam-ddp");
  }
  if (id == "ucsd") {
    return ucsd_pascal(o);
  }
  if (id == "flex") {
    return flex_dos(o);
  }
  if (id == "northstar") {
    return north_star_dos();
  }
  if (id == "tap") {
    return {};
  }
  if (id == "tzx" || id == "cdt") {
    return bytes("ZXTape!\x1A\x01\x14"sv);
  }
  if (id == "uef") {
    return bytes("UEF File!\0\x0A\0"sv);
  }
  if (id == "c64-tape") {
    return bytes("C64-TAPE-RAW\x01\0\0\0\0\0\0\0"sv);
  }
  if (id == "poly88-tape") {
    return std::vector<std::uint8_t>(16, 0xE6); // the sync characters that every record begins with
  }
  if (id == "psx-card") {
    return devices::blank_psx_card();
  }
  if (id == "mega-cd-memory") {
    return devices::blank_mega_cd_backup(devices::kMegaCdMemory);
  }
  if (id == "mega-cd-cartridge") {
    return devices::blank_mega_cd_backup(devices::kMegaCdCartridge);
  }
  if (id == "vmu") {
    return devices::blank_vmu_flash();
  }
  if (id == "saturn-memory") {
    return devices::blank_saturn_backup(devices::kSaturnMemory);
  }
  if (id == "saturn-cartridge") {
    return devices::blank_saturn_backup(devices::kSaturnCartridge);
  }
  if (id == "prodos-hard-disk") {
    if (o.megabytes < 1 || o.megabytes > 32) {
      throw std::runtime_error("a ProDOS volume can be 1 to 32 MB");
    }
    constexpr unsigned kMost = 65535;
    return prodos(o, std::min(o.megabytes << 11, kMost));
  }
  if (blank.partitions != 0) {
    if (o.megabytes > 2048) {
      throw std::runtime_error("that is too large to be held in memory");
    }
    return blank_image(blank, o).whole();
  }
  if (id == "st-hard-disk") {
    return atari_hard_disk(o);
  }
  if (id == "adfs-hard-disk") {
    return adfs_hard_disk(o);
  }
  if (id == "adfs-st506") {
    return adfs_st506(o);
  }
  if (id == "profile-5" || id == "profile-10") {
    using devices::ProfileImage;
    return ProfileImage::blank(id == "profile-5" ? ProfileImage::kBlocks5Mb : ProfileImage::kBlocks10Mb);
  }
  if (id == "hard-disk") {
    if (o.megabytes < 1 || o.megabytes > 2048) {
      throw std::runtime_error("a hard disk can be 1 to 2048 MB");
    }
    return Bytes(static_cast<std::size_t>(o.megabytes) << 20);
  }
  throw std::runtime_error("that can't be made yet");
}

} // namespace vitrine::media
