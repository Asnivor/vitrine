// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/convert/convert.h"

#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/formats/atarist/stx.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "media/convert/disk_convert.h"
#include "media/convert/tape_convert.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>

namespace vitrine::media {
namespace {

using devices::FluxDisk;
using devices::GcrDisk;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

constexpr auto kTargets = std::to_array<Target>({
    {"edsk", "dsk", "Extended DSK", "Amstrad CPC, PCW and Spectrum +3; keeps most protections"},
    {"hfe", "hfe", "HFE", "for a Gotek drive or the HxC tools; keeps every bit, not its timing"},
    {"d88", "d88", "D88", "Japanese machines"},
    {"trd", "trd", "TRD", "TR-DOS disks"},
    {"mgt", "mgt", "MGT", "+D, DISCiPLE and SAM Coupé; ten sectors a track"},
    {"img", "img", "MGT, side by side", "the same, one whole side and then the other"},
    {"opd", "opd", "OPD", "Opus Discovery"},
    {"adf", "adf", "ADF", "Amiga; sectors only"},
    {"st", "st", "ST", "Atari ST; sectors only"},
    {"msa", "msa", "MSA", "Atari ST; the same, made smaller"},
    {"ssd", "ssd", "SSD", "BBC Micro and Electron DFS, one side"},
    {"dsd", "dsd", "DSD", "BBC Micro and Electron DFS, two sides"},
    {"vdk", "vdk", "VDK", "Dragon"},
    {"d64", "d64", "D64", "Commodore 1541; sectors only"},
    {"d71", "d71", "D71", "Commodore 1571; sectors only"},
    {"d81", "d81", "D81", "Commodore 1581"},
    {"g64", "g64", "G64", "Commodore 1541; keeps every bit"},
    {"p64", "p64", "P64", "Commodore 1541; keeps every bit"},
});

constexpr auto kVmuTargets = std::to_array<Target>({
    {"vmu", "vmu", "Visual Memory", "all of it: Flycast, DEmul, Redream and most others"},
    {"dcm", "dcm", "Nexus card", "all of it, for the Nexus memory card"},
    {"dci", "dci", "One file, with its entry", "the Nexus card's and most programs for one file"},
    {"vmsfile", "vms", "One file by itself", "without its name and date"},
});

Conversion convert_vmu(View data, std::string_view name, const Target& target) {
  Conversion out;
  if (target.id == "vmu" || target.id == "dcm") {
    out.image = devices::vmu_flash_as(target.id == "dcm" ? devices::VmuFile::TurnedFlash : devices::VmuFile::Flash,
                                      devices::vmu_flash_with(data, name));
    return out;
  }
  const auto save = devices::vmu_loose_save(data, name);
  if (!save || (target.id != "dci" && target.id != "vmsfile")) {
    throw std::runtime_error("this can't be written as " + std::string(target.name));
  }
  if (target.id == "dci") {
    out.image = devices::vmu_dci_of(*save);
  } else {
    out.image = save->data;
    out.losses.emplace_back("its name in the memory, " + save->name() + ", and its date");
  }
  return out;
}

bool is_vmu(const Format& format) {
  return format.id == "vmuflash" || format.id == "vms" || format.id == "vmsdata" || format.id == "dci";
}

constexpr auto kMegaCdTargets = std::to_array<Target>({
    {"mcdown", "brm", "Mega-CD's own memory", "8K: Genesis Plus GX, PicoDrive and most others"},
    {"mcdcart", "brm", "Mega-CD's cartridge", "128K"},
});

constexpr auto kSaturnTargets = std::to_array<Target>({
    {"bkr", "bkr", "Saturn's own memory", "32K as it is: Mednafen, Ymir, RetroArch's Beetle Saturn"},
    {"bcr", "bcr", "Saturn's cartridge", "512K as it is: Mednafen, Ymir"},
    {"satram", "bin", "Saturn's own memory, spaced", "with FFh before each byte: Yabause and what came from it"},
});

Conversion convert_saturn(View data, const Target& target) {
  if (std::ranges::find(kSaturnTargets, target.id, &Target::id) == kSaturnTargets.end()) {
    throw std::runtime_error("a Saturn's saves can't be written as " + std::string(target.name));
  }
  Conversion out;
  out.image =
      devices::saturn_backup_with(data, target.id == "bcr" ? devices::kSaturnCartridge : devices::kSaturnMemory);
  if (target.id == "satram") {
    out.image = devices::spaced_saturn_backup(out.image);
  }
  if (const auto parts = devices::saturn_backups(data); parts.size() == 2) {
    out.losses.emplace_back(target.id == "bcr" ? "the saves in the console's own memory"
                                               : "the saves in the cartridge");
  }
  return out;
}

// A PlayStation's memory card, or one save. The PSP's and the PlayStation 3's are signed, so they are only read.
constexpr auto kCardTargets = std::to_array<Target>({
    {"mcr", "mcr", "Memory card", "the plain 128K: ePSXe, DuckStation, Mednafen, RetroArch (as .srm) and most others"},
    {"gme", "gme", "DexDrive card", "InterAct's DexDrive"},
    {"vgs", "vgs", "Virtual Game Station card", "Connectix' Virtual Game Station"},
    {"mcs", "mcs", "One save, with its entry", "PSXGameEdit, MemcardRex"},
    {"psxar", "psx", "One save, Action Replay", "Action Replay, Xploder and GameShark"},
});
std::span<const Target> card_targets() { return kCardTargets; }

bool is_psx(const Format& format) { return format.id == "psxcard" || format.id == "psxsave"; }

devices::PsxCardFile psx_kind(const Target& target) {
  using enum devices::PsxCardFile;
  return target.id == "gme"     ? DexDrive
         : target.id == "vgs"   ? GameStation
         : target.id == "mcs"   ? Entry
         : target.id == "psxar" ? ActionReplay
         : target.id == "mcr"   ? Card
                                : None;
}

Conversion convert_psx(View data, std::string_view name, const Target& target) {
  const auto kind = psx_kind(target);
  if (kind == devices::PsxCardFile::None) {
    throw std::runtime_error("a memory card can't be written as " + std::string(target.name));
  }
  Conversion out;
  if (devices::is_whole_card(kind)) {
    out.image = devices::psx_card_file_of(kind, devices::psx_card_with(data, name));
    if (devices::psx_card_file(data, data.size()) == devices::PsxCardFile::DexDrive &&
        std::ranges::any_of(data.subspan(0x40, 0xF00), [](std::uint8_t b) { return b != 0; })) {
      out.losses.emplace_back("the comments that the DexDrive's program kept");
    }
    return out;
  }
  const auto save = devices::psx_loose_save(data, name);
  if (!save) {
    throw std::runtime_error("this is a whole card: take one save out of it, and convert that");
  }
  out.image = devices::psx_save_file_of(kind, save->name, save->data);
  return out;
}

bool is_one_of(std::string_view id, std::initializer_list<std::string_view> ids) {
  return std::ranges::find(ids, id) != ids.end();
}

bool is_commodore(std::string_view id) { return is_one_of(id, {"d64", "d71", "g64", "g71", "p64"}); }

std::string extension(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string e(dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1));
  std::ranges::transform(e, e.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return e;
}

// ---- a disk of the PC's kind of tracks (MFM or FM) ----

FluxDisk flux_of(const Medium& medium, View data) {
  const auto* f = medium.format();
  const std::string id(f != nullptr ? f->id : "");
  if (is_one_of(id, {"edsk", "dsk", "hfe", "hxcmfm", "scp", "mfi", "ipf", "ctraw", "udi", "fdi", "td0", "anadisk", "copyqm", "d88", "pc98fdi",
                     "nfd", "scl", "trd"})) {
    return devices::load_disk_image(data);
  }
  if (id == "adf") {
    return devices::amiga_format::disk_from_adf(data);
  }
  if (id == "oric") {
    return devices::load_oric_disk(data);
  }
  if (id == "stx") {
    return devices::load_stx(data);
  }
  if (id == "vdk") {
    return devices::flux_from_vdk(data);
  }
  if (id == "d81") {
    return devices::load_d81(data);
  }
  if (id == "ssd" || id == "dsd") {
    return devices::load_acorn_disc("disk." + id, data);
  }
  if (id == "mgt") {
    return devices::flux_from_mgt(data, extension(medium.name) == "img");
  }
  const bool fat = !medium.volumes.empty() && medium.volumes.front().files != nullptr &&
                   medium.volumes.front().files->name().starts_with("FAT12");
  const auto ext = extension(medium.name);
  if (id == "opd") {
    return devices::flux_from_opd(data);
  }
  if (is_one_of(ext, {"d40", "d80"}) && devices::is_d80_image(data)) {
    return devices::flux_from_d80(data);
  }
  if (id == "msa" || (id == "sectors" && (fat || ext == "st"))) {
    return devices::load_st(data).disk;
  }
  throw std::runtime_error("Vitrine can't write a disk of this kind in that format");
}

struct Sectors {
  std::vector<devices::DecodedSector> list;
  std::vector<bool> weak; // whether each reads differently the next time
  std::vector<devices::mfm_format::LoneId> lone;
};

Sectors sectors_on(const FluxDisk& disk, int cylinder, int side) {
  Sectors s;
  if (const auto track = disk.track(cylinder, side)) {
    const auto decode = [&](std::uint64_t seed) {
      devices::WeakBitRng rng(seed);
      auto list = devices::mfm_format::decode_sectors(*track, rng);
      if (list.empty()) {
        list = devices::fm_format::decode_sectors(*track, rng);
      }
      if (auto amiga = devices::amiga_format::decode_sector_locations(*track); amiga.size() > list.size()) {
        list.clear();
        for (auto& found : amiga) {
          list.push_back(std::move(found.sector));
        }
      }
      return list;
    };
    s.list = decode(1);
    devices::WeakBitRng rng(1);
    s.lone = devices::mfm_format::lone_ids(*track, rng);
    const auto again = decode(2);
    for (std::size_t i = 0; i < s.list.size(); ++i) {
      s.weak.push_back(i >= again.size() || again[i].data != s.list[i].data);
    }
  }
  return s;
}

// What `written` lacks of `disk`, one line for each kind of loss.
std::vector<std::string> compare(const FluxDisk& disk, const FluxDisk& written, bool cells_kept) {
  std::map<std::string, std::pair<int, std::string>> kinds; // how many, and where first
  const auto lose = [&](const std::string& what, int c, int s, int r) {
    auto& k = kinds[what];
    if (k.first++ == 0) {
      k.second = std::format("track {} side {}, sector {}", c, s, r);
    }
  };
  bool timing = false;
  int blank = 0;
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int side = 0; side < disk.sides(); ++side) {
      const auto track = disk.track(c, side);
      if (!track) {
        continue;
      }
      timing = timing || track->has_timing();
      const auto from = sectors_on(disk, c, side), to = sectors_on(written, c, side);
      blank += from.list.empty() && to.list.empty() && !cells_kept ? 1 : 0;
      for (const auto& x : from.lone) {
        if (std::ranges::none_of(to.lone, [&](const auto& y) {
              return y.sector.r == x.sector.r && y.sector.n == x.sector.n && y.sector.id_crc_ok == x.sector.id_crc_ok;
            })) {
          lose("sectors with no data after their ID, as some protections want", c, side, x.sector.r);
        }
      }
      for (const auto& x : from.list) {
        const bool is_weak = from.weak[static_cast<std::size_t>(&x - from.list.data())];
        const auto same = std::ranges::find_if(to.list, [&](const auto& y) {
          if (is_weak && to.weak[static_cast<std::size_t>(&y - to.list.data())]) {
            return y.r == x.r && y.n == x.n;
          }
          return y.r == x.r && y.n == x.n && y.has_data == x.has_data && y.data_crc_ok == x.data_crc_ok &&
                 y.deleted == x.deleted && y.id_crc_ok == x.id_crc_ok && y.data == x.data;
        });
        if (same != to.list.end()) {
          continue;
        }
        const auto near = std::ranges::find_if(to.list, [&](const auto& y) { return y.r == x.r && y.n == x.n; });
        if (near == to.list.end()) {
          lose("sectors it has no place for", c, side, x.r);
        } else if (is_weak) {
          lose("sectors that read differently each time, as some protections want", c, side, x.r);
        } else if (!x.data_crc_ok || !x.id_crc_ok || !x.has_data) {
          lose("damaged or protected sectors, which it can't hold as they are", c, side, x.r);
        } else if (x.deleted != near->deleted && x.data == near->data) {
          lose("sectors marked as deleted, whose mark it can't keep", c, side, x.r);
        } else {
          lose("sectors whose contents differ", c, side, x.r);
        }
      }
    }
  }
  std::vector<std::string> out;
  for (const auto& [what, k] : kinds) {
    out.push_back(std::format("{} {} (the first: {})", k.first, what, k.second));
  }
  if (timing) {
    out.push_back("the timing of its bits, which some protections measure");
  }
  if (blank != 0 && !out.empty()) {
    out.push_back(std::format("{} tracks with no sectors on them, which may be blank", blank));
  }
  return out;
}

devices::StImage st_image(const FluxDisk& disk, const FluxLayout& layout, std::string kind) {
  devices::StImage image;
  image.disk = disk;
  image.geometry.cylinders = layout.cylinders;
  image.geometry.heads = layout.sides;
  image.geometry.sectors_per_track = layout.sectors;
  image.geometry.sector_size = layout.sector_size;
  image.geometry.first_sector_id = layout.first_sector;
  image.extension = std::move(kind);
  return image;
}

Conversion convert_flux(const FluxDisk& disk, std::string_view id) {
  using Write = std::function<Bytes(const FluxDisk&)>;
  using Read = std::function<FluxDisk(View)>;
  const auto acorn = [](const char* name) {
    return std::pair<Write, Read>([name](const FluxDisk& d) { return devices::acorn_disc_from_flux(d, name); },
                                  [name](View d) { return devices::load_acorn_disc(name, d); });
  };
  const auto st = [](const char* kind) {
    return std::pair<Write, Read>(
        [kind](const FluxDisk& d) {
          const auto flat = flat_image(d);
          if (flat.source == nullptr || flat.layout.sector_size != 512 || flat.layout.first_sector != 1) {
            throw std::runtime_error("an Atari ST's image holds sectors of 512 bytes, numbered from 1");
          }
          return devices::write_st(st_image(d, flat.layout, kind));
        },
        [](View d) { return devices::load_st(d).disk; });
  };
  const std::map<std::string_view, std::pair<Write, Read>> formats = {
      {"edsk", {devices::edsk_from_flux, devices::flux_from_cpc_dsk}},
      {"hfe", {devices::hfe_from_flux, devices::flux_from_hfe}},
      {"d88", {devices::d88_from_flux, devices::flux_from_d88}},
      {"trd", {devices::trd_from_flux, devices::flux_from_trd}},
      {"mgt",
       {[](const FluxDisk& d) { return devices::mgt_from_flux(d, false); },
        [](View d) { return devices::flux_from_mgt(d, false); }}},
      {"img",
       {[](const FluxDisk& d) { return devices::mgt_from_flux(d, true); },
        [](View d) { return devices::flux_from_mgt(d, true); }}},
      {"opd", {devices::opd_from_flux, devices::flux_from_opd}},
      {"adf",
       {[](const FluxDisk& d) {
          const auto flat = flat_image(d);
          if (flat.source == nullptr || flat.layout.sector_size != 512 || flat.layout.first_sector != 0 ||
              flat.layout.sectors % 11 != 0) {
            throw std::runtime_error("an ADF holds an Amiga's tracks, of eleven sectors");
          }
          return flat.source->bytes(0, static_cast<std::size_t>(flat.source->size()));
        },
        devices::amiga_format::disk_from_adf}},
      {"st", st("st")},
      {"msa", st("msa")},
      {"ssd", acorn("disk.ssd")},
      {"dsd", acorn("disk.dsd")},
      {"vdk", {devices::vdk_from_flux, devices::flux_from_vdk}},
      {"d81", {devices::to_d81, devices::load_d81}},
  };
  const auto it = formats.find(id);
  if (it == formats.end()) {
    throw std::runtime_error("that format is only for Commodore's own disks");
  }
  Conversion result;
  try {
    result.image = it->second.first(disk);
    result.losses = compare(disk, it->second.second(result.image), id == "hfe");
  } catch (const std::exception& e) {
    result.image.clear();
    result.losses = {std::string("all of it: ") + e.what()};
  }
  return result;
}

// ---- Commodore's ----

Conversion convert_commodore(const Medium& medium, View data, std::string_view id) {
  const auto* f = medium.format();
  const auto disk = f->id == "p64" ? devices::load_p64(data) : devices::load_gcr_disk(data);
  Conversion result;
  if (id == "g64" || id == "p64") {
    if (disk.double_sided) {
      result.losses.emplace_back("its second side");
    }
    result.image = id == "g64" ? devices::to_g64(disk) : devices::to_p64(disk);
    return result;
  }
  if (id != "d64" && id != "d71") {
    throw std::runtime_error("a Commodore 1541's disk is recorded in a way of its own, which that format can't hold");
  }
  if (id == "d64" && disk.double_sided) {
    result.losses.emplace_back("its second side");
  }
  if (!devices::sectors_all_read(disk)) {
    result.losses.emplace_back("sectors that can't be read (a protected or damaged disk), which would be zeros");
  }
  result.image = id == "d64" ? devices::to_d64(disk) : devices::to_d71(disk);
  return result;
}

} // namespace

std::span<const Target> targets() { return kTargets; }

std::vector<const Target*> all_targets() {
  std::vector<const Target*> all;
  for (const auto list : {targets(), tape_targets(), hard_disk_targets(), cd_targets(), card_targets(),
                          std::span<const Target>(kVmuTargets), std::span<const Target>(kMegaCdTargets),
                          std::span<const Target>(kSaturnTargets)}) {
    for (const auto& t : list) {
      all.push_back(&t);
    }
  }
  return all;
}

std::vector<const Target*> targets_for(const Medium& medium) {
  std::vector<const Target*> out;
  const auto* f = medium.format();
  if (f != nullptr && is_vmu(*f) && medium.data != nullptr) {
    const auto own = devices::vmu_file(*medium.data, medium.data->size());
    const bool whole = f->id == "vmuflash";
    for (const auto& t : kVmuTargets) {
      const bool same = (t.id == "vmu" && own == devices::VmuFile::Flash) ||
                        (t.id == "dcm" && own == devices::VmuFile::TurnedFlash) || t.id == f->id ||
                        (t.id == "vmsfile" && f->extensions == "vms");
      if (!same && (!whole || t.id == "vmu" || t.id == "dcm")) {
        out.push_back(&t);
      }
    }
    return out;
  }
  if (f != nullptr && f->id == "megacdbackup") {
    for (const auto& t : kMegaCdTargets) {
      if (medium.size != (t.id == "mcdown" ? devices::kMegaCdMemory : devices::kMegaCdCartridge)) {
        out.push_back(&t);
      }
    }
    return out;
  }
  if (f != nullptr && (f->id == "satbackup" || f->id == "satsave")) {
    for (const auto& t : kSaturnTargets) {
      out.push_back(&t);
    }
    return out;
  }
  if (f != nullptr && is_psx(*f) && medium.data != nullptr) {
    const auto own = devices::psx_card_file(*medium.data, medium.data->size());
    for (const auto& t : kCardTargets) {
      if (psx_kind(t) != own && (devices::is_whole_card(psx_kind(t)) || !devices::is_whole_card(own))) {
        out.push_back(&t);
      }
    }
    return out;
  }
  if (f != nullptr && f->kind == Kind::Tape && medium.data != nullptr) {
    return tape_targets_for(f->id);
  }
  if (f != nullptr && (f->kind == Kind::HardDisk || f->kind == Kind::Cd) && medium.sectors != nullptr) {
    for (const auto& t : f->kind == Kind::Cd ? cd_targets() : hard_disk_targets()) {
      if (t.id != f->id) {
        out.push_back(&t);
      }
    }
  }
  if (f != nullptr && f->kind == Kind::Disk && medium.data != nullptr) {
    for (const auto& t : kTargets) {
      if (is_commodore(t.id) == is_commodore(f->id)) {
        out.push_back(&t);
      }
    }
  }
  return out;
}

const Target* find_target(std::string_view name) {
  if (name == "cdt") {
    name = "tzx"; // the CPC's name for it
  }
  for (const auto by : {&Target::id, &Target::extension}) {
    for (const auto list : {targets(), tape_targets(), hard_disk_targets(), cd_targets(), card_targets(),
                            std::span<const Target>(kVmuTargets), std::span<const Target>(kMegaCdTargets),
                            std::span<const Target>(kSaturnTargets)}) {
      if (const auto it = std::ranges::find(list, name, by); it != list.end()) {
        return &*it;
      }
    }
  }
  return nullptr;
}

std::string Conversion::sheet(std::string_view file) const {
  return std::format("FILE \"{}\" BINARY\r\n{}", file, cue_tracks);
}

std::vector<OutputFile> output_files(Conversion conversion, const std::filesystem::path& path) {
  std::vector<OutputFile> out;
  if (conversion.cue_tracks.empty()) {
    out.push_back({path, std::move(conversion.image), std::move(conversion.write)});
    return out;
  }
  auto bin = path;
  bin.replace_extension(".bin");
  const auto name = bin.filename().u8string();
  const auto sheet = conversion.sheet(std::string(name.begin(), name.end()));
  out.push_back({std::move(bin), std::move(conversion.image), {}});
  out.push_back({path, {sheet.begin(), sheet.end()}, {}});
  return out;
}

Conversion convert(const Medium& medium, const Target& target) {
  const auto* f = medium.format();
  if (f == nullptr) {
    throw std::runtime_error("Vitrine doesn't know this kind of file");
  }
  if (is_vmu(*f) && medium.data != nullptr) {
    return convert_vmu(*medium.data, medium.name, target);
  }
  if (f->id == "megacdbackup" && medium.data != nullptr) {
    if (std::ranges::find(kMegaCdTargets, target.id, &Target::id) == kMegaCdTargets.end()) {
      throw std::runtime_error("backup RAM can't be written as " + std::string(target.name));
    }
    Conversion out;
    out.image = devices::mega_cd_backup_of(*medium.data,
                                           target.id == "mcdown" ? devices::kMegaCdMemory : devices::kMegaCdCartridge);
    return out;
  }
  if ((f->id == "satbackup" || f->id == "satsave") && medium.data != nullptr) {
    return convert_saturn(*medium.data, target);
  }
  if (is_psx(*f)) {
    if (medium.data == nullptr) {
      throw std::runtime_error("it is too large to be a memory card");
    }
    return convert_psx(*medium.data, medium.name, target);
  }
  if (f->kind == Kind::Tape) {
    if (medium.data == nullptr) {
      throw std::runtime_error("it is too long a recording to convert");
    }
    return convert_tape(f->id, *medium.data, target.id);
  }
  if (f->kind == Kind::HardDisk) {
    return convert_hard_disk(medium, target.id);
  }
  if (f->kind == Kind::Cd) {
    return convert_cd(medium, target.id);
  }
  if (f->kind != Kind::Disk) {
    throw std::runtime_error("this kind can't be converted yet");
  }
  if (medium.data == nullptr) {
    throw std::runtime_error("it is too large to be a floppy disk");
  }
  if (is_commodore(f->id)) {
    return convert_commodore(medium, *medium.data, target.id);
  }
  return convert_flux(flux_of(medium, *medium.data), target.id);
}

} // namespace vitrine::media
