// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/registry/formats.h"

#include "common/sha1.h"
#include "devices/cpu/upd777/upd777.h"
#include "devices/sound/music/sid/sid_file.h"
#include "devices/sound/music/tracker/etracker.h"
#include "devices/storage/archive/lha/lha.h"
#include "devices/storage/cartridge/atari_car/atari_car.h"
#include "devices/storage/cartridge/cbm_crt/cbm_crt.h"
#include "devices/storage/cartridge/cpc/cpc_cartridge.h"
#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"
#include "devices/storage/cartridge/game_boy_advance/gba_cartridge.h"
#include "devices/storage/cartridge/n64/n64_header.h"
#include "devices/storage/cartridge/loopy/loopy_cartridge.h"
#include "devices/storage/cartridge/mangajuku/mangajuku_cartridge.h"
#include "devices/storage/cartridge/super_acan/super_acan_cartridge.h"
#include "devices/storage/cartridge/ti99_rpk/rpk.h"
#include "devices/storage/cartridge/timex_dck/dck.h"
#include "devices/storage/drives/hp_amigo/hp150_disk.h"
#include "devices/storage/floppy/formats/anadisk/anadisk.h"
#include "devices/storage/floppy/formats/apridisk/apridisk.h"
#include "devices/storage/floppy/formats/ccvf/ccvf.h"
#include "devices/storage/floppy/formats/cgd/cgd.h"
#include "devices/storage/floppy/formats/copyqm/copyqm.h"
#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "devices/storage/floppy/formats/fd5_dos/fd5_dos.h"
#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/dti/dti.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"
#include "devices/storage/floppy/formats/h8d/h8d.h"
#include "devices/storage/floppy/formats/imsai_dsk/imsai_dsk.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
#include "devices/storage/floppy/formats/larken/larken.h"
#include "devices/storage/floppy/formats/laser_nic/laser_nic.h"
#include "devices/storage/floppy/formats/luxor/abc_disk.h"
#include "devices/storage/floppy/formats/m20/m20_disks.h"
#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"
#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/formats/thomson/sap.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "devices/storage/floppy/formats/victor9000/victor_disk.h"
#include "devices/storage/floppy/formats/vtech/vtech_disk.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/hard_disk/profile/profile_image.h"
#include "devices/storage/harddisk/chd/chd_disk.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"
#include "devices/storage/program/amsdos/amsdos.h"
#include "devices/storage/program/apple1/apple1_program.h"
#include "devices/storage/program/atari_dos/atari_program.h"
#include "devices/storage/program/atom_atm/atm.h"
#include "devices/storage/program/comx/comx_program.h"
#include "devices/storage/program/headersave/headersave.h"
#include "devices/storage/program/intel_hex/intel_hex.h"
#include "devices/storage/program/mtx_run/mtx_run.h"
#include "devices/storage/program/ordos/ordos.h"
#include "devices/storage/program/solos_ent/solos_ent.h"
#include "devices/storage/program/sprinter_exe/sprinter_exe.h"
#include "devices/storage/program/super80_ql/super80_ql.h"
#include "devices/storage/program/trs80_cmd/trs80_cmd.h"
#include "devices/storage/program/vz/vz.h"
#include "devices/storage/snapshot/ace/ace_snapshot.h"
#include "devices/storage/snapshot/cpc/cpc_snapshot.h"
#include "devices/storage/snapshot/galaksija/galaksija_snapshot.h"
#include "devices/storage/snapshot/microtan/microtan_snapshot.h"
#include "devices/storage/snapshot/nascom/nas.h"
#include "devices/storage/snapshot/nex/nex.h"
#include "devices/storage/snapshot/sorcerer/sorcerer_snapshot.h"
#include "devices/storage/snapshot/spg/spg.h"
#include "devices/storage/snapshot/zx_spectrum/rzx.h"
#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"
#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"
#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"
#include "devices/storage/tape/formats/h8t/h8t.h"
#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"
#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"
#include "devices/storage/tape/formats/kim_tape/kim_tape.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"
#include "devices/storage/tape/formats/newbrain_tape/newbrain_tape.h"
#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"
#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/oric_tap/oric_tap.h"
#include "devices/storage/tape/formats/phc_tape/phc_tape.h"
#include "devices/storage/tape/formats/s1_tape/s1_tape.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/formats/wavpack/wavpack_format.h"
#include "devices/storage/tape/formats/x07_tape/x07_tape.h"
#include "common/flac.h"
#include "media/contents/roms.h"
#include "media/filesystems/filing_system.h"
#include "media/filesystems/tape/tape_list.h"

#include <algorithm>
#include <array>
#include <bit>
#include <exception>
#include <stdexcept>
#include <string_view>

namespace vitrine::media {
namespace {

using Data = std::span<const std::uint8_t>;

constexpr int kNo = -1;
constexpr int kSize = static_cast<int>(Certainty::Size);
constexpr int kContents = static_cast<int>(Certainty::Contents);
constexpr int kSignature = static_cast<int>(Certainty::Signature);

template <bool (*Is)(Data), int Sure = kSignature> int probe(Data d, std::uint64_t /*size*/) {
  return Is(d) ? Sure : kNo;
}
// For the headerless ones, whose test is of the whole file's size.
template <bool (*Is)(Data), int Sure = kSize> int whole(Data d, std::uint64_t size) {
  return d.size() == size && Is(d) ? Sure : kNo;
}
template <std::uint64_t... Sizes> int sized(Data /*d*/, std::uint64_t size) {
  return ((size == Sizes) || ...) ? kSize : kNo;
}
std::uint32_t be32(Data d, std::size_t at) {
  return std::uint32_t{d[at]} << 24 | std::uint32_t{d[at + 1]} << 16 | std::uint32_t{d[at + 2]} << 8 | d[at + 3];
}

bool starts(Data d, std::string_view text, std::size_t at = 0) {
  return d.size() >= at + text.size() && std::equal(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                                                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}
// By its size, or by the name in its root folder: images are often without the blank end of the disk.
int adfs_disk(Data d, std::uint64_t size) {
  constexpr std::uint64_t kMost = 1'700'000;
  constexpr std::size_t kOldRoot = 0x201, kFormatD = 0x401, kFormatE = 0x801;
  const auto root = [&](std::size_t at) { return starts(d, "Hugo", at) || starts(d, "Nick", at); };
  if (size < kMost && (root(kOldRoot) || root(kFormatD) || root(kFormatE))) {
    return kSignature;
  }
  return sized<163840, 327680, 655360, 819200, 1638400>(d, size);
}
// The machines whose .cpm files are images of sectors. The table of CP/M disks may have others' formats too.
constexpr std::string_view kCpmDiskMachines =
    "osborne kaypro qx10 zorba bondwell attache v1050 rc702 rc703 rc702maxi idpartner ampro p2000c";
bool cpm_sectors(Data d) {
  const auto* format = devices::identify_cpm_sectors(d); // of all, or another machine's disk could pass for one of these
  return format != nullptr && (kCpmDiskMachines.find(format->machines) != std::string_view::npos ||
                               format->machines == "bondwell2"); // the laptop, a model of the Bondwells' core
}
bool profi_sectors(Data d) {
  const auto* format = devices::identify_cpm_sectors(d, "profi");
  return format != nullptr && d.size() == format->image_bytes();
}
bool extended_dsk(Data d) { return starts(d, "EXTENDED"); }
bool plain_dsk(Data d) { return devices::is_cpc_dsk(d) && !extended_dsk(d); }

// EightyOne's files for the ZX81: XML, by its first element.
bool begins_with(Data d, std::string_view element) {
  constexpr std::size_t kNear = 256;
  return std::string_view(reinterpret_cast<const char*>(d.data()), std::min(d.size(), kNear)).find(element) !=
         std::string_view::npos;
}
bool zx81_colours(Data d) { return begins_with(d, "<colourisation>"); }
bool zx81_characters(Data d) { return begins_with(d, "<definition>"); }

// Mostly lines of an address and its bytes: other text can have a line that looks like one.
bool nascom_text(Data d) {
  if (d.size() > 1u << 20) {
    return false;
  }
  const auto lines = devices::read_nas(d);
  std::size_t bytes = 0;
  for (const auto& line : lines ? *lines : std::vector<devices::NasLine>()) {
    bytes += line.bytes.size();
  }
  return bytes >= 16 && bytes * 8 > d.size();
}
// What an Apple 1's monitor is typed: mostly bytes, with an address now and then.
bool apple1_text(Data d) {
  constexpr std::size_t kLeastBytes = 8;
  constexpr std::size_t kMostCharacters = 8; // a byte's share of the text
  if (d.size() > 1u << 20 || devices::is_apple1_snapshot(d)) {
    return false;
  }
  const auto first = std::find_if(d.begin(), d.end(), [](std::uint8_t c) { return c > ' '; });
  if (first != d.end() && *first == ':') {
    return false; // Intel's hexadecimal, which any machine's program may be in: only its name can say whose
  }
  try {
    std::size_t bytes = 0;
    for (const auto& block : devices::read_apple1_program(d).blocks) {
      bytes += block.data.size();
    }
    return bytes >= kLeastBytes && bytes * kMostCharacters > d.size();
  } catch (const std::exception&) {
    return false;
  }
}
// The Zillion emulator's hexadecimal: what isn't between braces is remarks. Or Intel's.
bool microtan_text(Data d) {
  if (d.size() > 1u << 20 || std::ranges::any_of(d, [](std::uint8_t b) { return b == 0; })) {
    return false;
  }
  const auto dump = devices::read_microtan_hex(d);
  return std::ranges::count_if(dump, [](std::uint8_t b) { return b != 0; }) >= 16;
}
bool intel_hex(Data d) { return devices::read_intel_hex(d).has_value(); }
bool crt(Data d) { return devices::is_crt(d); }
bool dck(Data d) {
  try {
    const auto chunks = devices::read_dck(d);
    std::size_t bytes = 0;
    int last = -1, banks = 0;
    for (const auto& c : chunks) {
      if (c.bank != 0 && c.bank != 254 && c.bank != 255) {
        return false;
      }
      bytes += c.data.size();
      banks += c.bank != last ? 1 : 0;
      last = c.bank;
    }
    return banks != 0 && bytes + static_cast<std::size_t>(banks) * 9 == d.size();
  } catch (const std::runtime_error&) {
    return false;
  }
}
bool printable(Data d) {
  return std::ranges::all_of(d, [](std::uint8_t b) { return b >= 0x20 && b < 0x7F; });
}
bool atari_program(Data d) {
  if (!devices::is_atari_program(d) || (d[2] == 0xFF && d[3] == 0xFF)) {
    return false;
  }
  const auto p = devices::read_atari_program(d);
  return !p.segments.empty() && !(p.cut_short && p.segments.size() == 1);
}
bool atm(Data d) {
  const auto p = devices::read_atm(d);
  const auto name = d.first(std::min<std::size_t>(d.size(), 16));
  return p && !p->data.empty() && 0x16 + p->data.size() == d.size() && name[0] > 0x20 &&
         printable(name.first(static_cast<std::size_t>(std::ranges::find(name, std::uint8_t{0}) - name.begin())));
}
bool mtx_run(Data d) {
  try {
    const auto p = devices::read_mtx_run(d);
    return !p.data.empty() && d.size() - 4 - p.data.size() < 2048; // some were padded to a disk's block
  } catch (const std::runtime_error&) {
    return false;
  }
}
bool ordos(Data d) {
  try {
    return devices::read_ordos_program(d).data.size() >= 16 && (starts(d, "Orion-128 file\r\n") || (d[0] > 0x20 && printable(d.first(8))));
  } catch (const std::runtime_error&) {
    return false;
  }
}
template <const devices::ComxFormat& Format> bool comx_program(Data d) { return devices::is_comx_program(d, Format); }
int super80(Data d, std::uint64_t size) {
  try {
    if (d.size() != size || devices::read_super80_quickload(d).memory.empty()) {
      return kNo;
    }
  } catch (const std::runtime_error&) {
    return kNo;
  }
  // a name to be read, and the start address that every one of them leaves at 0
  constexpr std::ptrdiff_t kName = 7;
  const auto end = std::find(d.begin() + kName, d.end(), std::uint8_t{0x1A});
  const bool named = std::all_of(d.begin() + kName, end, [](auto b) { return b >= 0x20 && b < 0x7F; });
  const bool from_zero = d.end() - end > 4 && std::all_of(end + 1, end + 5, [](auto b) { return b == 0; });
  return named && from_zero ? kContents : kSize;
}
// A DMK's tracks each begin with a list of where their sectors' headings are.
int dmk_sure(Data d, std::uint64_t /*size*/) {
  if (!devices::is_dmk(d)) {
    return kNo;
  }
  constexpr std::size_t kHeader = 16, kPointers = 64;
  const std::size_t track_size = d[2] | std::size_t{d[3]} << 8, most = d[1] * std::size_t{2};
  bool any = false;
  for (std::size_t track = 0; track < most && kHeader + (track + 1) * track_size <= d.size(); ++track) {
    const auto t = d.subspan(kHeader + track * track_size, track_size);
    for (std::size_t i = 0; i < kPointers; ++i) {
      const std::size_t at = (t[2 * i] | std::size_t{t[2 * i + 1]} << 8) & 0x3FFF;
      if (at == 0) {
        break;
      }
      if (at < 2 * kPointers || at >= track_size) {
        return kSize;
      }
      any |= t[at] == 0xFE;
    }
  }
  return any ? kContents : kSize; // one that was never formatted says nothing
}
// Tests that a file of another machine passes now and then. They are only certain when more agrees; without that, such a
// file is likely to be one under the format's own name, and hardly under another.
bool text_or_zeros(Data d, std::uint8_t least = 0x20) {
  return !d.empty() && std::ranges::all_of(d, [&](auto b) { return b == 0 || (b >= least && b != 0x7F); });
}
int kc_sure(Data d) {
  const bool basic = d[0] >= 0xD3 && d[0] <= 0xD5 && d[1] == d[0] && d[2] == d[0];
  return basic || (d[0] > 0x20 && text_or_zeros(d.first(11))) ? kContents : kSize;
}
int k7_sure(Data d) { // the ROM's leader comes before the first block
  for (std::size_t at = 3; at + 3 < std::min<std::size_t>(d.size(), 4096); ++at) {
    const bool mo = d[at] == 0x3C && d[at + 1] == 0x5A && d[at + 2] == 0 && d[at - 1] == 0x01;
    const bool to = d[at] == 0x01 && d[at + 1] == 0x3C && d[at + 2] == 0 && d[at - 1] == 0xFF;
    if ((mo || to) && d[at - 2] == d[at - 1] && d[at - 3] == d[at - 1]) {
      return kContents;
    }
  }
  return kSize;
}
int mzf_sure(Data d) {
  std::size_t at = 0;
  while (at + 128 <= d.size()) {
    const auto name = d.subspan(at + 1, 17);
    const auto text = name.first(static_cast<std::size_t>(std::ranges::find(name, 0x0D) - name.begin()));
    if (text.empty() || text[0] < 0x20 || !text_or_zeros(text)) {
      return kSize;
    }
    at += 128 + std::size_t{d[at + 18]} + std::size_t{d[at + 19]} * 256;
  }
  return at <= d.size() ? kContents : kSize;
}
int ptp_sure(Data d) {
  std::size_t at = 0;
  while (at + 6 < d.size() && d[at] == 0xFF) {
    at += std::max<std::size_t>(d[at + 1] | d[at + 2] << 8, 1);
  }
  return at <= d.size() + 16 ? kContents : kSize;
}
int headersave(Data d, std::uint64_t size) { // some have three full stops for its marks
  if (d.size() != size || d.size() <= 32) {
    return kNo;
  }
  const auto from = d[0] | d[1] << 8, to = d[2] | d[3] << 8;
  const bool stops = d[13] == '.' && d[14] == '.' && d[15] == '.' && d[12] >= 'A' && d[12] <= 'Z' && to >= from;
  return devices::is_headersave(d) || (stops && text_or_zeros(d.subspan(16, 16))) ? kContents : kNo;
}
int p2000_sure(Data d) { return text_or_zeros(d.subspan(0x36, 8)) && text_or_zeros(d.subspan(0x47, 8)) ? kContents : kSize; }
int d80(Data d, std::uint64_t size) { // MDOS's own disks have at least 40 tracks of 9 sectors
  return !devices::is_d80_image(d) ? kNo : size >= 184320 ? kContents : kSize;
}
int cpc_rom(Data d, std::uint64_t size) { // its table of names is followed by a jump for each
  return d.size() != size || !devices::is_cpc_rom(d) ? kNo : d[6] == 0xC3 && d[8] >= 0xC0 ? kContents : kSize;
}

// Its records are so loose that other machines' files pass for them: most of it must load, and nothing in it be unknown.
int trs80_cmd(Data d, std::uint64_t size) {
  const auto program = d.size() == size ? devices::read_trs80_cmd(d) : std::nullopt;
  if (!program) {
    return kNo;
  }
  if (program->odd_records) {
    return kNo; // no program has them; other files, whose bytes happen to add up, nearly always
  }
  // it starts in what it loads, or its blocks follow one another
  std::size_t loaded = 0, following = 0, next = 0;
  bool starts_inside = false;
  for (const auto& block : program->blocks) {
    following += loaded != 0 && block.address == next ? 1 : 0;
    loaded += block.data.size();
    next = block.address + block.data.size();
    starts_inside |= program->start && *program->start >= block.address && *program->start < next;
  }
  const bool whole = starts_inside || (following >= 2 && following * 2 >= program->blocks.size());
  return whole && loaded * 2 + 64 >= size ? kContents : kSize; // 64: a small one's name and such
}
// ".0200/A9": an address and a byte, as they are typed to the monitor
bool osi_text(Data d) {
  const auto hex = [](std::uint8_t b) { return (b >= '0' && b <= '9') || (b >= 'A' && b <= 'F'); };
  std::size_t at = 0;
  while (at < d.size() && at < 256 && (d[at] <= 0x20)) {
    ++at;
  }
  return at + 8 <= d.size() && d[at] == '.' && std::ranges::all_of(d.subspan(at + 1, 4), hex) && d[at + 5] == '/' &&
         hex(d[at + 6]) && hex(d[at + 7]);
}
bool ace_snapshot(Data d) { return d.size() < 0x8000 && devices::is_ace_snapshot(d); }

// A Supervision cartridge is a plain binary of a power-of-two size with its three vectors in it: nothing in the
// bytes marks it, so a table of the SHA-1s in MAME's software list (CC0-1.0) is what tells it from a disk image or
// another file that happens to hold three vectors.
constexpr std::array<std::string_view, 72> kSvisionCartridges = {
    "00724d0275bd4ef77514468d6d04669c93125e32", "0812c859a54161f19e7160fec3c0f56ba0b33db6",
    "08dc1bd109986d8745cfa6f1eb3c9731d736255f", "13061b97c7b6d74990b766670f59dbf1e7598120",
    "1cc36699d11dc1ef1a7731ea5f093a23489dd2df", "1d45a437dfb8b5833ea56a42a8ed6be5e70686aa",
    "1fa3236ad83984d922893c294ed0d9e432201fb0", "212f577b0d1df539aadfecdec4e85404e4d57201",
    "226e8f14498be513b73f97b5e618a524209c4595", "23efa16603c540e60dc85c7442188a8b76383098",
    "2b794e22f7d595902c515b3fd617980655a9d994", "2d58bb254bb79f47d64f1505336bf736c7b5a4d8",
    "3412cb0d657c6c79eef71d29c6af06ac3082cb2f", "386f555fcedaaf9fc4d81ddf59ec0320f42af988",
    "3e5de3350e3bcf75e057b970d7e1c56634699bb1", "453385ec16a50add9b3b8591e954220b679f0439",
    "4b863616bb9b821adf397f20e0ea043a3daa026a", "4fd487ce62c8b7a6f3d4000fcd72f2a269d32fc2",
    "517154e5340bf221392a99640733b0798c7490ee", "51f7140e53172894c3281cd2425411393d77e0c2",
    "548938179d25ea3a8de45662b3920d8aa5e9ac55", "548dd9165edd4bc1d1f2c2b5dc519574b7f43f3b",
    "578cdce33420facf19d2b7227b41693adde5b60e", "639c69afa4a68236dfea263b51e9c032c1aa71be",
    "690036b386ee57c15e23a64015513a36861bd145", "6c59bc0d14a05b404292de8aba3a7da12d72f355",
    "70f7589fdf40c851cc34c0a5f644216f3765eb8c", "721350e7c7761b9be13d2a236ebfc72e51755851",
    "7739826471d4ac2a69d34bdbd154bb6d748e90cc", "79114c470688f972bb79f9a02d28c9450476e4c1",
    "794ce6fb7084274c680b277a41f269840402e61b", "79873ed0ab3a1472fed3e01b5e35a6735728d91c",
    "7d9672fd2500f2d645d0ca28417fbf9e9bac3045", "8a97572caa6cd91950bd333bcab5c61d60cf28d2",
    "8b0550dde96661b9b7317a1d247174ecca813698", "8fab2b0d3e4485e156c78159b92fd70aabc02994",
    "9520221d8cfd3bdfb0fb6b7fb9fed66ba027a756", "9c6282caa6b06c63f53910fdb11b7d0f83d29310",
    "9eef723f67a91fabf3ddda6411204883c50f8574", "9f80a72d967d2a35168250ca3da3941164164bfc",
    "9fa06b4d171d9ade2f9e4a639e80feba15c963f9", "a2fa39c871956a27dc3afa74fe368e93ef8ee99a",
    "a5a421bfaad2837a7cee9522a59411c96dcc0827", "a5c8beecff5444183dfed9e46dd67150c12c8bfd",
    "a6b93e0bbb0d037a0fe4b0d8056b6808aea7ae6c", "af1232c2e781ac2ae12163dc200815a8579c269d",
    "afa267bcced763cb51599cd5605062530ede1af3", "b422814b073544b66f2ad86c76bae6403f7a4530",
    "b7aec7d24175bdea1cfccc1359b5ab353e023d44", "baf24b026023f44968fd1352637f1c01cbb89f3e",
    "bca1c05ebac50a1acd4a8d3b440a29867edc9826", "c292dd656860c9048935f52b8a90bba2d6f7fb99",
    "c384062ce1284a4c80e8fbb1ad0e8fa924c6881b", "c4d61fcab3e8eb2aedb48b41bac24bf7197a7e21",
    "d8a78bb3cb492a90464f7a16bb2486566f7d4baa", "d8f095ec94a18f4e006b4fc9480eabe98852a8fe",
    "d9836dfe4f113dca030b0472deb7a8d8bb9065dc", "da02d8e119fbd38048f16c78ce9714abf93bbfd6",
    "da884d97fbe7e7aca40dc1b5b0db6d7ff69377e3", "e20ae19d0555dc8d34da8f16d2d7bcce8c9856da",
    "eb69fa9df9186a3bf3fd4f8afebdd7a6d022ab38", "ee68c188c41cf8f12f74458d6dd614afc7b8edbb",
    "ef87ef536bd82c1a9b707ffcb173beef74953cd5", "efc3a8065d6eefd0f461c0c86ef66197d761f569",
    "f0b5d83cff1c45c7798da65dd01c3ee0b66e78ac", "f23f53f7486857db36a959a0ecc71b6b688c7af1",
    "f2b7902b8c522f63858c99caa81d63f4cdcb60cb", "f47972ea376dce72265d57763b17d35bb50f842d",
    "f5476f1c663d34c3dda2bc6e9631e6f2dc661e1d", "f7311ccca24811aa3595114d50e5c1ac5772b4c9",
    "fb6af626a6496907d02a26b9bb5132f4be88bda9", "fc64336d963b88fc29dd2ea1b987f98a99e725e9",
};
int svision_cartridge(Data d, std::uint64_t size) {
  constexpr std::uint64_t kSmallest = 0x4000, kLargest = 0x80000;
  if (size < kSmallest || size > kLargest || (size & (size - 1)) != 0 || d.size() < size) {
    return kNo;
  }
  const auto hash = sha1_hex(std::as_bytes(d.first(static_cast<std::size_t>(size))));
  return std::ranges::find(kSvisionCartridges, hash) != kSvisionCartridges.end() ? kContents : kNo;
}

// A Gamate card: its header carries Bit Corporation's copyright line at offset 5.
bool is_gamate_rom(Data d) { return starts(d, "COPYRIGHT BIT CORPORATION", 5); }

constexpr std::string_view kHeader = "its header says so";
constexpr std::string_view kBySize = "its size fits";
constexpr std::string_view kRomMark = "it has the machine's mark for a ROM";

// In no order of merit: identify() sorts what answers.
const auto kFormats = std::to_array<Format>({
    // ---- floppies with a mark of their own
    Format{"edsk", "Extended DSK", Kind::Disk, "dsk edsk", "", probe<extended_dsk>, kHeader},
    Format{"dsk", "DSK (CPCEMU)", Kind::Disk, "dsk", "", probe<plain_dsk>, kHeader},
    Format{"hfe", "HFE (HxC)", Kind::Disk, "hfe", "", [](Data d, std::uint64_t) {
             return devices::is_hfe(d) || devices::is_hfe_v3(d) ? kSignature : kNo; }, kHeader},
    Format{"hxcmfm", "MFM (HxC)", Kind::Disk, "mfm", "", probe<devices::is_hxc_mfm>, kHeader},
    Format{"scp", "SuperCard Pro flux", Kind::Disk, "scp", "", probe<devices::is_scp>, kHeader},
    Format{"mfi", "MAME's floppy image", Kind::Disk, "mfi", "", probe<devices::is_mfi>, kHeader},
    Format{"ipf", "IPF (SPS)", Kind::Disk, "ipf", "", probe<devices::is_ipf>, kHeader},
    Format{"ctraw", "CT Raw (SPS)", Kind::Disk, "raw ctr", "", probe<devices::is_ct_raw>, kHeader},
    Format{"udi", "UDI", Kind::Disk, "udi", "", probe<devices::is_udi>, kHeader},
    Format{"fdi", "FDI", Kind::Disk, "fdi", "", probe<devices::is_fdi>, kHeader},
    Format{"pcmflp", "FLP (RM Nimbus)", Kind::Disk, "flp", "nimbus", [](Data d, std::uint64_t size) {
             return devices::is_pcm_flp(d, size) ? kSignature : kNo; }, "its header and its length agree"},
    Format{"td0", "Teledisk", Kind::Disk, "td0", "", probe<devices::is_td0>, kHeader},
    Format{"copyqm", "CopyQM", Kind::Disk, "cqm cqi cp2", "", probe<devices::is_copyqm>, kHeader},
    Format{"anadisk", "AnaDisk dump", Kind::Disk, "dmp dump", "", whole<devices::is_anadisk, kContents>,
           "its sectors fill it"},
    Format{"d88", "D88", Kind::Disk, "d88 88d d77 d8u d98 98d 1dd", "", [](Data d, std::uint64_t) {
             return devices::is_d88(d) || !devices::joined_d88(d).empty() ? kContents : kNo; },
           "its header and its table of tracks agree"},
    Format{"pc98fdi", "FDI (Anex86)", Kind::Disk, "fdi", "pc98", [](Data d, std::uint64_t size) {
             return devices::is_pc98_fdi(d, size) ? kSignature : kNo; }, "its header and its length agree"},
    Format{"apridisk", "Apridisk (ACT Apricot)", Kind::Disk, "dsk", "apricot", probe<devices::is_apridisk>, kHeader},
    Format{"victor9000", "Victor 9000 sectors", Kind::Disk, "img", "victor9000",
           [](Data d, std::uint64_t) { return devices::VictorDisk::is_image(d) ? kContents : kNo; },
           "its label and its length agree"},
    Format{"nfd", "NFD (T98-Next)", Kind::Disk, "nfd", "pc98", probe<devices::is_nfd>, kHeader},
    Format{"scl", "SCL (TR-DOS files)", Kind::Disk, "scl", "zxspectrum sprinter", probe<devices::is_scl>, kHeader},
    Format{"g64", "G64", Kind::Disk, "g64", "c64 c128 c65 mega65 vic20 c16", probe<devices::is_g64>, kHeader},
    Format{"g71", "G71", Kind::Disk, "g71", "c128", probe<devices::is_g71>, kHeader},
    Format{"p64", "P64 flux", Kind::Disk, "p64", "c64 c128", [](Data d, std::uint64_t) {
             return devices::is_p64(d) ? kSignature : kNo; }, kHeader},
    Format{"vdk", "VDK", Kind::Disk, "vdk", "dragon coco", probe<devices::is_vdk>, kHeader},
    Format{"oric", "Oric disk", Kind::Disk, "dsk", "oric", probe<devices::is_oric_disk>, kHeader},
    Format{"stx", "Pasti STX", Kind::Disk, "stx", "atarist atari030 falcon030", [](Data d, std::uint64_t) {
             return starts(d, std::string_view("RSY\0", 4)) ? kSignature : kNo; }, kHeader},
    Format{"msa", "MSA", Kind::Disk, "msa", "atarist atari030 falcon030", [](Data d, std::uint64_t size) {
             return d.size() > 10 && d[0] == 0x0E && d[1] == 0x0F && d[2] == 0 && d[5] <= 1 && size < 2'000'000
                        ? kSignature : kNo; }, kHeader},
    Format{"adz", "ADZ (a compressed ADF)", Kind::Disk, "adz", "amiga", nullptr, ""},
    Format{"dms", "DMS", Kind::Disk, "dms", "amiga", [](Data d, std::uint64_t) {
             return starts(d, "DMS!") ? kSignature : kNo; }, kHeader},
    Format{"atr", "ATR", Kind::Disk, "atr", "atari800", [](Data d, std::uint64_t) {
             return d.size() > 16 && d[0] == 0x96 && d[1] == 0x02 ? kSignature : kNo; }, kHeader},
    Format{"atx", "ATX", Kind::Disk, "atx", "atari800", [](Data d, std::uint64_t) {
             return starts(d, "AT8X") ? kSignature : kNo; }, kHeader},
    Format{"imd", "ImageDisk", Kind::Disk, "imd", "", [](Data d, std::uint64_t) {
             return starts(d, "IMD ") ? kSignature : kNo; }, kHeader},
    Format{"woz", "WOZ", Kind::Disk, "woz", "apple2 apple2gs apple3", [](Data d, std::uint64_t) {
             return starts(d, "WOZ1") || starts(d, "WOZ2") ? kSignature : kNo; }, kHeader},
    Format{"sad", "SAD", Kind::Disk, "sad", "samcoupe", probe<devices::is_sad>, kHeader},
    Format{"sdf", "SDF (SAM Coupé)", Kind::Disk, "sdf", "samcoupe", whole<devices::is_sdf_size>, kBySize},
    Format{"sbt", "SBT (SAM Coupé boot file)", Kind::Disk, "sbt", "samcoupe", nullptr, ""},
    Format{"dmk", "DMK", Kind::Disk, "dmk dsk", "trs80 trs80m2 dragonbeta z80ne", dmk_sure, "its header fits its size"},
    Format{"jv3", "JV3", Kind::Disk, "jv3 dsk", "trs80", [](Data d, std::uint64_t) {
             return d.size() > 8704 && devices::is_jv3(d) ? kSize : kNo; }, "it starts with a table of sectors"},
    Format{"jv1", "JV1", Kind::Disk, "jv1", "trs80", sized<89600, 102400, 204800>, kBySize},
    Format{"apd", "APD (Archimedes)", Kind::Disk, "apd", "archimedes riscpc", [](Data d, std::uint64_t) {
             return starts(d, "APDX0001") ? kSignature : kNo; }, kHeader},
    Format{"jfd", "JFD (Archimedes)", Kind::Disk, "jfd", "archimedes riscpc", [](Data d, std::uint64_t) {
             return starts(d, "JFDI") ? kSignature : kNo; }, kHeader},
    Format{"c64nib", "NIB (Commodore)", Kind::Disk, "nib", "c64", probe<devices::is_nib>, kHeader},
    Format{"nbz", "NBZ (Commodore)", Kind::Disk, "nbz", "c64", probe<devices::is_nbz>, kHeader},
    Format{"dim", "DIM (DIFC.X)", Kind::Disk, "dim", "x68000", probe<devices::is_dim>, kHeader},
    Format{"nib", "NIB (Apple II)", Kind::Disk, "nib", "apple2 apple3", sized<232960>, kBySize},
    Format{"dcm", "DCM (a compressed ATR)", Kind::Disk, "dcm", "atari800", [](Data d, std::uint64_t) {
             return d.size() > 5 && (d[0] == 0xF9 || d[0] == 0xFA) && (d[1] & 0x1F) == 1 ? kContents : kNo; },
           "it starts as a DCM does"},
    // before DiskCopy, which can hold one
    Format{"profile", "ProFile hard disk (Lisa)", Kind::HardDisk, "profile dc42 image img", "lisa",
           [](Data d, std::uint64_t size) {
             if (devices::ProfileImage::recognise(d, size)) {
               return kSignature;
             }
             return devices::ProfileImage::fits(d, size) ? kSize : kNo; }, "the drive's blocks of 532 bytes fit it"},
    Format{"dc42", "DiskCopy 4.2", Kind::Disk, "image img dc42 dsk", "mac apple2gs lisa", [](Data d, std::uint64_t size) {
             const auto long_at = [&](std::size_t at) {
               return static_cast<std::uint64_t>(d[at]) << 24 | static_cast<std::uint64_t>(d[at + 1]) << 16 |
                      static_cast<std::uint64_t>(d[at + 2]) << 8 | d[at + 3];
             };
             return d.size() > 84 && d[0] <= 63 && d[82] == 1 && d[83] == 0 &&
                            84 + long_at(64) + long_at(68) == size
                        ? kSignature : kNo; }, "its header and its length agree"},
    Format{"2mg", "2IMG", Kind::Disk, "2mg 2img", "apple2 apple2gs", [](Data d, std::uint64_t) {
             return d.size() > 64 && starts(d, "2IMG") ? kSignature : kNo; }, kHeader},
    // ---- floppies that are only sectors
    Format{"d64", "D64", Kind::Disk, "d64", "c64 c128 c65 mega65 vic20 c16 pet cbm2", whole<devices::is_d64>, kBySize},
    Format{"d71", "D71", Kind::Disk, "d71", "c128", whole<devices::is_d71>, kBySize},
    Format{"d81", "D81", Kind::Disk, "d81", "c64 c128 c65 mega65", whole<devices::is_d81>, kBySize},
    Format{"d80", "D80", Kind::Disk, "d80", "pet cbm2", sized<533248>, kBySize},
    Format{"d82", "D82", Kind::Disk, "d82", "pet cbm2", sized<1066496>, kBySize},
    Format{"xfd", "XFD", Kind::Disk, "xfd", "atari800", sized<92160, 133120, 183936, 184320>, kBySize},
    Format{"adf", "ADF", Kind::Disk, "adf", "amiga", sized<901120, 1802240>, kBySize},
    Format{"trd", "TRD (TR-DOS)", Kind::Disk, "trd", "zxspectrum sprinter", probe<devices::is_trd, kContents>,
           "TR-DOS's own sector is where it should be"},
    Format{"mgt", "MGT", Kind::Disk, "mgt img", "zxspectrum samcoupe", whole<devices::is_mgt_size>, kBySize},
    Format{"d40", "D40/D80 (MDOS)", Kind::Disk, "d40 d80", "zxspectrum", d80,
           "its boot sector is MDOS's"},
    Format{"opd", "OPD (Opus Discovery)", Kind::Disk, "opd opu", "zxspectrum", whole<devices::is_opd_size>, kBySize},
    Format{"hplif", "LIF disk (HP Series 80)", Kind::Disk, "lif hpi dsk", "hp85", [](Data d, std::uint64_t size) {
             // a LIF volume's label begins 80 00; an 82901's disk is 270336 bytes at most, or 286720 with its spare tracks
             return d.size() >= 2 && d[0] == 0x80 && d[1] == 0x00 && size % 256 == 0 && size <= 286720 ? kContents : kNo; },
           "it begins as a LIF volume and is no bigger than an HP 82901's disk"},
    Format{"rc759", "RC759 Piccoline disk", Kind::Disk, "img dsk", "rc759", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kTrack = 2 * 8 * 1024;
             constexpr std::string_view kLabel = "RC759 ";
             return (size == 77 * kTrack || size == 80 * kTrack) && d.size() >= kLabel.size() &&
                            std::equal(kLabel.begin(), kLabel.end(), d.begin())
                        ? kContents : kNo; },
           "it begins with the machine's name"},
    Format{"hp150", "HP 150 disk", Kind::Disk, "hpi img dsk lif", "hp150", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kHardDisk = 14570496; // of a 9133XV
             return devices::is_hp150_disk(d) && size % 256 == 0 && size <= kHardDisk ? kContents : kNo; },
           "it begins as an MS-DOS disk of the HP 150"},
    Format{"abc", "Luxor ABC disk", Kind::Disk, "dsk img", "abc80 abc800", [](Data d, std::uint64_t size) {
             if (!devices::is_abc_disk_size(static_cast<std::size_t>(size))) {
               return kNo;
             }
             if (d.size() != size) {
               return kSize; // not all of it is here to be looked at
             }
             constexpr std::uint64_t kAbc838 = 1'025'024; // the other sizes are many machines'
             return devices::abc_sector_order(d) ? kContents : size == kAbc838 ? kSize : kNo; },
           "its directory, or only its size, is that of a Luxor ABC disk"},
    Format{"ssd", "SSD (Acorn DFS)", Kind::Disk, "ssd", "bbcmicro electron atom acornsys", sized<102400, 204800, 409600>, kBySize},
    Format{"dsd", "DSD (Acorn DFS)", Kind::Disk, "dsd", "bbcmicro electron", sized<204800, 409600>, kBySize},
    Format{"adfs", "ADFS", Kind::Disk, "adf adl ads adm", "bbcmicro electron archimedes riscpc",
           adfs_disk, "its size fits, or its root folder is where ADFS has it"},
    Format{"sap", "SAP (Thomson)", Kind::Disk, "sap", "thomson", probe<devices::is_sap>, kHeader},
    Format{"fd", "FD (Thomson)", Kind::Disk, "fd", "thomson", sized<81920, 163840, 327680, 655360, 1310720>, kBySize},
    Format{"ldf", "LDF (Lynx)", Kind::Disk, "ldf", "lynx", [](Data d, std::uint64_t size) {
             return size != 204800 && size != 819200 ? kNo : starts(d, "Lynx disks", 20) ? kSignature : kSize; },
           "its size fits a Lynx disk"},
    Format{"h8d", "H8D (Heathkit)", Kind::Disk, "h8d", "heathkit", [](Data d, std::uint64_t size) {
             // HDOS's first sector is all that is certain: a CP/M disk is only known by its size
             return !devices::is_h8d_size(size) ? kNo : devices::is_hdos_disk(d) ? kContents : kSize; },
           "its size fits a hard-sectored Heath disk"},
    Format{"kdi", "KDI (Korvet)", Kind::Disk, "kdi", "korvet", [](Data d, std::uint64_t size) {
             // the boot sector describes the disk: 40 records a track, blocks of 2K. Some images lack their last sectors.
             constexpr std::uint64_t kWhole = 819'200;
             const bool fits = size <= kWhole && size > kWhole - 5120;
             return !fits || d.size() < 32 ? kNo
                    : d[0] == 0x80 && d[16] == 40 && d[17] == 0 && d[18] == 4 && d[19] == 15 ? kContents : kNo; },
           "its boot sector describes a Korvet's disk"},
    Format{"agat", "Agat 840K disk", Kind::Disk, "dsk nib im", "agat", [](Data /*d*/, std::uint64_t size) {
             constexpr std::uint64_t kWhole = 860'160; // and perhaps a comment
             return (size >= kWhole && size <= kWhole + 256) || size == 947'520 ? kSize : kNo; }, kBySize},
    Format{"aim", "AIM (Agat)", Kind::Disk, "aim", "agat", sized<2068480>, kBySize},
    Format{"bkd", "BKD (Elektronika BK)", Kind::Disk, "bkd", "bk", sized<409600, 719872, 778240, 819200>, kBySize},
    Format{"fsd", "FSD (Acorn DFS)", Kind::Disk, "fsd", "bbcmicro electron", [](Data d, std::uint64_t) {
             return starts(d, "FSD") && d.size() > 9 ? kContents : kNo; }, kHeader},
    Format{"moof", "MOOF (Macintosh)", Kind::Disk, "moof", "mac lisa", [](Data d, std::uint64_t) {
             return starts(d, "MOOF") ? kSignature : kNo; }, kHeader},
    Format{"apple2a2r", "A2R flux (Apple II)", Kind::Disk, "a2r", "apple2 apple2gs apple3", [](Data d, std::uint64_t) {
             constexpr std::size_t kDrive = 49;
             constexpr std::uint8_t kApple525 = 1;
             return (starts(d, "A2R2") || starts(d, "A2R3")) && starts(d, "INFO", 8) && d.size() > kDrive &&
                            d[kDrive] == kApple525
                        ? kSignature
                        : kNo; }, "it is of a 5.25-inch disk with 40 tracks"},
    Format{"a2r", "A2R flux (Macintosh and Apple II)", Kind::Disk, "a2r", "mac apple2 apple2gs", [](Data d, std::uint64_t) {
             constexpr std::size_t kDrive = 49;
             constexpr std::uint8_t kApple35 = 2;
             return (starts(d, "A2R2") || starts(d, "A2R3")) && starts(d, "INFO", 8) && d.size() > kDrive &&
                            d[kDrive] == kApple35
                        ? kSignature
                        : kNo; }, "it is of a 3.5-inch disk, in Apple's format"},
    Format{"victora2r", "A2R flux (Victor 9000)", Kind::Disk, "a2r", "victor9000", [](Data d, std::uint64_t) {
             constexpr std::size_t kDrive = 49;
             constexpr std::uint8_t k80Tracks525 = 3;
             return (starts(d, "A2R2") || starts(d, "A2R3")) && starts(d, "INFO", 8) && d.size() > kDrive &&
                            d[kDrive] == k80Tracks525
                        ? kSize
                        : kNo; }, "it is of a 5.25-inch disk with 80 tracks"},
    Format{"cgd", "CGD (Colour Genie)", Kind::Disk, "cgd", "cgenie", probe<devices::is_cgd>, kHeader},
    Format{"vtechdsk", "DSK (VTech Laser and VZ)", Kind::Disk, "dsk dvz", "vtech", probe<devices::is_vtech_disk>,
           "it starts with a sector as the machine's DOS writes it"},
    Format{"sorcererdsk", "DSK (Exidy Sorcerer)", Kind::Disk, "dsk", "sorcerer", whole<devices::is_sorcerer_disk, kContents>,
           "its sectors are numbered as the machine's controller does"},
    Format{"mitsdsk", "DSK (Altair 88-DCDD)", Kind::Disk, "dsk", "altair", [](Data d, std::uint64_t size) {
             return !devices::is_mits_disk_size(size) ? kNo : devices::is_mits_disk(d) ? kContents : kSize; },
           "its size fits an Altair's hard-sectored disk"},
    Format{"polycas", "CAS (Poly-88 tape, as its 8251 reads it)", Kind::Tape, "cas", "poly88", nullptr, ""},
    Format{"pm", "PM (PolyMorphic Systems)", Kind::Disk, "pm pms", "poly88", [](Data d, std::uint64_t size) {
             return devices::looks_like_pm(d, size) ? kContents : kNo; }, "its directory is the Poly-8813's"},
    Format{"uze", "Uzebox game", Kind::Program, "uze", "uzebox", [](Data d, std::uint64_t) {
             return d.size() >= 12 && starts(d, "UZEBOX") ? kSignature : kNo; }, kHeader},
    Format{"gt1", "GT1 program (Gigatron)", Kind::Program, "gt1", "gigatron", nullptr, ""},
    Format{"nsi", "NSI (North Star)", Kind::Disk, "nsi", "horizon", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kSide = 350; // sectors, of 256 bytes or 512
             if (size != kSide * 256 && size != kSide * 512 && size != 2 * kSide * 512) {
               return kNo;
             }
             const auto directory = d.first(std::min<std::size_t>(d.size(), 512));
             return std::ranges::all_of(directory, [](auto b) { return b == ' '; }) ? kContents : kSize; }, kBySize},
    Format{"imsaidsk", "DSK (IMSAI FIF)", Kind::Disk, "dsk", "altair", sized<devices::kImsaiDiskSize>, kBySize},
    Format{"dti", "DTI (Jupiter Ace, Deep Thought)", Kind::Disk, "dti", "jupace", probe<devices::is_dti>, kHeader},
    Format{"lark", "LARK (ZX81, Larken LDOS)", Kind::Disk, "lark", "zx81", whole<devices::is_larken_image>, kBySize},
    Format{"hxcstream", "HxC flux stream (one track)", Kind::Disk, "hxcstream", "",
           probe<devices::is_hxc_stream>, kHeader},
    Format{"kfstream", "KryoFlux stream (one track)", Kind::Disk, "raw", "",
           probe<devices::is_kryoflux_stream, kContents>, kHeader},
    Format{"cortexdisk", "DSK (Powertran Cortex)", Kind::Disk, "dsk", "cortex",
           whole<devices::has_cortex_trailer, kSignature>, "it ends as the machine's images do"},
    Format{"flexdisk", "DSK (FLEX, Polycorp Poly)", Kind::Disk, "dsk", "poly1", whole<devices::is_flex_disk, kContents>,
           "its size is the one it says"},
    Format{"m20disk", "sectors (Olivetti M20)", Kind::Disk, "img", "m20", whole<devices::is_m20_image, kContents>,
           "its first track is as PCOS writes it"},
    Format{"applixdisk", "sectors (Applix 1616)", Kind::Disk, "raw", "applix", nullptr, ""},
    Format{"microbeedisk", "sectors (Microbee)", Kind::Disk, "ss80 ds40 ds80", "microbee", nullptr, ""},
    Format{"hectordisk", "sectors (Hector)", Kind::Disk, "he2 he7 he8 hmd", "hector", nullptr, ""},
    Format{"mtxdisk", "sectors (Memotech MTX)", Kind::Disk, "mfloppy mfl", "mtx", nullptr, ""},
    Format{"cpmdisk", "sectors (Osborne, Kaypro, Epson QX-10, Zorba, Bondwell, Attache, Visual 1050, Piccolo, Partner, Ampro)", Kind::Disk, "cpm", kCpmDiskMachines,
           whole<cpm_sectors, kContents>, "it has a CP/M directory where the machine's disks have theirs"},
    Format{"x12d", "2D (Sharp X1)", Kind::Disk, "2d", "x1", nullptr, ""},
    Format{"profi", "PRO (Profi CP/M)", Kind::Disk, "pro img", "zxspectrum", whole<profi_sectors, kContents>,
           "it has a CP/M directory at its start"},
    Format{"partner", "CPM (Partner 01.01)", Kind::Disk, "cpm", "radio86rk", nullptr, ""},
    Format{"exeldos", "FD (ExelDOS)", Kind::Disk, "fd", "exl100", [](Data d, std::uint64_t size) {
             return devices::is_exeldos_disk(d, size) ? kContents : kNo; }, "it begins with ExelDOS's marks"},
    Format{"fd5", "DSK (Sord FD-5)", Kind::Disk, "dsk img", "m5", [](Data d, std::uint64_t size) {
             return size == devices::Fd5Volume::kSide && devices::is_fd5_disk(d) ? kContents : kNo; }, "it has the FD-5's table of where things are"},
    Format{"nasdos", "DSK (NAS-DOS)", Kind::Disk, "dsk img", "nascom", [](Data d, std::uint64_t size) {
             return devices::is_nas_dos_disk(d, size) ? kContents : kNo; }, "its directory is NAS-DOS's"},
    Format{"nascomcpm", "DSK (Nascom CP/M)", Kind::Disk, "dsk img", "nascom", [](Data d, std::uint64_t size) {
             return size == 394240 ? kSize : size == 788480 && starts(d, "NCB") ? kContents : kNo; }, "its size, or the mark a system disk begins with"},
    Format{"juk", "JUK (Juku)", Kind::Disk, "juk", "juku", sized<819200>, kBySize},
    Format{"iqd", "IQD (IQ 151)", Kind::Disk, "iqd", "iq151", sized<256256>, kBySize},
    Format{"odi", "ODI (Orion-128, Specialist)", Kind::Disk, "odi", "orion128 specialist", nullptr, ""},
    Format{"thomsonqd", "QD (Thomson)", Kind::Disk, "qd", "thomson", sized<51200>, kBySize},
    Format{"laser500nic", "NIC (Laser 500)", Kind::Disk, "nic", "laser500", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::is_laser_nic(d) ? kContents : kNo; }, "it has the disk's own marks"},
    Format{"ddp", "DDP (Adam's digital data pack)", Kind::Disk, "ddp", "adam", sized<262144>, kBySize},
    Format{"pc98disk", "PC-98 disk (DCP, DCU and others)", Kind::Disk, "dcp dcu d98 98d tfd dup flp", "pc98", nullptr, ""},
    Format{"fm11disk", "sectors (FM-11)", Kind::Disk, "img", "fm11", sized<327'680, 1'021'696, 1'025'024>, kBySize},
    Format{"comxdisk", "IMG (COMX-35)", Kind::Disk, "img", "comx35", sized<71680>, kBySize},
    Format{"ncboot", "IMG that an NC200 starts from", Kind::Disk, "img ima dsk", "nc100", [](Data d, std::uint64_t) {
             constexpr std::size_t kMark = 4;
             return starts(d, "NCBOOT", kMark) ? kSignature : kNo; }, kHeader},
    Format{"sectors", "sectors", Kind::Disk, "dsk img ima bin st di1 di2 360 720 144 vfd flp do po xfd jvc xdf hdm 2hd sf7", "",
           sized<81920, 92160, 143360, 163840, 184320, 204800, 256256, 327680, 368640, 409600, 655360, 737280, 819200, 829440, 839680,
                 1228800, 1261568, 1310720, 1474560, 2949120>, kBySize},
    // ---- microdrive cartridges
    Format{"mdv", "MDV (QL microdrive)", Kind::Disk, "mdv mdi mdump", "ql", [](Data d, std::uint64_t size) {
             return starts(d, "Mdv") && starts(d, "Dump", 4) ? kSignature
                    : size == 174930 || size == 136170      ? kSize
                                                             : kNo; }, "its size or its header fits"},
    Format{"mdr", "MDR (ZX Microdrive)", Kind::Disk, "mdr", "zxspectrum", [](Data /*d*/, std::uint64_t size) {
             return size >= 543 * 10 && size <= 543 * 254 + 1 && size % 543 <= 1 ? kSize : kNo; }, "its size fits"},
    // ---- the 2.8" Quick Disk
    Format{"quickdisk", "Quick Disk", Kind::QuickDisk, "qd qdf mzq", "mz aquarius", [](Data d, std::uint64_t) {
             return starts(d, "-QD format-") || starts(d, "QD", 3)                    ? kSignature
                    : starts(d, std::string_view("\0\x16\x16\xA5", 4)) ? kContents
                                                                          : kNo; }, kHeader},
    // ---- hard disks
    Format{"vhd98", "HDD hard disk (Virtual98)", Kind::HardDisk, "hdd", "pc98", [](Data d, std::uint64_t) {
             return starts(d, "VHD1.0") && d.size() >= 512 ? kSignature : kNo; }, kHeader},
    Format{"slh", "SLH hard disk (SL9821)", Kind::HardDisk, "slh", "pc98", [](Data d, std::uint64_t) {
             return starts(d, "HDIM") && d.size() >= 512 ? kSignature : kNo; }, kHeader},
    Format{"thd", "THD hard disk (T98)", Kind::HardDisk, "thd", "pc98", [](Data d, std::uint64_t size) {
             const auto cylinders = d.size() < 512 ? 0u : static_cast<unsigned>(d[0] | d[1] << 8);
             return cylinders != 0 && size == 256 + std::uint64_t{cylinders} * 8 * 33 * 256 ? kSize : kNo; },
           "its header and its length agree"},
    Format{"nhd", "NHD hard disk (T98-Next)", Kind::HardDisk, "nhd", "pc98", [](Data d, std::uint64_t) {
             return starts(d, "T98HDDIMAGE.R") ? kSignature : kNo; }, kHeader},
    Format{"hdi", "HDI hard disk (Anex86)", Kind::HardDisk, "hdi", "pc98", [](Data d, std::uint64_t size) {
             if (d.size() < 32) {
               return kNo;
             }
             const auto word = [&](std::size_t at) {
               return std::uint64_t{d[at]} | std::uint64_t{d[at + 1]} << 8 | std::uint64_t{d[at + 2]} << 16 |
                      std::uint64_t{d[at + 3]} << 24;
             };
             const auto bytes = word(12);
             const auto shape = word(16) * word(20) * word(24); // a cylinder's; short enough not to overflow
             return bytes != 0 && word(8) >= 32 && word(8) + bytes == size && word(16) <= 4096 && word(20) <= 255 &&
                            word(24) <= 255 && shape * word(28) == bytes
                        ? kSignature
                        : kNo; }, "its header and its length agree"},
    Format{"rdb", "hard disk (Amiga partitions)", Kind::HardDisk, "hdf hda img", "amiga", [](Data d, std::uint64_t) {
             for (std::size_t at = 0; at < 16 * 512; at += 512) {
               if (starts(d, "RDSK", at)) {
                 return kSignature;
               }
             }
             return kNo; }, "it has an Amiga partition table"},
    Format{"apm", "hard disk (Macintosh partitions)", Kind::HardDisk, "hda img dsk vhd", "mac", [](Data d, std::uint64_t) {
             return d.size() > 1024 && starts(d, "PM", 512) ? kSignature : kNo; }, "it has a Macintosh partition map"},
    Format{"mbr", "hard disk (PC partitions)", Kind::HardDisk, "img hda hdd raw ima", "", [](Data d, std::uint64_t size) {
             if (size < 2'000'000 || d.size() < 512 || d[510] != 0x55 || d[511] != 0xAA) {
               return kNo;
             }
             int used = 0;
             for (std::size_t p = 0x1BE; p < 0x1FE; p += 16) {
               if ((d[p] & 0x7F) != 0) {
                 return kNo;
               }
               used += d[p + 4] != 0 ? 1 : 0;
             }
             return used > 0 ? kContents : kNo; }, "it has a PC partition table"},
    Format{"ahdi", "hard disk (Atari ST partitions)", Kind::HardDisk, "hd ahd img hda raw", "atarist atari030 falcon030",
           [](Data d, std::uint64_t size) {
             // each of the four is off, or has one of Atari's names and lies on the disk
             int used = 0;
             for (std::size_t p = 0x1C6; d.size() >= 512 && size >= 2'000'000 && p < 0x1F6; p += 12) {
               if ((d[p] & 1) == 0) {
                 continue;
               }
               const std::string_view name(reinterpret_cast<const char*>(d.data()) + p + 1, 3);
               const auto start = std::uint64_t{be32(d, p + 4)} * 512;
               if (name != "GEM" && name != "BGM" && name != "XGM" && name != "RAW" && name != "LNX" && name != "SWP" &&
                   name != "MIX" && name != "UNX" && name != "F32") {
                 return kNo;
               }
               used += start != 0 && start < size ? 1 : 0;
             }
             return used > 0 ? kContents : kNo; }, "it has an Atari partition table"},
    Format{"hdf", "hard disk", Kind::HardDisk, "hdf hda hdd img hdv hds h0 raw cf", "", nullptr, ""},
    Format{"rc2014cf", "CompactFlash card (RC2014)", Kind::HardDisk, "cf ide", "rc2014", nullptr, ""},
    Format{"hdz", "HDZ (a compressed HDF)", Kind::HardDisk, "hdz", "amiga", nullptr, ""},
    Format{"rshdf", "RS-IDE hard disk", Kind::HardDisk, "hdf", "", [](Data d, std::uint64_t) {
             return starts(d, "RS-IDE") ? kSignature : kNo; }, kHeader},
    Format{"chd", "CHD", Kind::Cd, "chd", "", [](Data d, std::uint64_t) {
             return starts(d, "MComprHD") && !devices::ChdDisk::is_disk(d) ? kSignature : kNo; }, kHeader},
    Format{"chdhd", "CHD hard disk", Kind::HardDisk, "chd", "", probe<devices::ChdDisk::is_disk>, kHeader},
    Format{"mmi", "LaserDisc (MMI)", Kind::Cd, "mmi", "", probe<devices::optical::LaserDisc::is_image>, kHeader},
    Format{"cue", "CD cue sheet", Kind::Cd, "cue", "", [](Data d, std::uint64_t size) {
             const std::string_view text(reinterpret_cast<const char*>(d.data()), std::min<std::size_t>(d.size(), 4096));
             return size < 262'144 && text.find("FILE ") != text.npos && text.find("TRACK ") != text.npos &&
                            text.find('\0') == text.npos ? kSignature : kNo; },
           "it lists a CD's tracks"},
    Format{"iso", "ISO 9660 CD", Kind::Cd, "iso", "", [](Data d, std::uint64_t) {
             return starts(d, "CD001", 0x8001) ? kSignature : kNo; }, "it has an ISO 9660 volume"},
    Format{"maccd", "Macintosh CD", Kind::Cd, "toast cdr iso", "mac", [](Data d, std::uint64_t) {
             return starts(d, "PM", 512) || starts(d, "BD", 1024) ? kSignature : kNo; }, "it has a Macintosh volume"},
    // ---- tapes
    Format{"tzx", "TZX", Kind::Tape, "tzx cdt tsx", "", probe<devices::is_tzx>, kHeader},
    Format{"pzx", "PZX", Kind::Tape, "pzx", "", probe<devices::is_pzx>, kHeader},
    Format{"csw", "CSW", Kind::Tape, "csw", "", probe<devices::is_csw>, kHeader},
    Format{"wav", "WAV sound", Kind::Tape, "wav", "", probe<devices::is_wav>, kHeader},
    Format{"flac", "FLAC sound", Kind::Tape, "flac", "segaai", probe<is_flac>, kHeader},
    Format{"wv", "WavPack sound", Kind::Tape, "wv", "", probe<devices::is_wavpack>, kHeader},
    Format{"uef", "UEF", Kind::Tape, "uef", "bbcmicro electron atom acornsys", probe<devices::is_uef>, kHeader},
    Format{"ep128tape", "TAP (ep128emu)", Kind::Tape, "tap", "enterprise", probe<devices::is_ep128_tape>, kHeader},
    Format{"c64tap", "C64 TAP", Kind::Tape, "tap", "c64 c128 vic20 c16 pet", probe<devices::is_c64_tap>, kHeader},
    Format{"tap", "TAP (ZX Spectrum)", Kind::Tape, "tap", "zxspectrum sprinter", [](Data d, std::uint64_t size) {
             // blocks: a length, then as many bytes, whose exclusive-or is 0
             std::size_t at = 0;
             int blocks = 0;
             while (at + 4 <= d.size() && blocks < 64) {
               const std::size_t length = d[at] | static_cast<std::size_t>(d[at + 1]) << 8;
               if (length < 2 || at + 2 + length > d.size()) {
                 break;
               }
               std::uint8_t sum = 0;
               for (const auto b : d.subspan(at + 2, length)) {
                 sum ^= b;
               }
               if (sum != 0) {
                 return kNo;
               }
               at += 2 + length;
               ++blocks;
             }
             return blocks > 0 && (at == size || blocks >= 2) ? kContents : kNo; }, "its blocks add up"},
    Format{"orictap", "TAP (Oric)", Kind::Tape, "tap ta1 ta2 ta3 ta4 ta5 ta6 ta7 ta8 ta9", "oric", probe<devices::is_oric_tap, kContents>,
           "it starts with an Oric header"},
    Format{"msxcas", "CAS (MSX, Korvet, A 5105, PK8000)", Kind::Tape, "cas", "msx korvet a5105 pk8000", probe<devices::is_msx_cas>,
           "it has the MSX's markers"},
    Format{"svicas", "CAS (Spectravideo)", Kind::Tape, "cas", "svi", probe<devices::is_svi_cas>,
           "it has the SVI's markers"},
    Format{"cas", "CAS (Dragon, Color Computer)", Kind::Tape, "cas c10 k7", "dragon coco coco3 mc10", [](Data d, std::uint64_t) {
             return devices::is_cas(d) || is_dragon_tape(d) ? kContents : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"atomtap", "TAP (Atom)", Kind::Tape, "tap", "atom", probe<is_atom_tap, kContents>,
           "its files' lengths add up to its size"},
    Format{"a8cas", "CAS (Atari)", Kind::Tape, "cas", "atari800", [](Data d, std::uint64_t) {
             return starts(d, "FUJI") ? kSignature : kNo; }, kHeader},
    Format{"trs80cas", "CAS (TRS-80)", Kind::Tape, "cas", "trs80", [](Data d, std::uint64_t) {
             // a leader of zeros, A5, and a file of SYSTEM's or BASIC's
             std::size_t at = 0;
             while (at < d.size() && at < 4096 && d[at] == 0) {
               ++at;
             }
             if (at < 16 || at + 4 > d.size() || d[at] != 0xA5) {
               return kNo;
             }
             const bool level_2 = d[at + 1] == 0x55 || (d[at + 1] == 0xD3 && d[at + 2] == 0xD3);
             return level_2 || is_level_1_tape(d.subspan(at + 1)) ? kContents : kSize; }, // else a program's own data
           "it starts as the machine's ROM writes it"},
    Format{"sorcerertape", "TAPE (Exidy Sorcerer)", Kind::Tape, "tape tap", "sorcerer", probe<devices::is_sorcerer_tape>,
           "it starts with one of the monitor's headers"},
    Format{"h8t", "H8T (Heathkit)", Kind::Tape, "h8t", "heathkit", probe<devices::is_h8t>, "it starts with a Heath record's characters"},
    Format{"svt", "SVT (Sol-20)", Kind::Tape, "svt", "sol20", probe<devices::is_svt>, "it starts with SVT, and is text"},
    Format{"daitape", "DAI tape file", Kind::Tape, "dai bas bin tab", "dai", probe<devices::is_dai_tape>,
           "it starts with one of the machine's headers"},
    Format{"t64", "T64", Kind::Tape, "t64", "c64 c128 vic20 c16 pet", [](Data d, std::uint64_t) {
             return (starts(d, "C64S") || starts(d, "C64 tape")) && d.size() >= 128 ? kSignature : kNo; }, kHeader},
    Format{"p00", "P00", Kind::Tape, "p00 p01 p02", "c64 c128 c65 mega65 vic20 c16", [](Data d, std::uint64_t) {
             return starts(d, std::string_view("C64File\0", 8)) && d.size() > 26 ? kSignature : kNo; }, kHeader},
    Format{"t88", "T88", Kind::Tape, "t88", "pc88", [](Data d, std::uint64_t) {
             return starts(d, "PC-8801 Tape Image(T88)") ? kSignature : kNo; }, kHeader},
    Format{"lvt", "LVT (PK-01 Lviv)", Kind::Tape, "lvt lvr lv0 lv1 lv2 lv3 lv4 lv5", "lviv", [](Data d, std::uint64_t) {
             return starts(d, "LVOV/2.0/") && d.size() > 16 ? kSignature : kNo; }, kHeader},
    Format{"phc", "PHC (Sanyo PHC-25)", Kind::Tape, "phc", "phc25", [](Data d, std::uint64_t) {
             // a file that starts with D3s is a PC-6001's or another NEC machine's, which start so too
             return devices::is_phc_tape(d) && d[0] != devices::kPhcOther ? kSignature : kNo; },
           "it starts as the machine's ROM writes it"},
    Format{"t77", "T77", Kind::Tape, "t77", "fm7", [](Data d, std::uint64_t) {
             return starts(d, "XM7 TAPE IMAGE 0") ? kSignature : kNo; }, kHeader},
    Format{"kctap", "TAP (KC 85)", Kind::Tape, "tap tp2 853 854 855", "kc85 kc87", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("kctap", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"kcc", "KCC", Kind::Tape, "kcc kcb kcm com", "kc85 kc87", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("kcc", d) ? kc_sure(d) : kNo; }, "its files add up to its size"},
    Format{"sss", "SSS (KC 85 BASIC)", Kind::Tape, "sss", "kc85 kc87", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("sss", d) ? kSize : kNo; }, "its addresses fit its size"},
    Format{"k7", "K7 (Thomson)", Kind::Tape, "k7 k5", "thomson", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("k7", d) ? k7_sure(d) : kNo; }, "its files add up to its size"},
    Format{"mzf", "MZF, MZT", Kind::Tape, "mzf mzt m12 mtw", "mz mz80b mz2500", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("mzf", d) ? mzf_sure(d) : kNo; }, "its files add up to its size"},
    Format{"ptp", "PTP (Primo)", Kind::Tape, "ptp", "primo", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("ptp", d) ? ptp_sure(d) : kNo; }, "its files add up to its size"},
    Format{"pmdtape", "PTP, PMD (PMD 85)", Kind::Tape, "ptp pmd 02b", "pmd85", [](Data d, std::uint64_t) {
             return is_machine_tape("pmdtape", d) ? kContents : kNo; }, "it starts with a PMD 85's heading"},
    Format{"pri", "PRI (Primo)", Kind::Tape, "pri", "primo", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("pri", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"newbraintape", "BAS, DAT (NewBrain)", Kind::Tape, "bas dat", "newbrain", probe<devices::is_newbrain_tape, kContents>,
           "its first block's sum is right"},
    Format{"nbb", "NBB (NewBrain)", Kind::Tape, "nbb", "newbrain", whole<devices::is_newbrain_program, kContents>,
           "it is a BASIC program's lines with their end mark"},
    Format{"htp", "HTP (HomeLab)", Kind::Tape, "htp", "homelab", probe<devices::is_homelab_htp, kContents>,
           "its first file's sum is right"},
    Format{"ct2", "CT2 (Microdigital TK2000)", Kind::Tape, "ct2", "mpf2", [](Data d, std::uint64_t) {
             return starts(d, "CTK2") ? kSignature : kNo; }, kHeader},
    Format{"hti", "HTI (HP DC100 cartridge)", Kind::Tape, "hti", "hp85", [](Data d, std::uint64_t) {
             return starts(d, "HTI0") || starts(d, "TACO") ? kSignature : kNo; }, kHeader},
    Format{"oraotap", "TAP (Orao)", Kind::Tape, "tap", "orao", probe<devices::is_orao_tap, kContents>,
           "it starts with a list of files or a leader"},
    Format{"jr100prg", "PRG (National JR-100)", Kind::Tape, "prg", "jr100", [](Data d, std::uint64_t size) {
             return starts(d, std::string_view("PROG\1\0\0\0", 8)) && size > 24 ? kSignature : kNo; }, kHeader},
    Format{"bmjrtape", "BIN tape (Hitachi Basic Master)", Kind::Tape, "bin", "basicmaster", probe<devices::is_bmjr_tape, kContents>,
           "its first record's sum is right"},
    Format{"bmjrsrec", "S-records (Hitachi Basic Master)", Kind::Tape, "s", "basicmaster", nullptr, ""},
    Format{"cjr", "CJR (National JR-200)", Kind::Tape, "cjr", "jr200", probe<devices::is_cjr, kContents>,
           "its first block's sum is right"},
    Format{"l3", "L3 (Hitachi Basic Master Level 3)", Kind::Tape, "l3", "bml3", probe<devices::is_l3_tape, kContents>,
           "its first header's sum is right"},
    Format{"l3b", "L3B (Hitachi S1)", Kind::Tape, "l3b", "bml3", probe<devices::is_s1_bits, kContents>,
           "its bits hold a file's header"},
    Format{"l3c", "L3C (Hitachi S1)", Kind::Tape, "l3c", "bml3", nullptr, ""},
    Format{"gtp", "GTP (Galaksija)", Kind::Tape, "gtp", "galaksija", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("gtp", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"cmt", "CMT (PC-8801, MULTI 8)", Kind::Tape, "cmt cas", "pc88 multi8", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("cmt", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"p6", "P6 (PC-6001)", Kind::Tape, "p6 cas p6t", "pc6001", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("p6", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"rko", "RKO (Orion-128)", Kind::Tape, "rko", "orion128", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("rko", d) ? kContents : kNo; }, "its files add up to its size"},
    Format{"rk", "RK (Radio-86RK and its kin)", Kind::Tape, "rk rkr rka rku rks rkp rkm rk8 gam g16 pki", "radio86rk specialist ut88", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("rk", d) ? kSize : kNo; }, "its addresses fit its size"},
    Format{"mtx", "MTX", Kind::Tape, "mtx", "mtx", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("mtx", d) ? kSize : kNo; }, "its addresses fit its size"},
    Format{"zx81p", "P (ZX81)", Kind::Tape, "p", "zx81 zx80", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("zx81p", d) ? kSize : kNo; }, "its files add up to its size"},
    Format{"zx81n", "P81 (ZX81)", Kind::Tape, "p81 81", "zx81", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("zx81n", d) ? kSize : kNo; }, "its files add up to its size"},
    Format{"zx80o", "O (ZX80)", Kind::Tape, "o 80", "zx80", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("zx80o", d) ? kSize : kNo; }, "its files add up to its size"},
    Format{"kcm", "KCM (KC 85)", Kind::Tape, "kcm", "kc85", [](Data d, std::uint64_t size) {
             return d.size() == size && is_machine_tape("kcm", d) ? kContents : kNo; }, "its records' sums are right"},
    Format{"m5cas", "CAS (Sord M5)", Kind::Tape, "cas", "m5", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("m5cas", d) ? kSignature : kNo; }, "it has the format's own heading"},
    Format{"vtechcas", "CAS, CVZ (VTech Laser and VZ)", Kind::Tape, "cas cvz", "vtech", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("vtechcas", d) ? kContents : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"cgeniecas", "CAS (Colour Genie)", Kind::Tape, "cas", "cgenie", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("cgeniecas", d) ? kContents : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"vg5000k7", "K7 (VG 5000)", Kind::Tape, "k7", "vg5000", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("vg5000k7", d) ? kSignature : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"tvccas", "CAS (TVC)", Kind::Tape, "cas", "tvc", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("tvccas", d) ? kContents : kNo; }, "its heading fits its size"},
    Format{"p2000cas", "CAS (P2000T)", Kind::Tape, "cas", "p2000t", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("p2000cas", d) ? p2000_sure(d) : kNo; }, "its records count down to the last"},
    Format{"caq", "CAQ (Aquarius)", Kind::Tape, "caq", "aquarius", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("caq", d) ? kContents : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"ccvf", "CCVF (Compucolor)", Kind::Disk, "ccvf", "compucolor", probe<devices::is_ccvf>, kHeader},
    Format{"apfcas", "CAS, CPF, APT (APF)", Kind::Tape, "cas cpf apt", "apf", [](Data d, std::uint64_t size) {
             return d.size() != size ? kNo : is_small_tape("apfcas", d) ? kContents : sized<7680, 15872>(d, size); },
           "it is one block of the machine's length"},
    Format{"apfdsk", "DSK (APF)", Kind::Disk, "dsk", "apf", sized<69632>, kBySize},
    Format{"ballyprg", "PRG program (Bally Astrocade)", Kind::Tape, "prg", "astrocade", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("ballyprg", d) ? kSize : kNo; }, "it has Bally BASIC's lines and keywords"},
    Format{"hectork7", "K7, CIN (Hector, Interact)", Kind::Tape, "k7 cin", "hector", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("hectork7", d) ? kContents : kNo; }, "its blocks add up"},
    Format{"hectorforth", "FOR (Hector Forth)", Kind::Tape, "for", "hector", nullptr, ""},
    Format{"microbeetap", "TAP (Microbee)", Kind::Tape, "tap", "microbee", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("microbeetap", d) ? kSignature : kNo; }, "it has the format's own heading"},
    Format{"acetap", "TAP (Jupiter Ace)", Kind::Tape, "tap", "jupace", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("acetap", d) ? kSignature : kNo; }, "it starts with the machine's heading"},
    Format{"lynxtap", "TAP (Lynx)", Kind::Tape, "tap", "lynx", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("lynxtap", d) ? kContents : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"nascomcas", "CAS (Nascom)", Kind::Tape, "cas", "nascom", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("nascomcas", d) ? kSize : kNo; }, "it has the monitor's blocks"},
    Format{"nascomtap", "TAP (Nascom BASIC)", Kind::Tape, "tap", "nascom", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("nascomtap", d) ? kContents : kNo; }, "its lines lead to each other"},
    Format{"x1tap", "TAP (Sharp X1)", Kind::Tape, "tap", "x1", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("x1tap", d) ? kSize : kNo; }, "it has the format's own heading"},
    Format{"x07cas", "CAS, K7 (Canon X-07)", Kind::Tape, "cas k7", "x07", [](Data d, std::uint64_t) {
             return devices::is_x07_tape(d) ? kSize : kNo; }, "it starts as the machine's ROM writes it"},
    Format{"x1cas", "CAS (Sharp X1)", Kind::Tape, "cas", "x1", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("x1cas", d) ? kSize : kNo; }, "it is the lengths of the tape's pulses"},
    Format{"sc3000bit", "BIT (SC-3000)", Kind::Tape, "bit", "sc3000", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("sc3000bit", d) ? kContents : kNo; }, "it is the tape's bits as text"},
    Format{"exl100k7", "K7 (EXL 100)", Kind::Tape, "k7", "exl100", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("exl100k7", d) ? kSize : kNo; }, "it starts with the tape's leader"},
    Format{"spc1000tap", "TAP (SPC-1000)", Kind::Tape, "tap", "spc1000", [](Data d, std::uint64_t) {
             return devices::spc1000_tape_form(d) == devices::Spc1000TapeForm::Text ? kContents : kNo; }, "it is the tape's bits as text"},
    Format{"spc1000cas", "CAS (SPC-1000)", Kind::Tape, "cas", "spc1000", [](Data d, std::uint64_t) {
             return devices::spc1000_tape_form(d) == devices::Spc1000TapeForm::Packed ? kSignature : kNo; }, kHeader},
    Format{"spc", "SPC (SPC-1000)", Kind::Tape, "spc", "spc1000", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::spc1000_tape_form(d) == devices::Spc1000TapeForm::Program ? kSize : kNo; },
           "it has the machine's heading and its length"},
    Format{"mc1000cas", "CAS (MC-1000)", Kind::Tape, "cas", "mc1000", [](Data d, std::uint64_t size) {
             return d.size() == size && is_small_tape("mc1000cas", d) ? kSize : kNo; }, "its addresses add up to its length"},
    Format{"laser500cas", "CAS (Laser 500)", Kind::Tape, "cas", "laser500", [](Data d, std::uint64_t) {
             return devices::is_laser500_cas(d) ? kSignature : kNo; }, "it starts with the tape's leader"},
    Format{"laser500bin", "program (Laser 500)", Kind::Program, "bin", "laser500", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::is_laser500_program(d) ? kSize : kNo; }, "it starts with a line of BASIC"},
    // ---- cartridges
    Format{"pce", "PC Engine HuCard", Kind::Cartridge, "pce", "pcengine", nullptr, ""},
    Format{"sgx", "SuperGrafx HuCard", Kind::Cartridge, "sgx", "pcengine", nullptr, ""},
    Format{"crt", "CRT cartridge (Commodore)", Kind::Cartridge, "crt", "c64 c128 vic20 c16 c65", probe<crt>, kHeader},
    Format{"ti256", "Cartridge (TI CC-40, TI-74, TI-95)", Kind::Cartridge, "256", "cc40 ti74", nullptr, ""},
    Format{"microbeecart", "PAK or NET cartridge (Microbee)", Kind::Cartridge, "mbp mbn", "microbee", nullptr, ""},
    Format{"cram", "CRAM (Exelmemoire)", Kind::Cartridge, "cram", "exl100", nullptr, ""},
    Format{"exelbkp", "BKP (ExelDOS CRAMDISK)", Kind::Cartridge, "bkp", "exl100", sized<17408>, kBySize},
    Format{"svision", "Cartridge (Watara Supervision)", Kind::Cartridge, "sv bin", "svision", svision_cartridge,
           "its SHA-1 is one of the cartridges"},
    Format{"x16crt", "CRT cartridge (Commander X16)", Kind::Cartridge, "crt", "x16", [](Data d, std::uint64_t) {
             return starts(d, "CX16 CARTRIDGE") ? kSignature : kNo; }, kHeader},
    Format{"car", "CAR cartridge (Atari 8-bit)", Kind::Cartridge, "car", "atari800 atari5200", probe<devices::is_car>, kHeader},
    Format{"a52", "Atari 5200 cartridge ROM", Kind::Cartridge, "a52", "atari5200", nullptr, ""},
    Format{"vec", "Vectrex cartridge ROM", Kind::Cartridge, "vec", "vectrex", nullptr, ""},
    Format{"sms", "Master System cartridge ROM", Kind::Cartridge, "sms", "sms", nullptr, ""},
    Format{"gg", "Game Gear cartridge ROM", Kind::Cartridge, "gg", "sms", nullptr, ""},
    Format{"nes", "Famicom / NES cartridge", Kind::Cartridge, "nes", "nes", [](Data d, std::uint64_t) {
             return starts(d, "NES\x1A") ? kSignature : kNo; }, kHeader},
    Format{"fds", "Disk System disk", Kind::Disk, "fds", "nes", [](Data d, std::uint64_t) {
             return starts(d, "FDS\x1A") || starts(d, "*NINTENDO-HVC*", 1) ? kSignature : kNo; }, kHeader},
    Format{"md", "Mega Drive or Pico cartridge", Kind::Cartridge, "md gen", "megadrive pico", [](Data d, std::uint64_t) {
             return starts(d, "SEGA", 0x100) || starts(d, "SEGA", 0x101) || starts(d, "SAMSUNG PICO", 0x100) ? kSignature : kNo; }, kHeader},
    Format{"neogeo", "Neo Geo cartridge", Kind::Cartridge, "neo", "neogeo", [](Data d, std::uint64_t) {
             return starts(d, "NEO\x01", 0) ? kSignature : kNo; }, kHeader},
    Format{"cps", "CPS Changer cartridge", Kind::Cartridge, "cps", "cpschanger", [](Data d, std::uint64_t) {
             return starts(d, "VCPS\x01", 0) ? kSignature : kNo; }, kHeader},
    Format{"vms", "Visual Memory game", Kind::Program, "vms", "vmu", [](Data d, std::uint64_t size) {
             return devices::vmu_file(d, size) == devices::VmuFile::Game ? kContents : kNo; }, "its header holds together"},
    Format{"vmi", "Visual Memory import", Kind::Program, "vmi", "vmu", [](Data d, std::uint64_t size) {
             if (size != 108) {
               return kNo;
             }
             try {
               const devices::VmuVmi vmi = devices::vmu_vmi(d);
               return vmi.resource_name_.empty() ? kNo : kContents;
             } catch (const std::runtime_error&) {
               return kNo;
             } }, "its 108-byte header has a resource name"},
    Format{"vmsdata", "Visual Memory saved game", Kind::Program, "vms", "vmu", [](Data d, std::uint64_t size) {
             return devices::vmu_file(d, size) == devices::VmuFile::Data ? kSignature : kNo; }, "its sum is right"},
    Format{"dci", "Visual Memory file with its directory entry", Kind::Program, "dci", "vmu",
           [](Data d, std::uint64_t size) {
             return devices::vmu_file(d, size) == devices::VmuFile::Entry ? kContents : kNo; }, kHeader},
    Format{"vmuflash", "Visual Memory's flash memory", Kind::Cartridge, "vmu dcm bin", "vmu",
           [](Data d, std::uint64_t size) {
             const auto kind = devices::vmu_file(d, size);
             return kind == devices::VmuFile::Flash || kind == devices::VmuFile::TurnedFlash ? kContents : kNo; },
           "its root block holds together"},
    Format{"psxcard", "PlayStation memory card", Kind::Cartridge, "mcr mcd mc gme mem vgs vmp psm ps ddf srm bin", "psx pockstat",
           [](Data d, std::uint64_t size) {
             return devices::is_whole_card(devices::psx_card_file(d, size)) ? kContents : kNo; },
           "its directory holds together"},
    Format{"psxsave", "PlayStation save, or PocketStation program", Kind::Program, "mcs psx psv bin", "psx pockstat",
           [](Data d, std::uint64_t size) {
             const auto kind = devices::psx_card_file(d, size);
             return kind != devices::PsxCardFile::None && !devices::is_whole_card(kind) ? kContents : kNo; },
           "its title and its size"},
    Format{"megacdbackup", "Mega-CD backup RAM", Kind::Cartridge, "brm crm srm sav ram bin", "megadrive",
           [](Data d, std::uint64_t size) {
             return d.size() == size && size >= devices::kMegaCdMemory && size % devices::kMegaCdMemory == 0 &&
                            devices::is_mega_cd_backup(d)
                        ? kSignature
                        : kNo; },
           "its last block says so"},
    Format{"satbackup", "Saturn backup memory", Kind::Cartridge, "bkr bcr sav srm ram bin", "saturn",
           [](Data d, std::uint64_t) { return devices::is_saturn_backup(d) ? kSignature : kNo; }, kHeader},
    Format{"pcfxbackup", "PC-FX backup memory", Kind::Cartridge, "bmp sav srm bin", "pcfx",
           [](Data d, std::uint64_t) { return starts(d, "\x24\x8A\xDFPCFX") ? kSignature : kNo; }, kHeader},
    Format{"3donvram", "3DO console memory", Kind::Cartridge, "nvram srm sav bin", "threedo",
           [](Data d, std::uint64_t) { return starts(d, "\x01ZZZZZ") ? kSignature : kNo; }, kHeader},
    Format{"viscard", "Tandy VIS memory card", Kind::Cartridge, "nv", "vis", nullptr, ""},
    Format{"satsave", "Saturn save", Kind::Program, "bup", "saturn",
           [](Data d, std::uint64_t) { return starts(d, "Vmem") ? kSignature : kNo; }, kHeader},
    Format{"loopy", "Loopy cartridge", Kind::Cartridge, "bin", "loopy", [](Data d, std::uint64_t) {
             return devices::is_loopy_cartridge(d) ? kContents : kNo; }, kHeader},
    Format{"supracan", "Super A'Can cartridge", Kind::Cartridge, "bin", "supracan", [](Data d, std::uint64_t) {
             return devices::is_super_acan_cartridge(d) ? kContents : kNo; }, kHeader},
    Format{"mangajuku", "Denshi Mangajuku cartridge", Kind::Cartridge, "bin", "mangajuku", [](Data d, std::uint64_t size) {
             return devices::mangajuku_cartridge(d, size) != devices::MangajukuCartridge::None ? kContents : kNo; }, kRomMark},
    Format{"cassvisn", "Cassette Vision cartridge", Kind::Cartridge, "bin", "cassvisn", [](Data d, std::uint64_t size) {
             return devices::is_upd777_image(d, size) ? kContents : kNo; }, kRomMark},
    Format{"j64", "Jaguar cartridge ROM", Kind::Cartridge, "j64", "jaguar", nullptr, ""},
    Format{"jagprogram", "Jaguar program", Kind::Cartridge, "jag cof abs", "jaguar", nullptr, ""},
    Format{"mpk", "Nintendo 64 Controller Pak", Kind::Cartridge, "mpk", "n64", nullptr, ""},
    Format{"z64", "Nintendo 64 Game Pak", Kind::Cartridge, "z64 v64 n64 bin", "n64", [](Data d, std::uint64_t) {
             return devices::n64_header(d).valid() ? kContents : kNo; }, kHeader},
    Format{"sfc", "Super Nintendo cartridge ROM", Kind::Cartridge, "sfc smc swc fig", "snes", nullptr, ""},
    Format{"sufami", "Sufami Turbo cartridge", Kind::Cartridge, "st", "snes", [](Data d, std::uint64_t) {
             return starts(d, "BANDAI SFC-ADX") ? kSignature : kNo; }, kHeader},
    Format{"bs", "Satellaview memory pack", Kind::Cartridge, "bs", "snes", nullptr, ""},
    Format{"smd", "Mega Drive cartridge (Super Magic Drive)", Kind::Cartridge, "smd", "megadrive", nullptr, ""},
    Format{"32x", "32X cartridge", Kind::Cartridge, "32x", "megadrive", nullptr, ""},
    Format{"lnx", "Atari Lynx card", Kind::Cartridge, "lnx", "atarilynx", [](Data d, std::uint64_t) {
             return starts(d, "LYNX", 0) ? kSignature : kNo; }, kHeader},
    Format{"lyx", "Atari Lynx card (the bare ROM)", Kind::Cartridge, "lyx", "atarilynx", nullptr, ""},
    Format{"lynxo", "Atari Lynx program", Kind::Cartridge, "o", "atarilynx", [](Data d, std::uint64_t) {
             return starts(d, "BS93", 6) ? kSignature : kNo; }, kHeader},
    Format{"gb", "Game Boy cartridge", Kind::Cartridge, "gb gbc sgb", "gameboy snes n64", [](Data d, std::uint64_t) {
             return starts(d, "\xCE\xED\x66\x66\xCC\x0D", 0x104) ? kSignature : kNo; }, kHeader},
    Format{"gba", "Game Boy Advance cartridge", Kind::Cartridge, "gba agb bin", "gba", [](Data d, std::uint64_t) {
             return devices::is_gba_cartridge(d) ? kContents : kNo; }, kHeader},
    Format{"vb", "Virtual Boy cartridge", Kind::Cartridge, "vb vboy", "vboy", nullptr, ""},
    Format{"ws", "WonderSwan cartridge", Kind::Cartridge, "ws wsc", "wonderswan", nullptr, ""},
    Format{"ngp", "Neo Geo Pocket cartridge", Kind::Cartridge, "ngp ngc ngpc", "ngp", nullptr, ""},
    Format{"tgc", "Game.com cartridge", Kind::Cartridge, "tgc", "gamecom", nullptr, ""},
    Format{"a78", "Atari 7800 cartridge ROM", Kind::Cartridge, "a78", "atari7800", nullptr, ""},
    Format{"cpr", "CPR cartridge (Amstrad Plus)", Kind::Cartridge, "cpr", "amstradcpc", probe<devices::is_cpr>, kHeader},
    Format{"opk", "Psion Datapak (Organiser II)", Kind::Cartridge, "opk", "psion2", [](Data d, std::uint64_t) {
             return starts(d, "OPK") ? kSignature : kNo; }, kHeader},
    Format{"op1", "Psion Datapak (Organiser I)", Kind::Cartridge, "op1", "psion2", nullptr, ""},
    Format{"psionssd", "Solid State Disk (Psion Series 3)", Kind::Disk, "bin rom", "psion3", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kLeast = 0x8000;
             return size >= kLeast && std::has_single_bit(size) && starts(d, "\xA5\xF1") ? kContents : kNo; },
           "it starts with the mark of a flash disk"},
    Format{"dck", "DCK cartridge (Timex 2068)", Kind::Cartridge, "dck", "zxspectrum", whole<dck, kContents>,
           "its banks add up to its size"},
    Format{"jrc", "JRC cartridge (IBM PCjr)", Kind::Cartridge, "jrc", "ibmpc", probe<devices::is_jr_cartridge>, kHeader},
    Format{"rpk", "RPK command module (TI-99/4A)", Kind::Cartridge, "rpk", "ti99", whole<devices::is_rpk, kSignature>,
           "it is a zip with a cartridge's layout"},
    Format{"stc", "STC cartridge (Atari ST)", Kind::Cartridge, "stc", "atarist atari030 falcon030", [](Data d, std::uint64_t size) {
             return size == 131076 && starts(d, std::string_view("\0\0\0\0", 4)) ? kSize : kNo; }, kBySize},
    Format{"nabu", "NABU network program", Kind::Program, "nabu pak", "nabu", nullptr, ""},
    Format{"nabucycle", "NABU network programs (zipped)", Kind::Program, "npz", "nabu", nullptr, ""},
    Format{"nabuhdd", "Hard disk image (NABU)", Kind::HardDisk, "hdd", "nabu", nullptr, ""},
    // ---- ROMs with a mark of their own
    Format{"msxrom", "MSX cartridge ROM", Kind::Cartridge, "rom mx1 mx2 bin", "msx", whole<is_msx_rom, kContents>, kRomMark},
    Format{"gamatecart", "Gamate cartridge", Kind::Cartridge, "bin", "gamate", probe<is_gamate_rom, kContents>, kRomMark},
    Format{"colrom", "ColecoVision cartridge ROM", Kind::Cartridge, "col rom bin", "coleco", whole<is_coleco_rom, kContents>, kRomMark},
    Format{"cbmrom", "Commodore cartridge ROM", Kind::Cartridge, "bin rom prg crt a0 e0", "c64 c128 c65 vic20", whole<is_cbm_rom, kContents>, kRomMark},
    Format{"bbcrom", "Acorn sideways ROM", Kind::Cartridge, "rom bin", "bbcmicro electron", whole<is_acorn_rom, kContents>, kRomMark},
    Format{"qlrom", "QL cartridge ROM", Kind::Cartridge, "rom bin", "ql", whole<is_ql_rom, kContents>, kRomMark},
    Format{"segaaicard", "Sega AI Card", Kind::Cartridge, "bin rom", "segaai", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kStep = 0x8000;
             return size >= 3 * kStep && size <= 8 * kStep && size % kStep == 0 &&
                            starts(d, std::string_view("\0\0\x55\xAA", 4)) ? kContents : kNo; }, kRomMark},
    Format{"cpcrom", "Amstrad CPC expansion ROM", Kind::Cartridge, "rom", "amstradcpc", cpc_rom, kRomMark},
    Format{"ti99rom", "TI-99/4A command module ROM", Kind::Cartridge, "g c d", "ti99", nullptr, ""},
    Format{"rom", "ROM, or plain memory", Kind::Cartridge, "rom bin int itv ramdisk crt a26 chf st2 cv sg col ccc dgn mx1 mx2 m5 m7 a0 b0 e0 20 40 60 70 f128 pac rmm edd bx epr 63 z26 z25 z24 z12 z13 z14 z15 mvc vsm sag", "",
           nullptr, ""},
    Format{"px8capsule", "Epson ROM capsule (PX-8, PX-4)", Kind::Cartridge, "rom bin", "px8 px4", [](Data d, std::uint64_t) {
             constexpr std::size_t kSecondHalf = 0x4000;
             return starts(d, "\xE5\x37") || starts(d, "\xE5\x37", kSecondHalf) ? kSignature : kNo; }, kRomMark},
    Format{"nc100prg", "NC100 program on a memory card", Kind::Cartridge, "rom bin crd", "nc100", [](Data d, std::uint64_t) {
             constexpr std::size_t kMark = 0x200;
             return starts(d, "NC100PRG", kMark) ? kSignature : kNo; }, kRomMark},
    Format{"crd", "Memory card (NC100)", Kind::Cartridge, "crd", "nc100", nullptr, ""},
    // ---- snapshots
    Format{"z80", "Z80 snapshot (ZX Spectrum)", Kind::Snapshot, "z80", "zxspectrum", whole<devices::zx::is_z80, kContents>,
           "its blocks add up to its size"},
    Format{"sna", "SNA snapshot (ZX Spectrum)", Kind::Snapshot, "sna", "zxspectrum", whole<devices::zx::is_sna, kContents>,
           "its size and its registers fit"},
    Format{"szx", "SZX snapshot (ZX Spectrum)", Kind::Snapshot, "szx", "zxspectrum", probe<devices::zx::is_szx>, kHeader},
    Format{"scr", "SCR screen (ZX Spectrum)", Kind::Snapshot, "scr", "zxspectrum", sized<6912, 6976>, kBySize},
    Format{"zx81col", "COL colours for a game (ZX81)", Kind::Snapshot, "col", "zx81", probe<zx81_colours>, kHeader},
    Format{"zx81chr", "CHR characters for a game (ZX81)", Kind::Snapshot, "chr", "zx81", probe<zx81_characters>, kHeader},
    Format{"rzx", "RZX recording (ZX Spectrum)", Kind::Snapshot, "rzx", "zxspectrum", probe<devices::zx::is_rzx>, kHeader},
    Format{"cpcsna", "SNA snapshot (Amstrad CPC)", Kind::Snapshot, "sna", "amstradcpc", probe<devices::is_cpc_snapshot>, kHeader},
    Format{"ace", "ACE snapshot (Jupiter Ace)", Kind::Snapshot, "ace", "jupace", whole<ace_snapshot, kContents>,
           "it unpacks to the Ace's memory"},
    Format{"spg", "SPG program (ZX Evolution, TS-Configuration)", Kind::Snapshot, "spg", "tsconf", probe<devices::is_spg>, kHeader},
    Format{"nex", "NEX program (ZX Spectrum Next)", Kind::Snapshot, "nex", "specnext", probe<devices::is_nex>, kHeader},
    Format{"gal", "GAL snapshot (Galaksija)", Kind::Snapshot, "gal", "galaksija", whole<devices::is_galaksija_snapshot>, kBySize},
    Format{"snp", "SNP snapshot (Exidy Sorcerer)", Kind::Snapshot, "snp", "sorcerer", whole<devices::is_sorcerer_snapshot>, kBySize},
    Format{"nas", "NAS memory as text (Nascom)", Kind::Snapshot, "nas", "nascom", whole<nascom_text, kContents>,
           "it is lines of addresses and bytes"},
    Format{"nascomchr", "CHR character set (Nascom)", Kind::Snapshot, "chr", "nascom",
           [](Data d, std::uint64_t) { return d.size() == 2048 || d.size() == 4096 ? kSize : kNo; }, kBySize},
    Format{"m65", "M65, DMP snapshot (Microtan 65)", Kind::Snapshot, "m65 dmp", "microtan", whole<devices::is_microtan_snapshot>, kBySize},
    Format{"pss", "PSS snapshot (Primo)", Kind::Snapshot, "pss", "primo", [](Data d, std::uint64_t) {
             return starts(d, "PS01") ? kSignature : kNo; }, kHeader},
    // ---- programs
    Format{"vz", "VZ program (VTech Laser, VZ)", Kind::Program, "vz", "vtech", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::is_vz(d) &&
                            (starts(d, "VZF") || starts(d, std::string_view("  \0\0", 4))) ? kSignature : kNo; }, kHeader},
    Format{"bac", "BAC program (Luxor ABC)", Kind::Program, "bac", "abc80 abc800", nullptr, ""},
    Format{"pp", "PP program (Primo)", Kind::Program, "pp", "primo", nullptr, ""},
    Format{"hx20asc", "HX-20 program as text", Kind::Program, "asc", "hx20", nullptr, ""},
    Format{"apple1snp", "SNP memory (Apple 1)", Kind::Program, "snp", "apple1", probe<devices::is_apple1_snapshot>, kHeader},
    Format{"apple1hex", "Monitor text (Apple 1)", Kind::Program, "txt mon hex", "apple1", whole<apple1_text, kContents>,
           "it is what the monitor is given: addresses and bytes"},
    Format{"m100prg", "Model 100, M10 or PC-8201 program or text", Kind::Program, "ba co do", "m100", nullptr, ""},
    Format{"z88file", "File for the Z88 by its serial port", Kind::Program, "txt bas pdd pd cli", "z88 m100 nc100", nullptr, ""},
    Format{"pc1500txt", "BASIC listing (PC-1500)", Kind::Program, "bas txt", "pc1500", nullptr, "typed in as the machine starts"},
    Format{"vectorprg", "Vector-06C program", Kind::Program, "r0m vec", "vector06", nullptr, ""},
    Format{"bkbin", "BIN program (Elektronika BK)", Kind::Program, "bin", "bk", [](Data d, std::uint64_t size) {
             constexpr std::uint64_t kLongestTail = 512; // of the last sector it was read from
             if (d.size() < 4) {
               return kNo;
             }
             const int address = d[0] | (d[1] << 8);
             const auto length = static_cast<std::uint64_t>(d[2] | (d[3] << 8));
             const bool fits = length != 0 && size >= length + 4 && size - length - 4 < kLongestTail;
             return fits && address >= 0200 && address <= 01000 && address % 2 == 0 ? kContents : kNo; },
           "its header fits its size"},
    Format{"ondratap", "TAP (Ondra)", Kind::Tape, "tap", "ondra", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::read_ondra_tap_files(d) ? kContents : kNo; },
           "its blocks' sums are right"},
    Format{"ondrabin", "BIN (Ondra)", Kind::Tape, "bin", "ondra", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::read_ondra_program(d) ? kContents : kNo; },
           "its pieces fill it"},
    // (an MSX keeps its programs in the same way, and nothing in one says whose it is)
    Format{"a5105bas", "BAS program (A 5105, MSX)", Kind::Tape, "bas", "a5105", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::a5105_program_length(d) ? kSize : kNo; }, "its lines lead to its end"},
    Format{"iq151hex", "Machine code as text (IQ 151)", Kind::Tape, "hex mon", "iq151", [](Data d, std::uint64_t size) {
             constexpr std::size_t kLongRecord = 64; // others' Intel hex has shorter lines
             const auto code = d.size() == size ? devices::read_iq151_code(d) : std::nullopt;
             return !code ? kNo : code->longest_record >= kLongRecord ? kContents : kSize; },
           "it is Intel hex"},
    Format{"iq151text", "BASIC as text (IQ 151)", Kind::Tape, "bas txt mon", "iq151", nullptr, ""},
    Format{"microtanhex", "HEX program (Microtan 65)", Kind::Program, "hex", "microtan", whole<microtan_text, kContents>,
           "it is addresses and bytes as text"},
    Format{"rc2014hex", "HEX program (RC2014)", Kind::Program, "hex", "rc2014", whole<intel_hex>,
            "its records are Intel HEX"},
    Format{"rc2014bas", "BASIC as text (RC2014)", Kind::Program, "bas", "rc2014", nullptr, ""},
    Format{"altairhex", "HEX program (Altair, IMSAI)", Kind::Program, "hex", "altair", whole<intel_hex>,
           "it is in Intel's hexadecimal format"},
    Format{"xex", "Atari 8-bit program", Kind::Program, "xex com exe obx", "atari800", whole<atari_program, kContents>,
           "it is an Atari DOS program's segments"},
    Format{"headersave", "Headersave program (Z 1013)", Kind::Program, "z80 z13 tap", "z1013", headersave,
           "it has Headersave's marks"},
    Format{"super80ql", "QL program (Super-80)", Kind::Program, "ql bin", "super80", super80, "its header fits its size"},
    Format{"trs80cmd", "/CMD program (TRS-80)", Kind::Program, "cmd", "trs80", trs80_cmd, "its loader's records add up to its size"},
    Format{"atm", "ATM program (Atom)", Kind::Program, "atm tap", "atom", whole<atm, kContents>, "its header fits its size"},
    Format{"solosent", "ENT program (Sol-20)", Kind::Program, "ent", "sol20", [](Data d, std::uint64_t size) {
             return d.size() == size && devices::read_solos_ent(d) ? kContents : kNo; }, "it is SOLOS's ENTER and bytes in hexadecimal"},
    Format{"mtxrun", "RUN program (Memotech MTX)", Kind::Program, "run", "mtx", whole<mtx_run>, kBySize},
    Format{"ordos", "ORDOS program (Orion-128)", Kind::Program, "bru ord ori rko", "orion128", whole<ordos>, "its header fits its size"},
    Format{"amsdos", "AMSDOS file (Amstrad CPC)", Kind::Program, "bas bin", "amstradcpc", probe<devices::amsdos_has_header, kContents>,
           "its AMSDOS header's checksum is right"},
    Format{"psxexe", "PlayStation program", Kind::Program, "exe psexe cpe", "psx", [](Data d, std::uint64_t size) {
             return (size >= 2048 && starts(d, "PS-X EXE")) || starts(d, "CPE\x01") ? kSignature : kNo; }, kHeader},
    Format{"hunk", "Amiga program", Kind::Program, "exe", "amiga", [](Data d, std::uint64_t) {
             return starts(d, std::string_view("\0\0\3\xF3", 4)) && d.size() > 24 ? kSignature : kNo; }, kHeader},
    Format{"stprg", "Atari ST program", Kind::Program, "prg tos ttp app", "atarist atari030 falcon030", [](Data d, std::uint64_t size) {
             // a program has code; a Commodore PRG loaded at 1A60h begins alike
             return d.size() >= 28 && d[0] == 0x60 && d[1] == 0x1A && be32(d, 2) != 0 &&
                            std::uint64_t{28} + be32(d, 2) + be32(d, 6) + be32(d, 14) <= size ? kSignature : kNo; }, kHeader},
    Format{"sprinterexe", "Sprinter program", Kind::Program, "exe", "sprinter", probe<devices::is_sprinter_exe>, kHeader},
    Format{"osilod", "LOD program (Ohio Scientific)", Kind::Program, "lod", "osi", probe<osi_text, kContents>,
           "it is what is typed to the monitor"},
    Format{"comx", "COMX program (COMX-35)", Kind::Program, "comx", "comx35", probe<comx_program<devices::kComxFormat>>, kHeader},
    Format{"pecom", "PECOM program (Pecom 32, 64)", Kind::Program, "pecom", "pecom",
           probe<comx_program<devices::kPecomFormat>>, kHeader},
    Format{"tmc600", "TMC600 program (TMC-600)", Kind::Program, "tmc600", "tmc600",
           probe<comx_program<devices::kTmc600Format>>, kHeader},
    Format{"chip8", "CHIP-8 program", Kind::Program, "ch8 c8 c8x", "vip telmac elf2 dream6800", nullptr, ""},
    Format{"srecord", "Motorola S-records (Altair 680)", Kind::Program, "s19", "altair680", nullptr, ""},
    Format{"cosmac", "CDP1802 program", Kind::Program, "hex ram cos", "vip elf2 telmac comx35 pecom tmc600", nullptr, ""},
    Format{"prg", "PRG program (Commodore, or 6502 BASIC on the CERBERUS)", Kind::Program, "prg", "c64 c128 vic20 c16 pet cbm2 x16 kim1 sym1 aim65 c65 mega65 cerberus", nullptr, ""},
    Format{"agonbin", "MOS program (Agon Light)", Kind::Program, "bin", "agon", [](Data d, std::uint64_t) {
             return d.size() > 0x44 && starts(d.subspan(0x40), "MOS") && d[0x43] == 0 && d[0x44] <= 1 ? kSignature : kNo; },
           kHeader},
    Format{"agonbas", "BBC BASIC program (Agon Light, CERBERUS)", Kind::Program, "bas bbc", "agon cerberus", nullptr, ""},
    Format{"exos", "program (Enterprise)", Kind::Program, "com bas", "enterprise",
           [](Data d, std::uint64_t size) {
             return d.size() > 16 && d[0] == 0 && (d[1] == 4 || d[1] == 5) && (d[2] | d[3]) != 0 && d[2] + d[3] * 256U + 16 <= size
                        ? kSignature
                        : kNo;
           },
           kHeader},
    Format{"neo", "program (Neo6502)", Kind::Program, "neo", "neo6502",
           [](Data d, std::uint64_t) { return starts(d, "\x03NEO") ? kSignature : kNo; }, kHeader},
    Format{"neobas", "BASIC program (Neo6502)", Kind::Program, "bas", "neo6502", nullptr, ""},
    Format{"cx16", "program (Commander X16)", Kind::Program, "cx16 x16", "x16", nullptr, ""},
    Format{"aqx", "program (Aquarius+)", Kind::Program, "aqx", "aquariusplus", nullptr, ""},
    Format{"baq", "plusBASIC program (Aquarius+)", Kind::Program, "baq", "aquariusplus", nullptr, ""},
    Format{"basl", "BASLOAD source (Commander X16)", Kind::Program, "basl", "x16", nullptr, ""},
    Format{"kim", "KIM tape file (KIM-1, SYM-1, AIM 65)", Kind::Program, "kim", "kim1 sym1 aim65",
           probe<devices::is_kim_tape>, kHeader},
    Format{"boardtext", "Memory as text (single-board computers)", Kind::Program, "hex ptp txt",
           "kim1 sym1 aim65 tec1 pmi80 lc80 mpf1 mpf1p mk14 instructor50 et3400", nullptr, ""},
    // One byte says so, and an address that fits: other files can have those too.
    Format{"instructorpgm", "PGM program (Instructor 50)", Kind::Program, "pgm", "instructor50",
           [](Data d, std::uint64_t size) {
             return size >= 0x100 && size <= 0x8000 && d.size() >= 3 && d[0] == 0xC5 &&
                            std::uint64_t{d[1]} * 256 + d[2] < size ? kSize : kNo; }, kBySize},
    Format{"tvgcprogram", "Program (TV Games Computer)", Kind::Program, "tvc", "tvgc vc4000",
           [](Data d, std::uint64_t size) {
             return size > 5 && size <= 0x1800 && d.size() >= 2 && d[0] == 2 && d[1] >= 0x08 && d[1] < 0x20 ? kSize : kNo;
           }, kBySize},
    Format{"microbee", "Microbee program", Kind::Program, "bee com mwb", "microbee", nullptr, ""},
    Format{"rc2014com", "CP/M program (RC2014 made card)", Kind::Program, "com", "rc2014", nullptr, ""},
    Format{"huskyfile", "File for a Husky by its serial port", Kind::Program, "hba com bas txt hex dat", "husky", nullptr, ""},
    // ---- music
    Format{"ay", "AY music (ZX Spectrum, Amstrad CPC)", Kind::Music, "ay", "jukebox", [](Data d, std::uint64_t) {
             return starts(d, "ZXAYEMUL") ? kSignature : kNo; }, kHeader},
    Format{"sid", "SID music (C64)", Kind::Music, "sid", "jukebox", probe<devices::sid::looks_like_sid>, kHeader},
    Format{"vgm", "VGM music", Kind::Music, "vgm vgz", "jukebox", [](Data d, std::uint64_t) {
             return starts(d, "Vgm ") ? kSignature : kNo; }, kHeader},
    Format{"pt3", "ProTracker 3 module", Kind::Music, "pt3", "jukebox", [](Data d, std::uint64_t) {
             return d.size() >= 202 && (starts(d, "ProTracker 3.") || starts(d, "Vortex Tracker II")) ? kSignature : kNo; }, kHeader},
    Format{"etracker", "E-Tracker module (SAM Coupé)", Kind::Music, "etc cop m sng", "jukebox",
           probe<devices::ay::looks_like_etracker>, kHeader},
    Format{"pt2", "ProTracker 2 module", Kind::Music, "pt2", "jukebox", nullptr, ""},
    Format{"stcmusic", "Sound Tracker module", Kind::Music, "stc", "jukebox", nullptr, ""},
    // ---- archives
    Format{"lha", "LHA archive", Kind::Archive, "lha lzh lzs", "", [](Data d, std::uint64_t) {
             return devices::is_lha(d) && d[20] <= 3 ? kSignature : kNo; }, kHeader},
    Format{"zip", "zip archive", Kind::Archive, "zip", "", [](Data d, std::uint64_t) {
             return starts(d, "PK\3\4") ? kSignature : kNo; }, kHeader},
    Format{"7z", "7z archive", Kind::Archive, "7z", "", [](Data d, std::uint64_t) {
             return starts(d, "7z\xBC\xAF\x27\x1C") ? kSignature : kNo; }, kHeader},
    Format{"rar", "RAR archive", Kind::Archive, "rar", "", [](Data d, std::uint64_t) {
             return starts(d, "Rar!\x1A\7") ? kSignature : kNo; }, kHeader},
    // (by its name alone: packed disks of machines with formats of their own, .adz and .sad, begin alike)
    Format{"aiff", "AIFF sound, which a tape machine gets as a WAV", Kind::Archive, "aif aiff aifc", "",
           [](Data d, std::uint64_t) {
             return starts(d, "FORM") && (starts(d, "AIFF", 8) || starts(d, "AIFC", 8)) ? kSignature : kNo; },
           kHeader},
    Format{"gz", "file packed by gzip, bzip2 or xz", Kind::Archive, "gz tgz bz2 xz", "", nullptr, ""},
});

std::string lower_extension(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string e(dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1));
  std::ranges::transform(e, e.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return e;
}

bool has_word(std::string_view words, std::string_view word) {
  for (std::size_t at = 0; !word.empty() && at <= words.size();) {
    const auto end = std::min(words.find(' ', at), words.size());
    if (words.substr(at, end - at) == word) {
      return true;
    }
    at = end + 1;
  }
  return false;
}

} // namespace

std::string_view kind_name(Kind kind) {
  switch (kind) {
  case Kind::Disk: return "disk";
  case Kind::HardDisk: return "hard disk";
  case Kind::Cd: return "CD";
  case Kind::Tape: return "tape";
  case Kind::QuickDisk: return "Quick Disk";
  case Kind::Cartridge: return "cartridge or ROM";
  case Kind::Snapshot: return "snapshot";
  case Kind::Program: return "program";
  case Kind::Music: return "music";
  case Kind::Archive: return "archive";
  }
  return "";
}

std::span<const Format> formats() { return kFormats; }

const Format* find_format(std::string_view id) {
  const auto it = std::ranges::find(kFormats, id, &Format::id);
  return it != kFormats.end() ? &*it : nullptr;
}

std::vector<Match> identify(std::span<const std::uint8_t> data, std::uint64_t size, std::string_view name) {
  const auto extension = lower_extension(name);
  struct Scored {
    Match match;
    bool named;
  };
  std::vector<Scored> found;
  for (const auto& f : kFormats) {
    const bool named = has_word(f.extensions, extension);
    // a new Spectrum tape is a file with nothing in it: no other machine's tape begins so
    const bool by_name = f.probe == nullptr || (size == 0 && f.id == "tap");
    const int sure = !by_name ? f.probe(data, size) : named ? static_cast<int>(Certainty::Name) : kNo;
    if (sure < 0) {
      continue;
    }
    auto certainty = static_cast<Certainty>(sure);
    std::string reason(certainty == Certainty::Name ? std::string_view("only its name says so") : f.reason);
    if (certainty == Certainty::Size) {
      reason += named ? ", and so does its name" : ", but its name doesn't";
      certainty = named ? Certainty::Size : Certainty::Possible;
    }
    found.push_back({{&f, certainty, std::move(reason)}, named});
  }
  std::ranges::stable_sort(found, [](const Scored& a, const Scored& b) {
    return std::pair(a.match.certainty, a.named) > std::pair(b.match.certainty, b.named);
  });
  std::vector<Match> out;
  for (auto& f : found) {
    out.push_back(std::move(f.match));
  }
  return out;
}

} // namespace vitrine::media
