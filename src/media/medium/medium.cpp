// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/medium.h"

#include "common/compress.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <stdexcept>

namespace vitrine::media {
namespace {

bool is_one_of(std::string_view id, std::initializer_list<std::string_view> ids) {
  return std::ranges::find(ids, id) != ids.end();
}

// A CD's data sectors, each at its own address; silence reads as unreadable.
class CdSource : public Source {
public:
  explicit CdSource(devices::optical::CdImage disc) : disc_(std::move(disc)) {}
  [[nodiscard]] std::uint64_t size() const override { return static_cast<std::uint64_t>(disc_.leadout()) * kSector; }
  bool read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
    std::array<std::uint8_t, kSector> s = {};
    bool good = true;
    while (!out.empty()) {
      const auto within = static_cast<std::size_t>(offset % kSector);
      const auto count = std::min(out.size(), kSector - within);
      const auto lba = static_cast<std::int32_t>(std::min<std::uint64_t>(offset / kSector, 0x7FFFFFFF));
      if (!disc_.read_data(lba, s)) {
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
  devices::optical::CdImage disc_;
};

std::unique_ptr<FilingSystem> filing_system(const std::shared_ptr<const Source>& source,
                                            const std::optional<FluxLayout>& layout) {
  if (layout) {
    if (auto cpm = open_cpm(source, *layout)) {
      return cpm;
    }
  }
  // the surest marks first; DFS has the least of one
  for (const auto open : {open_iso9660, open_mac, open_amiga_dos, open_pfs3, open_prodos, open_apple_dos, open_trdos,
                          open_mgt, open_cbm_dos, open_fat, open_acorn_dfs}) {
    if (auto files = open(source)) {
      return files;
    }
  }
  return nullptr;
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

// The disk's sectors as a plain image, from any format that isn't one already.
void decode(Medium& m, const Format& f, const std::vector<std::uint8_t>& data) {
  if (is_one_of(f.id, {"g64", "g71", "p64"})) {
    const auto disk = f.id == "p64" ? devices::load_p64(data) : devices::load_gcr_disk(data);
    m.sectors = std::make_shared<MemorySource>(f.id == "g71" ? devices::to_d71(disk) : devices::to_d64(disk));
    if (!devices::sectors_all_read(disk)) {
      m.problem = "some of its sectors can't be read (a protected or damaged disk); they are shown as zeros";
    }
    return;
  }
  auto flux = flat_image(f.id == "oric" ? devices::load_oric_disk(data) : devices::load_disk_image(data));
  if (flux.source == nullptr) {
    m.problem = "no sector on it can be read";
    return;
  }
  m.sectors = flux.source;
  m.layout = flux.layout;
}

// Puts a match with files that make sense before others that only had the right size.
void settle(Medium& m) {
  if (m.volumes.empty() || m.volumes.front().files == nullptr || m.matches.empty() ||
      m.matches.front().certainty >= Certainty::Contents) {
    return;
  }
  const auto files = m.volumes.front().files->name();
  const auto fits = [&](const Format& f) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kUsual = {
        {{"Commodore", "d64 d71 d81 d80 d82"},
         {"AmigaDOS", "adf hdf"},
         {"PFS3", "hdf"},
         {"TR-DOS", "trd"},
         {"+D", "mgt"},
         {"SAM DOS", "mgt"},
         {"Acorn DFS", "ssd dsd"},
         {"ISO 9660", "iso"},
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
    it->reason = "it holds a " + files + " disk";
    std::rotate(m.matches.begin(), it, it + 1);
  }
}

void look_inside(Medium& m, const std::shared_ptr<const Source>& whole, const std::vector<std::uint8_t>* data) {
  const auto* f = m.format();
  if (f == nullptr || f->probe == nullptr || m.matches.front().certainty == Certainty::Possible) {
    // nothing sure: an odd size, or another name. Files on it settle the matter.
    if (auto files = filing_system(whole, std::nullopt)) {
      m.sectors = whole;
      m.volumes.emplace_back();
      m.volumes.back().size = whole->size();
      m.volumes.back().source = whole;
      m.volumes.back().files = std::move(files);
      const auto name = m.volumes.back().files->name();
      const auto* own = find_format(name == "Acorn DFS" ? "ssd" : "sectors");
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
  if (f->kind == Kind::Tape || f->kind == Kind::QuickDisk) {
    return;
  }
  try {
    if (f->id == "chd") {
      constexpr std::uint64_t kLargest = 2ull << 30;
      if (data == nullptr && whole->size() > kLargest) {
        throw std::runtime_error("it is too large to look inside");
      }
      m.sectors = std::make_shared<CdSource>(devices::optical::CdImage::from_chd(
          data != nullptr ? *data : whole->bytes(0, static_cast<std::size_t>(whole->size()))));
    } else if (is_one_of(f->id, {"edsk", "dsk", "hfe", "scp", "ipf", "ctraw", "udi", "fdi", "td0", "d88", "scl", "trd",
                                 "g64", "g71", "p64", "oric"})) {
      if (data != nullptr) {
        decode(m, *f, *data);
      }
    } else if (f->id == "dc42") {
      m.sectors = std::make_shared<PartSource>(whole, 84, be32(whole->bytes(64, 4), 0));
    } else if (f->id == "2mg") {
      const auto h = whole->bytes(0, 64);
      m.sectors = std::make_shared<PartSource>(whole, le32(h, 24), le32(h, 28));
    } else if (!is_one_of(f->id, {"stx", "msa", "dms", "atr", "atx", "imd", "woz", "vdk", "adz"})) {
      m.sectors = whole;
    }
  } catch (const std::exception& e) {
    m.problem = e.what();
  }
  if (m.sectors == nullptr) {
    if (m.problem.empty()) {
      m.problem = "the tool can't look inside this kind yet";
    }
    return;
  }
  if (f->id == "rdb") {
    amiga_partitions(m.sectors, m.volumes);
  } else if (f->id == "apm") {
    mac_partitions(m.sectors, m.volumes);
  } else if (f->id == "mbr") {
    pc_partitions(m.sectors, m.volumes);
  } else if (f->id == "dsd") {
    for (int side = 0; side < 2; ++side) {
      auto& v = m.volumes.emplace_back();
      v.name = side == 0 ? "side 0" : "side 2"; // as DFS numbers its drives
      v.source = std::make_shared<SideSource>(m.sectors, side, 10 * 256);
      v.size = v.source->size();
    }
  } else {
    m.volumes.emplace_back();
    m.volumes.back().size = m.sectors->size();
  }
  for (auto& v : m.volumes) {
    if (v.source != nullptr) {
      v.files = open_acorn_dfs(v.source);
      continue;
    }
    v.source = v.offset == 0 && v.size == m.sectors->size() ? m.sectors
                                                            : std::make_shared<PartSource>(m.sectors, v.offset, v.size);
    v.files = filing_system(v.source, m.layout);
  }
  settle(m);
}

} // namespace

Medium open_medium(std::vector<std::uint8_t> data, std::string name) {
  Medium m;
  m.name = std::move(name);
  m.size = data.size();
  if (is_gzip(data) && !m.name.ends_with(".uef")) { // an ADZ, or any image squeezed the same way
    if (auto plain = gunzip(data)) {
      data = std::move(*plain);
      if (const auto dot = m.name.rfind('.'); dot != std::string::npos) {
        m.name.resize(dot);
        m.name += std::string_view(m.name).ends_with("hdf") ? "" : ".adf";
      }
    }
  }
  const auto whole = std::make_shared<MemorySource>(std::move(data));
  const auto bytes = whole->bytes(0, static_cast<std::size_t>(whole->size()));
  m.matches = identify(std::span(bytes).first(std::min(bytes.size(), kProbeBytes)), whole->size(), m.name);
  look_inside(m, whole, &bytes);
  return m;
}

Medium open_medium_file(const std::filesystem::path& path) {
  constexpr std::uint64_t kHeld = 64u << 20;
  const auto whole = std::make_shared<FileSource>(path);
  const auto text = path.filename().u8string();
  std::string name(text.begin(), text.end());
  if (whole->size() <= kHeld) {
    return open_medium(whole->bytes(0, static_cast<std::size_t>(whole->size())), std::move(name));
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
