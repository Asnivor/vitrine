// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/medium.h"

#include "media/medium/recorded.h"

#include "media/medium/odd_disks.h"

#include "common/compress.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/formats/acorn/archimedes_formats.h"
#include "devices/storage/floppy/formats/agat/agat_disk.h"
#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "devices/storage/floppy/formats/atari8/disk_image.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/formats/atarist/stx.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/floppy/formats/thomson/sap.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/harddisk/chd/chd_disk.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "devices/storage/microdrive/microdrive.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

// xDMS's one function, as vAmiga has it (src/cores/amiga/vamiga/rvlib/ThirdParty/xdms/pfile.c).
extern "C" unsigned short extractDMS(const unsigned char* in, std::size_t in_size, unsigned char** out,
                                     std::size_t* out_size, int verbose);

namespace vitrine::media {
namespace {

constexpr std::string_view kUnread =
    "some of its sectors can't be read (a protected or damaged disk); they are shown as zeros";

bool is_one_of(std::string_view id, std::initializer_list<std::string_view> ids) {
  return std::ranges::find(ids, id) != ids.end();
}

// An Amiga disk out of its DMS archive; one that stops early gives the tracks before that, and `problem` says so.
std::vector<std::uint8_t> unpack_dms(std::span<const std::uint8_t> packed, std::string& problem) {
  static std::mutex mutex; // it works in globals
  const std::scoped_lock lock(mutex);
  unsigned char* bytes = nullptr;
  std::size_t size = 0;
  const int error = extractDMS(packed.data(), packed.size(), &bytes, &size, 0);
  const std::unique_ptr<unsigned char, decltype(&std::free)> owner(bytes, &std::free);
  constexpr int kPassword = 16, kFiles = 18;
  constexpr std::size_t kDisk = 901120;
  if (error == kPassword) {
    throw std::runtime_error("this DMS needs a password");
  }
  if (error == kFiles) {
    throw std::runtime_error("this DMS holds files, not a disk");
  }
  if (size == 0) {
    throw std::runtime_error("this DMS is damaged");
  }
  std::vector<std::uint8_t> disk(bytes, bytes + size);
  if (error != 0) {
    problem = std::format("this DMS is damaged or cut short: only its first {} KB came out", size / 1024);
    disk.resize(std::max(size, kDisk));
  }
  return disk;
}

// The file itself, for what reads a disc's image piece by piece.
class WholeFile final : public devices::optical::DiscFile {
public:
  explicit WholeFile(std::shared_ptr<const Source> source) : source_(std::move(source)) {}
  [[nodiscard]] std::uint64_t size() const override { return source_->size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override { return source_->read(offset, out); }

private:
  std::shared_ptr<const Source> source_;
};

// A CD's data sectors, each at its own address; silence reads as unreadable.
class CdSource : public Source {
public:
  explicit CdSource(std::shared_ptr<const devices::optical::CdImage> disc) : disc_(std::move(disc)) {}
  [[nodiscard]] std::uint64_t size() const override { return static_cast<std::uint64_t>(disc_->leadout()) * kSector; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    std::array<std::uint8_t, kSector> s = {};
    bool good = true;
    while (!out.empty()) {
      const auto within = static_cast<std::size_t>(offset % kSector);
      const auto count = std::min(out.size(), kSector - within);
      const auto lba = static_cast<std::int32_t>(std::min<std::uint64_t>(offset / kSector, 0x7FFFFFFF));
      if (!disc_->read_data(lba, s)) {
        s.fill(0);
        good = false;
      }
      std::copy_n(s.begin() + static_cast<std::ptrdiff_t>(within), count, out.begin());
      out = out.subspan(count);
      offset += count;
    }
    return good;
  }

private:
  static constexpr std::size_t kSector = devices::optical::kDataSectorBytes;
  std::shared_ptr<const devices::optical::CdImage> disc_;
};

// A hard disk in a CHD.
class ChdSource : public Source {
public:
  explicit ChdSource(std::shared_ptr<const Source> file)
      : disk_(file->size(), [file](std::uint64_t at, std::span<std::uint8_t> out) { return file->read(at, out); }) {}
  [[nodiscard]] std::uint64_t size() const override { return disk_.size(); }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override { return disk_.read(offset, out); }

private:
  mutable devices::ChdDisk disk_;
};

std::unique_ptr<FilingSystem> filing_system(const std::shared_ptr<const Source>& source,
                                            const std::optional<FluxLayout>& layout) {
  // these have marks that nothing else does; a disk of the first two starts OS-9 and keeps its files under DragonDOS
  for (const auto open : {open_dragon_dos, open_os9_rbf, open_abc_dos}) {
    if (auto files = open(source)) {
      return files;
    }
  }
  if (layout) {
    if (auto cpm = open_cpm(source, *layout)) {
      if (cpm->list().empty()) { // one without a system may be laid out as another machine's
        if (auto other = open_portable_cpm(source); other != nullptr && !other->list().empty()) {
          return other;
        }
      }
      return cpm;
    }
    if (auto trs = open_trs_dos(source, *layout)) {
      return trs;
    }
  }
  // the surest marks first; DFS has the least of one
  constexpr std::array kSystems = {open_iso9660,
                                   open_mac,
                                   open_amiga_dos,
                                   open_pfs3,
                                   open_adfs,
                                   open_qdos,
                                   open_ucsd_pascal,
                                   open_adam_eos,
                                   open_prodos,
                                   open_apple_dos,
                                   open_mdos,
                                   open_opus_dos,
                                   open_sedoric,
                                   open_north_star_dos,
                                   open_polymorphic,
                                   open_hp_lif,
                                   open_vz_dos,
                                   open_lynx_dos,
                                   open_pcos,
                                   open_rt11,
                                   open_sega_dos,
                                   open_nas_dos,
                                   open_fd5_dos,
                                   open_mega_cd_backup,
                                   open_psx_card,
                                   open_saturn_backup,
                                   open_vmu_flash,
                                   open_exeldos,
                                   open_trdos,
                                   open_ti99_dos,
                                   open_flex,
                                   +[](std::shared_ptr<const Source> s) { return open_mgt(std::move(s)); },
                                   open_cbm_dos,
                                   open_fat,
                                   +[](std::shared_ptr<const Source> s) { return open_acorn_dfs(std::move(s)); }};
  for (const auto open : kSystems) {
    if (open == static_cast<decltype(open)>(open_trdos)) { // its table is a surer mark than those from here on
      if (auto files = open_disk_basic(source, layout)) {
        return files;
      }
    }
    if (auto files = open(source)) {
      return files;
    }
  }
  return open_portable_cpm(source);
}

// The sectors of a disk whose tracks aren't all alike, as a Kaypro 4's (its second side has other numbers) and a
// QX-10's (its boot tracks have smaller sectors): false if it is no such disk.
bool decode_uneven(Medium& m, const devices::FluxDisk& disk) {
  const auto cpm = devices::read_cpm_disk(disk);
  if (!cpm) {
    return false;
  }
  auto image = devices::cpm_sectors_from_flux(disk, *cpm->format);
  if (!image) {
    m.problem = "some of its sectors can't be read (a damaged disk); they are shown as an empty disk's";
    image = devices::cpm_sectors_from_flux(disk, *cpm->format, true);
  }
  m.sectors = std::make_shared<MemorySource>(std::move(*image));
  return true;
}

// Volumes from an Amiga's Rigid Disk Block: partitions in a chain, each with its place in cylinders.
void amiga_partitions(const std::shared_ptr<const Source>& disk, std::vector<Volume>& out) {
  std::uint64_t at = 0;
  while (at < 16 && be32(disk->bytes(at * 512, 4), 0) != 0x5244534B) { // "RDSK"
    ++at;
  }
  const auto rdb = disk->bytes(at * 512, 512);
  const std::uint64_t unit = std::clamp<std::uint32_t>(be32(rdb, 16), 512, 32768);
  std::set<std::uint32_t> seen;
  for (auto next = be32(rdb, 28); next != 0xFFFFFFFF && next != 0 && seen.insert(next).second && seen.size() < 128;) {
    const auto p = disk->bytes(next * unit, 256);
    if (be32(p, 0) != 0x50415254) { // "PART"
      return;
    }
    const auto env = [&](std::size_t n) { return std::uint64_t{be32(p, 128 + 4 * n)}; };
    const auto cylinder = env(3) * env(5) * std::max<std::uint64_t>(env(1) * 4, 128);
    Volume v;
    v.name.assign(p.begin() + 37, p.begin() + 37 + std::min<int>(p[36], 31));
    const auto type = be32(p, 128 + 4 * 16);
    for (int shift = 24; shift >= 0; shift -= 8) {
      const auto c = static_cast<char>(type >> shift & 0xFF);
      v.type += c >= 0x20 && c < 0x7F ? std::string(1, c) : std::format("\\{}", static_cast<int>(c & 0xFF));
    }
    next = be32(p, 16);
    if (cylinder == 0 || env(10) < env(9) || env(9) * cylinder >= disk->size()) {
      continue;
    }
    v.offset = env(9) * cylinder;
    v.size = std::min((env(10) - env(9) + 1) * cylinder, disk->size() - v.offset);
    out.push_back(std::move(v));
  }
}

// Volumes from a Macintosh's partition map: a block for each, from the second on.
void mac_partitions(const std::shared_ptr<const Source>& disk, std::vector<Volume>& out) {
  std::uint32_t count = 1;
  for (std::uint32_t i = 1; i <= count && i < 128; ++i) {
    const auto p = disk->bytes(std::uint64_t{i} * 512, 512);
    if (p[0] != 'P' || p[1] != 'M') {
      return;
    }
    count = be32(p, 4);
    const auto text = [&](std::size_t at) {
      std::string s;
      for (std::size_t n = 0; n < 32 && p[at + n] != 0; ++n) {
        s += p[at + n] >= 0x20 && p[at + n] < 0x7F ? static_cast<char>(p[at + n]) : '?';
      }
      return s;
    };
    Volume v;
    v.name = text(16);
    v.type = text(48);
    v.offset = std::uint64_t{be32(p, 8)} * 512;
    v.size = std::min(std::uint64_t{be32(p, 12)} * 512, disk->size() - std::min(v.offset, disk->size()));
    if (v.name.empty()) {
      v.name = std::format("partition {}", i);
    }
    if (v.type != "Apple_partition_map" && v.type != "Apple_Free" && v.size != 0) {
      out.push_back(std::move(v));
    }
  }
}

// Volumes from an Atari ST's root sector, and those in its extended partitions (XGM), each table of which has one and
// the place of the next.
void atari_partitions(const std::shared_ptr<const Source>& disk, std::vector<Volume>& out) {
  struct Entry {
    bool there;
    std::string type;
    std::uint64_t start, size;
  };
  const auto entry = [](std::span<const std::uint8_t> t, std::size_t n) {
    const auto p = 0x1C6 + n * 12;
    return Entry{
        (t[p] & 1) != 0,
        std::string(t.begin() + static_cast<std::ptrdiff_t>(p) + 1, t.begin() + static_cast<std::ptrdiff_t>(p) + 4),
        be32(t, p + 4), be32(t, p + 8)};
  };
  const auto add = [&](const Entry& e, std::uint64_t base) {
    const auto at = (base + e.start) * 512;
    if (e.start == 0 || e.size == 0 || at >= disk->size()) {
      return;
    }
    Volume v;
    v.name =
        std::string(1, static_cast<char>('C' + std::min<std::size_t>(out.size(), 'Z' - 'C'))); // the drive TOS makes it
    v.type = e.type;
    v.offset = at;
    v.size = std::min(e.size * 512, disk->size() - at);
    out.push_back(std::move(v));
  };
  const auto root = disk->bytes(0, 512);
  for (std::size_t n = 0; n < 4; ++n) {
    const auto e = entry(root, n);
    if (e.there && e.type != "XGM") {
      add(e, 0);
    }
    std::uint64_t at = e.there && e.type == "XGM" ? e.start : 0;
    for (int i = 0; at != 0 && at * 512 < disk->size() && i < 64; ++i) {
      const auto table = disk->bytes(at * 512, 512);
      const auto here = entry(table, 0), next = entry(table, 1);
      if (here.there) {
        add(here, at);
      }
      at = next.there && next.type == "XGM" ? e.start + next.start : 0;
    }
  }
}

// Volumes from a PC's partition table, the logical ones in its extended partitions included.
void pc_partitions(const std::shared_ptr<const Source>& disk, std::vector<Volume>& out) {
  const auto add = [&](std::uint8_t type, std::uint64_t first, std::uint64_t sectors) {
    if (first == 0 || sectors == 0 || first * 512 >= disk->size()) {
      return;
    }
    Volume v;
    v.name = std::format("partition {}", out.size() + 1);
    v.type = type == 1                                                    ? "FAT12"
             : is_one_of(std::format("{:02X}", type), {"04", "06", "0E"}) ? "FAT16"
             : type == 0x0B || type == 0x0C                               ? "FAT32"
             : type == 7                                                  ? "NTFS or HPFS"
             : type == 0x83                                               ? "Linux"
                                                                          : std::format("type {:02X}h", type);
    v.offset = first * 512;
    v.size = std::min(sectors * 512, disk->size() - v.offset);
    out.push_back(std::move(v));
  };
  const auto extended = [](std::uint8_t type) { return type == 5 || type == 0x0F || type == 0x85; };
  const auto table = disk->bytes(0, 512);
  std::uint64_t chain = 0;
  for (std::size_t p = 0x1BE; p < 0x1FE; p += 16) {
    if (extended(table[p + 4])) {
      chain = le32(table, p + 8);
    } else if (table[p + 4] != 0) {
      add(table[p + 4], le32(table, p + 8), le32(table, p + 12));
    }
  }
  std::uint64_t at = chain;
  for (int i = 0; at != 0 && i < 64; ++i) {
    const auto t = disk->bytes(at * 512, 512);
    if (t[510] != 0x55 || t[511] != 0xAA) {
      return;
    }
    std::uint64_t next = 0;
    for (std::size_t p = 0x1BE; p < 0x1DE; p += 16) {
      if (extended(t[p + 4])) {
        next = chain + le32(t, p + 8);
      } else if (t[p + 4] != 0) {
        add(t[p + 4], at + le32(t, p + 8), le32(t, p + 12));
      }
    }
    at = next;
  }
}

// An Agat's 840K disk that isn't its sectors alone: each track's bytes, or a comment round the sectors.
std::shared_ptr<const Source> agat_sectors(std::span<const std::uint8_t> data, std::string_view format,
                                           std::string& problem) {
  using namespace devices::agat_disk;
  const auto image = Image::load(data, format);
  std::vector<std::uint8_t> bytes;
  std::vector<Range> bad;
  bytes.reserve(kRawSize);
  for (std::size_t track = 0; track < kTracks; ++track) {
    for (const auto& sector : image.sectors(track)) {
      if (!sector || !sector->good) {
        bad.push_back({bytes.size(), kSectorSize});
      }
      const auto contents = sector ? sector->data : decltype(Sector::data){};
      bytes.insert(bytes.end(), contents.begin(), contents.end());
    }
  }
  if (!bad.empty()) {
    problem = kUnread;
  }
  return std::make_shared<MemorySource>(std::move(bytes), std::move(bad));
}

// Volumes from a PC-98's partition table, which is the second sector: 32 bytes for each, with its first and last
// cylinders and its name. The image's header has the shape that turns those into places.
void pc98_partitions(const std::shared_ptr<const Source>& disk, std::uint64_t sector_bytes,
                     std::uint64_t cylinder_bytes, std::vector<Volume>& out) {
  if (sector_bytes < 256 || sector_bytes > 4096 || cylinder_bytes == 0 || disk->size() < 2 * sector_bytes) {
    return;
  }
  const auto start = disk->bytes(0, static_cast<std::size_t>(sector_bytes));
  if (start[4] != 'I' || start[5] != 'P' || start[6] != 'L') {
    return;
  }
  const auto table = disk->bytes(sector_bytes, static_cast<std::size_t>(sector_bytes));
  for (std::size_t p = 0; p + 32 <= table.size() && out.size() < 16; p += 32) {
    const std::uint64_t first = le16(table, p + 10);
    const std::uint64_t last = le16(table, p + 14);
    Volume v;
    v.offset = first * cylinder_bytes;
    if (table[p] == 0 || first == 0 || last < first || v.offset >= disk->size()) {
      continue;
    }
    v.size = std::min((last - first + 1) * cylinder_bytes, disk->size() - v.offset);
    for (std::size_t n = 0; n < 16; ++n) {
      const auto c = table[p + 16 + n];
      v.name += c == 0 ? ' ' : c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
    v.name.erase(v.name.find_last_not_of(' ') + 1);
    if (v.name.empty()) {
      v.name = std::format("partition {}", out.size() + 1);
    }
    v.type = std::format("type {:02X}h", table[p + 1] & 0x7F);
    out.push_back(std::move(v));
  }
}

// A Thomson disk's sides, each of which the machine has as a drive of its own. 320 KB are one side of 80 tracks or two of
// 40, which only the second side's directory tells.
void thomson_sides(const std::shared_ptr<const Source>& disk, std::vector<Volume>& out) {
  constexpr std::uint64_t kLarge = 327'680, kSmall = kLarge / 2;
  std::uint64_t side = disk->size() > kLarge ? kLarge : disk->size();
  if (disk->size() == kLarge &&
      open_disk_basic(std::make_shared<PartSource>(disk, kSmall, kSmall), std::nullopt) != nullptr) {
    side = kSmall;
  }
  for (std::uint64_t at = 0; at < disk->size(); at += side) {
    auto& v = out.emplace_back();
    v.name = side == disk->size() ? "" : std::format("side {}", out.size() - 1);
    v.offset = at;
    v.size = side;
  }
}

} // namespace

devices::GcrDisk recorded_gcr(const Format& f, const std::vector<std::uint8_t>& data) {
  return f.id == "p64"                       ? devices::load_p64(data)
         : f.id == "c64nib" || f.id == "nbz" ? devices::load_nib(data)
                                             : devices::load_gcr_disk(data);
}

devices::FluxDisk recorded_disk(const Format& f, const std::vector<std::uint8_t>& data) {
  return f.id == "oric"                           ? devices::load_oric_disk(data)
         : f.id == "msa"                          ? devices::load_st(data).disk
         : f.id == "stx"                          ? devices::load_stx(data)
         : f.id == "vdk"                          ? devices::flux_from_vdk(data)
         : f.id == "dim"                          ? devices::flux_from_dim(data)
         : f.id == "apd" || f.id == "jfd"         ? devices::load_archimedes_disc(data)
         : is_one_of(f.id, {"dmk", "jv3", "jv1"}) ? devices::load_trs80_disk(data, f.id)
         : is_one_of(f.id, {"sad", "sdf", "sbt"}) ? devices::load_sam_disk(data, "disk." + std::string(f.id))
                                                  : devices::load_disk_image(data);
}

std::optional<devices::GcrDisk> commodore_from_cells(const devices::FluxDisk& disk) {
  devices::GcrDisk out;
  int recorded = 0, own = 0;
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    const auto track = disk.track(cylinder, 0);
    if (track == nullptr || track->cell_count() == 0) {
      continue;
    }
    ++recorded;
    devices::GcrDisk::Track to;
    to.bit_count = static_cast<std::uint32_t>(track->cell_count());
    to.bits.resize((to.bit_count + 7) / 8);
    for (std::uint32_t i = 0; i < to.bit_count; ++i) {
      to.set_bit(i, track->cell(static_cast<int>(i)));
    }
    // its sectors' headers say which track it is, however the image counts them
    const auto blocks = devices::gcr_track_blocks(to);
    const auto header = std::ranges::find_if(blocks, &devices::GcrBlock::header_ok);
    if (header == blocks.end() || header->header_track < 1 ||
        header->header_track * 2 > devices::GcrDisk::kHalfTracks) {
      continue;
    }
    ++own;
    to.zone = static_cast<std::uint8_t>(devices::gcr_zone(header->header_track));
    out.tracks[static_cast<std::size_t>(header->header_track - 1) * 2] = std::move(to);
  }
  return own * 2 > recorded ? std::optional(std::move(out)) : std::nullopt;
}

namespace {

// The disk's sectors as a plain image, from any format that isn't one already.
void decode(Medium& m, const Format& f, const std::vector<std::uint8_t>& data) {
  if (is_one_of(f.id, {"g64", "g71", "p64", "c64nib", "nbz"})) {
    const auto disk = recorded_gcr(f, data);
    m.sectors = std::make_shared<MemorySource>(f.id == "g71" ? devices::to_d71(disk) : devices::to_d64(disk));
    if (!devices::sectors_all_read(disk)) {
      m.problem = kUnread;
    }
    return;
  }
  if (is_one_of(f.id, {"woz", "nib", "apple2a2r"})) {
    namespace apple = devices::apple_disk;
    const bool small = f.id == "woz" && data.size() > 21 && data[21] == 2; // a 3.5" disk
    auto read = apple::Image::load(data, f.id == "apple2a2r" ? "a2r" : f.id, small ? apple::Medium::Inch35 : apple::Medium::Inch525).sectors();
    m.sectors = std::make_shared<MemorySource>(std::move(read.bytes));
    if (!read.whole) {
      m.problem = kUnread;
    }
    return;
  }
  const auto disk = recorded_disk(f, data);
  auto flux = flat_image(disk);
  if (flux.source == nullptr && f.id == "ipf") {
    if (const auto commodore = commodore_from_cells(disk)) {
      m.sectors = std::make_shared<MemorySource>(devices::to_d64(*commodore));
      if (!devices::sectors_all_read(*commodore)) {
        m.problem = kUnread;
      }
      return;
    }
  }
  if (flux.source == nullptr) {
    m.problem = "no sector on it can be read: it is blank, or its tracks are of its own kind";
    return;
  }
  if (flux.layout.odd_sectors != 0 && decode_uneven(m, disk)) {
    return;
  }
  m.sectors = flux.source;
  m.layout = flux.layout;
}

// An Atari 8-bit's sectors, all of one size: the first three hold 128 bytes whatever the others do.
std::shared_ptr<const Source> atari_sectors(std::span<const std::uint8_t> data, std::size_t size) {
  if (size == 128 || data.size() % size == 0) {
    return std::make_shared<MemorySource>(std::vector<std::uint8_t>(data.begin(), data.end()));
  }
  std::vector<std::uint8_t> out(3 * size);
  for (std::size_t n = 0; n < 3 && (n + 1) * 128 <= data.size(); ++n) {
    std::ranges::copy(data.subspan(n * 128, 128), out.begin() + static_cast<std::ptrdiff_t>(n * size));
  }
  const auto rest = data.subspan(std::min<std::size_t>(384, data.size()));
  out.insert(out.end(), rest.begin(), rest.end());
  return std::make_shared<MemorySource>(std::move(out));
}

// Puts a match with files that make sense before others that only had the right size.
void settle(Medium& m) {
  if (m.volumes.empty() || m.volumes.front().files == nullptr || m.matches.empty() ||
      m.matches.front().certainty >= Certainty::Contents) {
    return;
  }
  const auto files = m.volumes.front().files->name();
  const auto fits = [&](const Format& f) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 21> kUsual = {
        {{"Commodore", "d64 d71 d81 d80 d82"},
         {"AmigaDOS", "adf hdf"},
         {"PFS3", "hdf"},
         {"Atari DOS", "xfd"},
         {"SpartaDOS", "xfd"},
         {"Opus", "opd"},
         {"Sedoric", "dsk"},
         {"MDOS", "d40"},
         {"TR-DOS", "trd"},
         {"+D", "mgt"},
         {"SAM DOS", "mgt"},
         {"Acorn DFS", "ssd dsd"},
         {"ADFS", "adfs hdf"},
         {"Thomson", "fd"},
         {"ISO 9660", "iso"},
         {"Agat DOS", "agat aim"},
         {"RT-11", "sectors bkd"},
         {"Luxor", "abc"},
         {"CP/M (Juku)", "juk"},
         {"CP/M (IQ 151)", "iqd"},
         {"", "sectors hdf"}}};
    const auto usual = std::ranges::find_if(kUsual, [&](const auto& u) { return files.starts_with(u.first); });
    return usual->second.find(f.id) != std::string_view::npos;
  };
  auto it = std::ranges::find_if(m.matches, [&](const Match& x) { return fits(*x.format); });
  if (it == m.matches.end()) {
    it = std::ranges::find_if(m.matches, [](const Match& x) { return x.format->id == "sectors"; });
  }
  if (it != m.matches.end()) {
    it->certainty = Certainty::Contents;
    it->reason = std::string(std::string_view("AEIO").find(files.front()) != std::string_view::npos ? "it holds an "
                                                                                                    : "it holds a ") +
                 files + " disk";
    std::rotate(m.matches.begin(), it, it + 1);
  }
}

// The size of an Atari 8-bit's sectors; 0 for any other disk.
std::size_t atari_sector_size(std::string_view id, std::span<const std::uint8_t> data) {
  return id == "atr" ? (le16(data, 4) == 256 ? 256 : 128) : id == "xfd" ? (data.size() > 133'120 ? 256 : 128) : 0;
}

// The files on a Dragon's or a Color Computer's disk.
std::unique_ptr<FilingSystem> dragon_or_coco_files(const std::shared_ptr<const Source>& sectors) {
  for (const auto open : {open_dragon_dos, open_os9_rbf}) {
    if (auto files = open(sectors)) {
      return files;
    }
  }
  return open_disk_basic(sectors, std::nullopt);
}

// The volumes on the disk's sectors, and the files on each.
// A Saturn's own memory, its cartridge's, or one after the other, plain in `m.sectors`.
void saturn_volumes(Medium& m) {
  const auto parts = devices::saturn_backups(*m.data);
  std::uint64_t at = 0;
  for (const auto& part : parts) {
    auto& v = m.volumes.emplace_back();
    v.name = parts.size() == 1 ? "" : at == 0 ? "The console's memory" : "The cartridge";
    v.offset = at;
    v.size = part.size;
    v.source = std::make_shared<PartSource>(m.sectors, at, v.size);
    v.files = open_saturn_backup(v.source);
    at += v.size;
  }
}

void find_volumes(Medium& m, std::size_t atari);

// A file with no sectors: its parts, and what it says of itself.
void look_at_contents(Medium& m, const Format& f, const std::shared_ptr<const Source>& whole,
                      const std::vector<std::uint8_t>* data) {
  if (data == nullptr) {
    m.problem = "it is too large to look inside";
    return;
  }
  try {
    auto contents = open_contents(f, *data, m.name);
    m.facts = std::move(contents.facts);
    m.problem = std::move(contents.problem);
    if (contents.files != nullptr) {
      auto& v = m.volumes.emplace_back();
      v.size = whole->size();
      v.source = whole;
      v.files = std::move(contents.files);
    }
  } catch (const std::exception& e) {
    m.problem = e.what();
  }
}

void look_inside(Medium& m, const std::shared_ptr<const Source>& whole, const std::vector<std::uint8_t>* data,
                 const std::filesystem::path& folder = {}) {
  const auto* f = m.format();
  if (f == nullptr || f->probe == nullptr || m.matches.front().certainty == Certainty::Possible) {
    // nothing sure: an odd size, or another name. Files on it settle the matter.
    auto sectors = whole;
    auto files = filing_system(whole, std::nullopt);
    // a JVC image may have up to five bytes before its sectors, which say how the disk is laid out
    if (const auto lead = whole->size() % 256; files == nullptr && lead >= 1 && lead <= 5) {
      sectors = std::make_shared<PartSource>(whole, lead, whole->size() - lead);
      files = dragon_or_coco_files(sectors);
    }
    if (files != nullptr) {
      m.sectors = sectors;
      m.volumes.emplace_back();
      m.volumes.back().size = sectors->size();
      m.volumes.back().source = sectors;
      m.volumes.back().files = std::move(files);
      const auto name = m.volumes.back().files->name();
      const auto* own = find_format(name.starts_with("Acorn DFS") ? "ssd"
                                    : name.starts_with("ADFS")    ? "adfs"
                                                                  : "sectors");
      if (std::ranges::none_of(m.matches, [&](const Match& x) { return x.format == own; })) {
        m.matches.push_back({own, Certainty::Possible, ""}); // the files say it is
      }
      settle(m);
      return;
    }
  }
  if (f == nullptr) {
    m.problem = "Vitrine doesn't know this kind of file";
    return;
  }
  if (f->kind == Kind::Tape && data != nullptr) {
    try {
      if (auto files = open_tape(f->id, *data)) {
        auto& v = m.volumes.emplace_back();
        v.size = whole->size();
        v.source = whole;
        v.files = std::move(files);
      }
    } catch (const std::exception& e) {
      m.problem = e.what();
    }
  }
  if (f->kind == Kind::Tape) {
    return;
  }
  if (f->id == "psxcard" && data != nullptr) { // behind another program's header, or without its free blocks
    m.sectors = std::make_shared<MemorySource>(devices::psx_card_with(*data, {}));
    auto& v = m.volumes.emplace_back();
    v.size = m.sectors->size();
    v.source = m.sectors;
    v.files = open_psx_card(m.sectors);
    return;
  }
  if (f->id == "vmuflash" && data != nullptr) {
    m.sectors = std::make_shared<MemorySource>(devices::vmu_flash_with(*data, {}));
    auto& v = m.volumes.emplace_back();
    v.size = m.sectors->size();
    v.source = m.sectors;
    v.files = open_vmu_flash(m.sectors);
    return;
  }
  if (f->id == "megacdbackup" && data != nullptr) {
    m.sectors = whole;
    auto& v = m.volumes.emplace_back();
    v.size = whole->size();
    v.source = whole;
    v.files = open_mega_cd_backup(whole);
    return;
  }
  if (f->id == "satbackup" && data != nullptr) { // the console's own, the cartridge's, or one after the other
    const auto parts = devices::saturn_backups(*data);
    std::vector<std::uint8_t> plain;
    for (const auto& part : parts) {
      const auto memory = devices::saturn_backup_in(*data, part);
      plain.insert(plain.end(), memory.begin(), memory.end());
    }
    m.sectors = std::make_shared<MemorySource>(std::move(plain));
    saturn_volumes(m);
    return;
  }
  if (f->kind >= Kind::Cartridge) { // neither sectors nor a signal
    look_at_contents(m, *f, whole, data);
    return;
  }
  std::size_t atari = 0; // an Atari 8-bit's disk: its sectors' size
  try {
    if (is_odd_disk(f->id) && data != nullptr) {
      auto disk = open_odd_disk(f->id, *data, m.name);
      m.facts = std::move(disk.facts);
      m.problem = std::move(disk.problem);
      if (disk.sectors == nullptr) {
        auto& v = m.volumes.emplace_back();
        v.size = whole->size();
        v.source = whole;
        v.files = std::move(disk.files);
        return;
      }
      m.sectors = std::move(disk.sectors);
      m.layout = disk.layout;
    } else if (f->id == "chd") {
      constexpr std::uint64_t kLargest = 2ull << 30;
      if (data == nullptr && whole->size() > kLargest) {
        throw std::runtime_error("it is too large to look inside");
      }
      m.disc = std::make_shared<const devices::optical::CdImage>(devices::optical::CdImage::from_chd(
          data != nullptr ? *data : whole->bytes(0, static_cast<std::size_t>(whole->size()))));
    } else if (f->id == "mmi") { // the first side's digital tracks
      const auto laser =
          std::make_shared<const devices::optical::LaserDisc>(std::make_shared<const WholeFile>(whole));
      m.facts.push_back({"System", laser->system()});
      for (const auto& side : laser->sides()) {
        m.facts.push_back({side.name(), std::format("{} pictures{}", side.frames(),
                                                    side.has_digital() ? "" : ", no digital tracks")});
      }
      m.disc = std::shared_ptr<const devices::optical::CdImage>(laser, &laser->sides().front().sectors());
    } else if (f->id == "cue" && data != nullptr && !folder.empty()) {
      m.disc = std::make_shared<const devices::optical::CdImage>(devices::optical::CdImage::from_cue(
          std::string_view(reinterpret_cast<const char*>(data->data()), data->size()),
          [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
            // only the name: a cue sheet from elsewhere may give a whole path
            const auto file = folder / std::filesystem::path(std::u8string(name.begin(), name.end())).filename();
            std::error_code none;
            if (!std::filesystem::is_regular_file(file, none)) {
              return std::nullopt;
            }
            const FileSource track(file);
            return track.bytes(0, static_cast<std::size_t>(track.size()));
          }));
    } else if (is_one_of(f->id,
                         {"edsk", "dsk", "hfe", "hxcmfm", "scp", "mfi", "ipf", "ctraw", "udi", "fdi", "td0", "anadisk", "copyqm", "d88",    "pc98fdi", "nfd",
                          "scl",  "trd", "g64", "g71", "p64", "oric",  "msa", "stx", "imd",    "woz",     "nib", "apple2a2r",
                          "dim",  "apd", "jfd", "dmk", "jv3", "jv1",   "sad", "sdf", "sbt", "c64nib", "nbz"})) {
      if (data != nullptr) {
        if (const auto disks = f->id == "d88" ? devices::joined_d88(*data) : decltype(devices::joined_d88({})){};
            !disks.empty()) {
          for (const auto& disk : disks) {
            const auto flux = flat_image(devices::flux_from_d88(disk));
            auto& v = m.volumes.emplace_back();
            v.name = std::format("disk {}", m.volumes.size());
            if (flux.source != nullptr) {
              v.size = flux.source->size();
              v.files = filing_system(flux.source, flux.layout);
              v.source = flux.source;
            }
          }
          return;
        }
        decode(m, *f, *data);
      }
    } else if (f->id == "vdk") { // a header, then the sectors as they are
      const auto h = whole->bytes(0, 12);
      const std::uint64_t start = le16(h, 2);
      if ((h[11] & 7) != 0) {
        throw std::runtime_error("this VDK is compressed, which Vitrine doesn't read");
      }
      if (h[8] == 0 || h[9] > 2 || start >= whole->size()) {
        throw std::runtime_error("this VDK's header is damaged");
      }
      m.layout = FluxLayout{h[8], std::max<int>(h[9], 1), 18, 256, 1, 0};
      m.sectors = std::make_shared<PartSource>(whole, start, whole->size() - start);
    } else if (f->id == "pcmflp") { // a header with the shape, then the sectors as they are
      constexpr std::uint64_t kHeader = 13;
      const auto h = whole->bytes(0, static_cast<std::size_t>(kHeader));
      const auto word = [&](std::size_t at) { return static_cast<int>(le16(h, at)); };
      m.layout = FluxLayout{word(7), word(5), word(9), word(11), 1, 0};
      m.sectors = std::make_shared<PartSource>(whole, kHeader, whole->size() - kHeader);
    } else if (f->id == "chdhd") {
      m.sectors = std::make_shared<ChdSource>(whole);
    } else if (f->id == "rshdf") {
      const auto h = whole->bytes(0, 16);
      if ((h[8] & 1) != 0) {
        throw std::runtime_error("this image keeps only half of each sector, which Vitrine doesn't read");
      }
      const std::uint64_t start = le16(h, 9);
      m.sectors = std::make_shared<PartSource>(whole, start, whole->size() - std::min(start, whole->size()));
    } else if (f->id == "atr" && data != nullptr) {
      atari = atari_sector_size(f->id, *data);
      m.sectors = atari_sectors(std::span(*data).subspan(16), atari);
    } else if (f->id == "mdv" && data != nullptr) { // whatever the image, as QLAY has it
      m.sectors = std::make_shared<MemorySource>(devices::MicrodriveTape(*data).image());
    } else if (f->id == "sap" && data != nullptr) {
      auto sap = devices::read_sap(*data);
      std::vector<Range> bad;
      for (const auto at : sap.bad) {
        bad.push_back({at, sap.sector_size});
      }
      if (!bad.empty()) {
        m.problem = kUnread;
      }
      m.sectors = std::make_shared<MemorySource>(std::move(sap.bytes), std::move(bad));
    } else if (is_one_of(f->id, {"atx", "dcm"}) && data != nullptr) {
      const auto disk = devices::atari8::DiskImage::load(*data, "disk." + std::string(f->id));
      atari = static_cast<std::size_t>(disk.sector_size());
      std::vector<std::uint8_t> sectors(atari * static_cast<std::size_t>(disk.sector_count()));
      for (int n = 1; n <= disk.sector_count(); ++n) {
        const auto sector = disk.sector_data(n);
        std::copy_n(sector.begin(), std::min(sector.size(), atari),
                    sectors.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(n - 1) * atari));
      }
      m.sectors = std::make_shared<MemorySource>(std::move(sectors));
    } else if (is_one_of(f->id, {"agat", "aim"}) && data != nullptr &&
               data->size() != devices::agat_disk::kRawSize) { // else its sectors as they are
      m.sectors = agat_sectors(*data, f->id, m.problem);
    } else if (f->id == "xfd" && data != nullptr) {
      atari = atari_sector_size(f->id, *data);
      m.sectors = atari_sectors(*data, atari);
    } else if (f->id == "dc42") {
      m.sectors = std::make_shared<PartSource>(whole, 84, be32(whole->bytes(64, 4), 0));
    } else if (f->id == "hdi" || f->id == "nhd") {
      const bool hdi = f->id == "hdi";
      const auto h = whole->bytes(0, 0x120);
      const std::size_t start = le32(h, hdi ? 0x08 : 0x110);
      m.sector_bytes = hdi ? le32(h, 16) : le16(h, 0x11C);
      m.cylinder_bytes = m.sector_bytes * (hdi ? std::uint64_t{le32(h, 20)} * le32(h, 24)
                                               : std::uint64_t{le16(h, 0x11A)} * le16(h, 0x118));
      m.sectors =
          std::make_shared<PartSource>(whole, start, whole->size() - std::min<std::uint64_t>(start, whole->size()));
    } else if (f->id == "vhd98" || f->id == "slh" || f->id == "thd") { // the PC-98's, with its shape in front
      const auto h = whole->bytes(0, 512);
      const bool virtual98 = f->id == "vhd98", slh = f->id == "slh";
      const std::uint64_t start = virtual98 ? 0xDC : slh ? 512 : 256;
      m.sector_bytes = virtual98 ? le16(h, 0x8E) : slh ? le32(h, 0x0C) : 256;
      m.cylinder_bytes = m.sector_bytes * (virtual98 ? std::uint64_t{h[0x90]} * h[0x91]
                                           : slh     ? std::uint64_t{le32(h, 0x14)} * le32(h, 0x18)
                                                     : std::uint64_t{8} * 33);
      m.sectors = std::make_shared<PartSource>(whole, start, whole->size() - std::min(start, whole->size()));
    } else if (f->id == "2mg") {
      const auto h = whole->bytes(0, 64);
      m.sectors = std::make_shared<PartSource>(whole, le32(h, 24), le32(h, 28));
    } else if (f->id == "dms" && data != nullptr) {
      m.sectors = std::make_shared<MemorySource>(unpack_dms(*data, m.problem));
    } else if (is_one_of(f->id, {"adz", "hdz"}) && data != nullptr) {
      auto disk = gunzip(*data);
      if (!disk) {
        throw std::runtime_error("this file isn't compressed as its name says, or is damaged");
      }
      m.sectors = std::make_shared<MemorySource>(std::move(*disk));
    } else if (!is_one_of(f->id, {"dms", "adz", "hdz", "cue"})) {
      m.sectors = whole;
      if (f->id == "ldf") {
        const bool large = whole->size() == 819200;
        m.layout = FluxLayout{large ? 80 : 40, large ? 2 : 1, 10, 512, 1, 0};
      } else if (f->id == "nasdos") {
        m.layout = FluxLayout{80, whole->size() > devices::NasDos::kSide ? 2 : 1, 16, 256, 1, 0};
      } else if (f->id == "fd5") {
        m.layout = FluxLayout{40, 1, 16, 256, 1, 0};
      } else if (f->id == "exeldos") {
        m.layout = FluxLayout{80, whole->size() > devices::ExelDos::kSide ? 2 : 1, 16, 256, 0, 0};
      } else if (f->id == "pm") {
        m.layout = FluxLayout{static_cast<int>((whole->size() + 2559) / 2560), 1, 10, 256, 0, 0};
      } else if (f->id == "kdi") {
        m.layout = FluxLayout{80, 2, 5, 1024, 1, 0};
      } else if (f->id == "apfdsk") {
        m.layout = FluxLayout{34, 1, 8, 256, 1, 0};
      }
    }
  } catch (const std::exception& e) {
    m.problem = e.what();
  }
  if (m.disc != nullptr) {
    m.sectors = std::make_shared<CdSource>(m.disc);
  }
  if (m.sectors != nullptr && is_one_of(f->id, {"chdhd", "rshdf"})) {
    const auto inside = identify(m.sectors->bytes(0, kProbeBytes), m.sectors->size(), "disk.hdf");
    m.inside = inside.empty() ? nullptr : inside.front().format;
  }
  if (m.sectors == nullptr) {
    if (m.problem.empty()) {
      m.problem = "the tool can't look inside this kind yet";
    }
    return;
  }
  find_volumes(m, atari);
}

void find_volumes(Medium& m, std::size_t atari) {
  const auto* f = m.inside != nullptr ? m.inside : m.format();
  if (f->id == "rdb") {
    amiga_partitions(m.sectors, m.volumes);
  } else if (f->id == "apm") {
    mac_partitions(m.sectors, m.volumes);
  } else if (f->id == "ahdi") {
    atari_partitions(m.sectors, m.volumes);
  } else if (f->id == "mbr") {
    pc_partitions(m.sectors, m.volumes);
  } else if (is_one_of(f->id, {"hdi", "nhd", "vhd98", "slh", "thd"})) {
    pc98_partitions(m.sectors, m.sector_bytes, m.cylinder_bytes, m.volumes);
  } else if (f->id == "dsd") {
    for (int side = 0; side < 2; ++side) {
      auto& v = m.volumes.emplace_back();
      v.name = side == 0 ? "side 0" : "side 2"; // as DFS numbers its drives
      v.source = std::make_shared<SideSource>(m.sectors, side, 10 * 256);
      v.size = v.source->size();
    }
  } else if (is_one_of(f->id, {"fd", "sap"})) {
    thomson_sides(m.sectors, m.volumes);
  } else {
    m.volumes.emplace_back();
    m.volumes.back().size = m.sectors->size();
  }
  if (m.volumes.empty() && is_one_of(f->id, {"hdi", "nhd", "vhd98", "slh", "thd"})) { // no partitions: the whole disk
    m.volumes.emplace_back();
    m.volumes.back().size = m.sectors->size();
  }
  for (auto& v : m.volumes) {
    if (v.source != nullptr) {
      v.files = open_acorn_dfs(v.source, m.format() != nullptr && m.format()->id == "dsd");
      continue;
    }
    v.source = v.offset == 0 && v.size == m.sectors->size() ? m.sectors
                                                            : std::make_shared<PartSource>(m.sectors, v.offset, v.size);
    if (v.source == m.sectors) {
      if (auto view = open_fat_geometry(m.sectors)) {
        v.size = view->size();
        v.source = std::move(view);
      }
    }
    if (atari != 0) {
      v.files = open_sparta_dos(v.source, atari);
      if (v.files == nullptr) {
        v.files = open_atari_dos(v.source, atari);
      }
      continue;
    }
    v.files = f->id == "mdv"   ? open_ql_cartridge(v.source)
              : f->id == "mdr" ? open_zx_cartridge(v.source)
                               : filing_system(v.source, m.layout);
    if (v.files == nullptr && m.layout && m.layout->sides == 2 && m.volumes.size() == 1) {
      // files on one side only, with something of the game's own on the other
      auto side = std::make_shared<SideSource>(m.sectors, 0,
                                               static_cast<std::uint64_t>(m.layout->sectors) *
                                                   static_cast<std::uint64_t>(m.layout->sector_size));
      auto one = *m.layout;
      one.sides = 1;
      if (auto files = filing_system(side, one)) {
        v.name = "side 0";
        v.size = side->size();
        v.source = std::move(side);
        v.files = std::move(files);
      }
    }
  }
  settle(m);
  // A disk with nothing on it has no files to tell its kind by, so its name does.
  if (m.format() != nullptr && m.volumes.size() == 1 && m.volumes[0].files == nullptr) {
    auto& v = m.volumes[0];
    v.files = m.format()->id == "mgt"   ? open_mgt(v.source, true)
              : m.format()->id == "ssd" ? open_acorn_dfs(v.source, true)
                                        : nullptr;
  }
}

} // namespace

namespace {

// What a gzipped file's name was before it: "disk.adz" was disk.adf, and "disk.d64.gz" disk.d64.
std::string unpacked_name(const std::string& name) {
  const auto dot = name.rfind('.');
  if (dot == std::string::npos) {
    return name;
  }
  const auto stem = name.substr(0, dot);
  const auto extension = upper(std::string_view(name).substr(dot + 1));
  if (extension == "HDZ") {
    return stem + ".hdf";
  }
  if (extension == "VGZ" || extension == "VGM") {
    return stem + ".vgm";
  }
  const bool whole = extension == "GZ" && stem.find_last_of('.') != std::string::npos && stem.size() - stem.rfind('.') <= 5;
  return whole || upper(stem).ends_with(".HDF") ? stem : stem + ".adf";
}

Medium open_held(std::vector<std::uint8_t> data, std::string name, const std::filesystem::path& folder) {
  Medium m;
  m.name = std::move(name);
  m.size = data.size();
  if (is_gzip(data) && !m.name.ends_with(".uef")) { // an ADZ, or any image squeezed the same way
    if (auto plain = gunzip(data)) {
      data = std::move(*plain);
      m.name = unpacked_name(m.name);
    }
  }
  const auto whole = std::make_shared<MemorySource>(std::move(data));
  m.data = std::make_shared<const std::vector<std::uint8_t>>(whole->bytes(0, static_cast<std::size_t>(whole->size())));
  m.matches = identify(std::span(*m.data).first(std::min(m.data->size(), kProbeBytes)), whole->size(), m.name);
  look_inside(m, whole, m.data.get(), folder);
  return m;
}

} // namespace

Medium reopen(const Medium& like, std::shared_ptr<const Source> sectors) {
  Medium m;
  m.name = like.name;
  m.size = like.size;
  m.matches = like.matches;
  m.layout = like.layout;
  m.data = like.data;
  m.sectors = std::move(sectors);
  m.inside = like.inside;
  m.sector_bytes = like.sector_bytes;
  m.cylinder_bytes = like.cylinder_bytes;
  if (m.format() != nullptr && m.format()->id == "satbackup") {
    saturn_volumes(m);
  } else if (m.format() != nullptr) {
    find_volumes(m, m.data != nullptr ? atari_sector_size(m.format()->id, *m.data) : 0);
  }
  return m;
}

Medium open_medium(std::vector<std::uint8_t> data, std::string name) {
  return open_held(std::move(data), std::move(name), {});
}

Medium open_medium_file(const std::filesystem::path& path) {
  constexpr std::uint64_t kHeld = 64u << 20;
  const auto whole = std::make_shared<FileSource>(path);
  const auto text = path.filename().u8string();
  std::string name(text.begin(), text.end());
  if (whole->size() <= kHeld) {
    return open_held(whole->bytes(0, static_cast<std::size_t>(whole->size())), std::move(name),
                     std::filesystem::absolute(path).parent_path());
  }
  Medium m;
  m.name = std::move(name);
  m.size = whole->size();
  m.matches = identify(whole->bytes(0, kProbeBytes), m.size, m.name);
  look_inside(m, whole, nullptr);
  return m;
}

std::optional<FileEntry> find_file(const FilingSystem& files, std::string_view path) {
  const auto same = [](std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::ranges::equal(a, b, {}, lower, lower);
  };
  std::optional<FileEntry> at;
  // a name may hold a slash of its own (a C64's), so the whole of what is left is tried first
  while (true) {
    if (at && !at->folder) {
      return std::nullopt;
    }
    const auto entries = files.list(at ? &*at : nullptr);
    if (const auto it = std::ranges::find_if(entries, [&](const FileEntry& e) { return e.name == path; });
        it != entries.end()) {
      return *it;
    }
    if (const auto it = std::ranges::find_if(entries, [&](const FileEntry& e) { return same(e.name, path); });
        it != entries.end()) {
      return *it;
    }
    const auto slash = path.find('/');
    if (slash == std::string_view::npos) {
      return std::nullopt;
    }
    const auto it = std::ranges::find_if(
        entries, [&](const FileEntry& e) { return e.folder && same(e.name, path.substr(0, slash)); });
    if (it == entries.end()) {
      return std::nullopt;
    }
    at = *it;
    path.remove_prefix(slash + 1);
  }
}

const FileEntry* resource_fork(std::span<const FileEntry> folder, const FileEntry& file) {
  const auto it = std::ranges::find_if(
      folder, [&](const FileEntry& e) { return e.kind == "resource fork" && e.name == file.name + ".rsrc"; });
  return it != folder.end() && !file.folder ? &*it : nullptr;
}

std::string safe_file_name(std::string_view name) {
  std::string out;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    out += u < 0x20 || u == 0x7F || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos ? '_' : c;
  }
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) { // Windows drops them
    out.back() = '_';
  }
  if (out.empty()) {
    return "_";
  }
  if (out.size() > 200) {
    out.resize(200);
  }
  std::string stem = out.substr(0, out.find('.'));
  std::ranges::transform(stem, stem.begin(),
                         [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  const bool port =
      stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9';
  if (port || is_one_of(stem, {"CON", "PRN", "AUX", "NUL"})) {
    out.insert(0, "_"); // a device, not a file
  }
  return out;
}

} // namespace vitrine::media
