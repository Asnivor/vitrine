// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MSX1, Vitrine's own. Written from the standard's documentation: the MSX Technical Data Book (ASCII, 1984), the
// MSX Red Book, and the MSX community's references (the MSX Assembly Page, the MSX Resource Center's wiki) for the
// slots, the PPI, the PSG's ports, the cassette interface and the cartridges. The BIOS's own code was read for its
// tape routines. See docs/msx.md.
//
// The machine: a Z80A at 3.58 MHz (the 21.477 MHz master clock / 6) with one wait state on every M1 cycle; a
// TMS9918A (60 Hz) or TMS9929A (50 Hz) on the master clock / 4, with 16K of VRAM, its interrupt on the Z80's
// /INT; an AY-3-8910 (the PSG) on the CPU clock / 2, its port A reading the joysticks and the cassette, its port
// B driving the joysticks' pins; an 8255 PPI: port A the primary slot register, port B the keyboard's columns,
// port C the keyboard's row, the cassette motor and output, the CAPS light and the key click. Four primary slots:
// 0 the BIOS and BASIC (32K at &0000), 1 and 2 the cartridge slots, 3 the RAM (at the top of the 64K).

#include "cores/msx/msx.h"

#include "common/hash.h"
#include "cores/msx/cartridge.h"
#include "cores/msx/disk.h"
#include "cores/msx/keyboard.h"
#include "cores/msx/turbor.h"
#include "devices/cpu/r800/r800.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/msx_mouse/msx_mouse.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/rtc/rp5c01/rp5c01.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ym2413/ym2413.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "devices/video/v9938/v9938.h"
#include "emu/media_queue.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Tms9918;
using msx::Cartridge;
using msx::Mapper;

// ---- clocks: the 21.477272 MHz master (6 x the NTSC colour subcarrier) / 6 for the CPU, / 4 for the VDP's dots ----
constexpr std::uint64_t kMasterNum = 236'250'000, kMasterDen = 11; // 21.4772727... MHz
constexpr double kCpuHzExact = 236'250'000.0 / 11.0 / 6.0;         // 3.579545 MHz
constexpr int kCpuHz = 3'579'545;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; } // the first cycle at or after

constexpr std::size_t kPage = 0x2000; // the memory map's granule: 8K

enum class Region { Europe, Usa, Japan };

// What sits in a slot's page.
enum class Dev : std::uint8_t { Empty, Bios, Logo, SubRom, Kanji, Ram, Cart0, Cart1, DiskRom, Music, Option, Firmware };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The MSX1 of a region: Europe (50 Hz, the international or a European keyboard; Sony's "
               "HB-75P BIOS by default, or Philips's VG-8020 and the like), USA (60 Hz; Yamaha's CX5MU) or Japan (60 "
               "Hz, the JIS keyboard with kana; National's CF-2700 and its siblings). An MSX2 (the V9938, a memory "
               "mapper and a clock; Philips's NMS 8245 and Sony's HB-F1XD with a disk drive, Panasonic's FS-A1 "
               "without) or an MSX2+ (the V9958 and kanji; Panasonic's FS-A1WX and Sony's HB-F1XV, both with a disk "
               "drive), each with its own ROMs from the firmware manager, or C-BIOS's free MSX2 and MSX2+ BIOS. Or an "
               "MSX turbo R (Panasonic's FS-A1ST and FS-A1GT: the fast R800 processor beside the Z80, FM music and "
               "sampled sound).",
               "Europe",
               {{"Europe", "MSX1 (Europe)"},
                {"USA", "MSX1 (USA)"},
                {"Japan", "MSX1 (Japan)"},
                {"NMS8245", "Philips NMS 8245 (MSX2)"},
                {"HBF1XD", "Sony HB-F1XD (MSX2)"},
                {"FSA1", "Panasonic FS-A1 (MSX2)"},
                {"CBIOS2EU", "C-BIOS MSX2 (Europe)"},
                {"CBIOS2JP", "C-BIOS MSX2 (Japan)"},
                {"FSA1WX", "Panasonic FS-A1WX (MSX2+)"},
                {"HBF1XV", "Sony HB-F1XV (MSX2+)"},
                {"CBIOS2P", "C-BIOS MSX2+"},
                {"FSA1ST", "Panasonic FS-A1ST (MSX turbo R)"},
                {"FSA1GT", "Panasonic FS-A1GT (MSX turbo R)"}});
    s.add_enum("mapper_ram", "MSX2 memory",
               "The MSX2's memory mapper: RAM in 16K segments, one chosen for each quarter of the address space "
               "by ports &FC-&FF. The machines had 64K or 128K; the larger sizes are expansion cartridges' worth. An "
               "MSX turbo R never has less than its own 256K (FS-A1ST) or 512K (FS-A1GT).",
               "128",
               {{"64", "64K"},
                {"128", "128K"},
                {"256", "256K"},
                {"512", "512K"},
                {"1024", "1 MB"},
                {"2048", "2 MB"},
                {"4096", "4 MB"}});
    s.add_string("rtc_start", "MSX2 clock",
                 "The date and time the MSX2's clock starts at, as YYYY-MM-DD HH:MM:SS (1980 to 2079). It counts "
                 "emulated time from there, never the computer's, so a run repeats.",
                 "1990-01-01 00:00:00");
    s.add_enum("bios", "BIOS",
               "The machine's own BIOS and MSX BASIC (the model's, from the firmware manager), or C-BIOS, a free BIOS "
               "shipped with Vitrine that starts cartridges but has no BASIC, so it can't load tapes. Automatic: the "
               "model's, else C-BIOS.",
               "Automatic", {{"Automatic", "Automatic"}, {"Original", "The model's own"}, {"CBIOS", "C-BIOS"}});
    s.add_enum("ram", "MSX1 memory", "The RAM fitted (slot 3, at the top of the address space).", "64",
               {{"16", "16K"}, {"32", "32K"}, {"64", "64K"}});
    s.add_enum("video", "Video standard",
               "PAL (50 Hz: an MSX1's TMS9929A) or NTSC (60 Hz: the TMS9918A); an MSX2's V9938 does either. "
               "Automatic: as the BIOS says (its byte at &002B, which each maker set for the country).",
               "Automatic",
               {{"Automatic", "Automatic (the BIOS's)"}, {"PAL", "PAL (50 Hz)"}, {"NTSC", "NTSC (60 Hz)"}});
    s.add_enum("psg", "Sound chip",
               "The PSG: General Instrument's AY-3-8910, or Yamaha's YM2149, which many later machines have (its "
               "volume steps are finer).",
               "AY-3-8910", {{"AY-3-8910", "AY-3-8910"}, {"YM2149", "YM2149"}});
    const std::vector<SettingOption> mappers = {
        {"Automatic", "Automatic (guessed from the ROM)"},
        {"Plain", "Plain ROM (up to 64K)"},
        {"Konami", "Konami (no SCC)"},
        {"KonamiSCC", "Konami with SCC"},
        {"KonamiSoundSnatcher", "Konami Sound Cartridge (Snatcher)"},
        {"KonamiSoundSdSnatcher", "Konami Sound Cartridge (SD Snatcher)"},
        {"ASCII8", "ASCII 8K"},
        {"ASCII16", "ASCII 16K"},
        {"ASCII8SRAM", "ASCII 8K with 8K SRAM"},
        {"ASCII8SRAM32", "ASCII 8K with 32K SRAM (Koei)"},
        {"ASCII16SRAM", "ASCII 16K with SRAM"},
        {"RType", "R-Type"},
        {"CrossBlaim", "Cross Blaim"},
        {"HarryFox", "Harry Fox"},
        {"FMPAC", "FM-PAC"},
    };
    s.add_enum("cart1_mapper", "Cartridge slot 1 mapper",
               "How the cartridge in slot 1 switches its banks. Automatic guesses from the ROM (its writes to the "
               "mappers' registers), which is right for most; pick one for a cartridge it gets wrong.",
               "Automatic", mappers);
    s.add_enum("cart2_mapper", "Cartridge slot 2 mapper", "The same for the cartridge in slot 2.", "Automatic",
               mappers);
    s.add_enum("fm_pac", "FM-PAC",
               "Panasoft's FM music cartridge (MSX-MUSIC, a YM2413), in slot 2 while nothing else is there: many disk "
               "games for the MSX2 play their music on it if they find it. Its 8K of battery memory keeps some games' "
               "positions. The MSX2+ and MSX turbo R have the chip built in. It needs the cartridge's ROM (msx.fmpac).",
               "None", {{"None", "None"}, {"Slot2", "In cartridge slot 2"}});
    s.add_enum(
        "mouse", "Mouse",
        "A mouse in a joystick port, in the joystick's place. MSX2 desktops and drawing programs use one, most of "
        "them in port 1; some look in both.",
        "None", {{"None", "None"}, {"Port1", "In port 1"}, {"Port2", "In port 2"}});
    s.add_enum("vdp_timing", "MSX1 VDP access timing",
               "How the video chip serves the CPU's VRAM reads and writes. Real: at its own access slots, so a program "
               "that writes faster than the chip allows loses bytes, as on the machine. Ideal: every access at once.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the BIOS turns the cassette's motor on and off (the PPI's port C).", true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the BIOS's tape routines wait for the signal's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_bool("flash_load", "Flash loading",
               "The BIOS's tape routines (TAPION and TAPIN) take each block's bytes straight from a CAS or TSX file "
               "without playing it. Off, the tape plays as on the machine.",
               false);
    s.add_enum(
        "disk_drives", "Disk drives",
        "A disk drive interface (Sony's and Philips's: a WD2793, its disk ROM in slot 3-3 with the RAM in 3-2) "
        "and its 3.5\" drives, which MSX-DOS and Disk BASIC boot from. It needs the disk ROM (msx.disk); without "
        "it the machine has no drives, and says so. None: a machine without (all its memory free for tapes).",
        "1", {{"None", "None"}, {"1", "One"}, {"2", "Two"}});
    s.add_enum(
         "disk_interface", "Disk interface",
         "Where the disk drives' interface is. Built in: inside the machine, beside its memory, as Philips's have "
         "it. Cartridge slot 2: a drive bought separately, on a machine whose memory is in a slot of its own; a "
         "few loaders (Hype) need that. Slot 2 then takes no cartridge.",
         "BuiltIn", {{"BuiltIn", "Built in"}, {"Slot2", "Cartridge slot 2"}})
        .for_models({"Europe", "USA", "Japan"});
    s.add_bool("printer", "Printer",
               "A printer on the printer port, printing to a file (the GUI keeps each print job in "
               "userdata/printer). Without it the port reads as busy.",
               false);
    s.add_bool("firmware_switch", "Built-in programs",
               "The switch over the MSX turbo R's keyboard: on, the machine starts its built-in programs (the "
               "FS-A1ST's word processor and desktop, the FS-A1GT's MSX-View); off, disks and MSX BASIC.",
               false)
        .for_models({"FSA1ST", "FSA1GT"});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The VDP's colours: from TI's data manual's levels, MEMU's, or black and white (the luminance).",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_enum("signal", "Signal",
               "The picture as the VDP's colours (clean), or as a TV shows the composite signal (its luminance and "
               "colour on the subcarrier, decoded through the TV's filters: colour smears a little and fine detail "
               "fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
    s.add_enum("display", "Monitor or TV",
               "The set drawn round the picture: a TV, as most MSX computers were plugged into, or the Philips "
               "colour monitor Philips' MSX computers were sold with in Europe.",
               "TV", {{"TV", "TV"}, {"Monitor", "Philips monitor"}});
    s.add_int("psg_volume", "PSG volume", "The PSG's volume.", 75, 0, 100);
    s.add_int("scc_volume", "SCC volume", "The volume of a Konami cartridge's SCC.", 75, 0, 100);
    s.add_int("click_volume", "Key click volume", "The keyboard's click (the PPI's port C bit 7).", 50, 0, 100);
    s.add_int("fm_volume", "FM volume", "The volume of MSX-MUSIC: the YM2413 of an MSX2+, an MSX turbo R or an FM-PAC.",
              75, 0, 100);
    s.add_int("pcm_volume", "PCM volume", "The volume of the MSX turbo R's sampled sound.", 75, 0, 100)
        .for_models({"FSA1ST", "FSA1GT"});
    emu::add_midi_module_settings(s, {"FSA1GT"});
    s.add_bool("record_midi", "Record MIDI out",
               "Keep what the FS-A1GT sends out of its MIDI port as a MIDI file (in userdata/midi).", false)
        .for_models({"FSA1GT"});
    return s;
  }();
  return schema;
}

Region region_of(const std::string& v) {
  return v == "USA" ? Region::Usa : v == "Japan" ? Region::Japan : Region::Europe;
}

// The firmware each region's BIOS comes from.
const char* bios_id(Region r) {
  switch (r) {
  case Region::Usa:
    return "msx.bios_us";
  case Region::Japan:
    return "msx.bios_jp";
  default:
    return "msx.bios_eu";
  }
}

// The MSX2 and MSX2+ models: where each one's ROMs and RAM sit in slot 3 (expanded on all of them), and its disk
// controller. Slot layouts from MAME's msx2 drivers and the machines' service manuals; the controllers seen in
// the disk ROMs' accesses (Philips and Sony's WD2793 registers at &7FF8, Panasonic's TC8566AF at &7FFA).
struct Msx2Model {
  const char* id; // the "model" setting's value
  Region region;
  bool plus;             // an MSX2+ (the V9958, the cold-start latch at &F4)
  const char* main_rom;  // the BIOS and BASIC (the whole system ROM on the NMS 8245 and FS-A1), else nullptr
  std::size_t ram_slot;  // slot 3's subslot holding the memory mapper
  std::size_t sub_slot;  // and the sub-ROM (&0000-&3FFF)
  std::size_t disk_slot; // and the disk ROM (&4000-&7FFF)
  bool tc8566;           // the disk controller is a TC8566AF, not a WD2793
  bool turbo = false;    // an MSX turbo R
  int music_slot = -1;   // the primary slot with its MSX-MUSIC ROM (0: 0-2, 3: 3-3); -1: it has none
};

constexpr std::array<Msx2Model, 10> kMsx2Models = {{
    {"NMS8245", Region::Europe, false, "msx.8245", 2, 0, 3, false},
    {"HBF1XD", Region::Japan, false, "msx.xd", 3, 0, 0, false},
    {"FSA1", Region::Japan, false, "msx.a1", 0, 1, 3, false}, // (no disk drive)
    {"CBIOS2EU", Region::Europe, false, nullptr, 2, 0, 3, false},
    {"CBIOS2JP", Region::Japan, false, nullptr, 2, 0, 3, false},
    {"FSA1WX", Region::Japan, true, "msx.wx", 0, 1, 2, true, false, 0},
    {"HBF1XV", Region::Japan, true, "msx.xv", 0, 1, 2, false, false, 3},
    {"CBIOS2P", Region::Usa, true, nullptr, 2, 0, 3, false},
    {"FSA1ST", Region::Japan, true, "msx.st", 0, 1, 2, true, true, 0},
    {"FSA1GT", Region::Japan, true, "msx.gt", 0, 1, 2, true, true, 0},
}};

const Msx2Model* msx2_model(std::string_view id) {
  for (const auto& model : kMsx2Models) {
    if (id == model.id) {
      return &model;
    }
  }
  return nullptr; // an MSX1
}

// The BIOS and how the machine is set up, worked out before the chips are made (the VDP's model depends on it).
struct Setup {
  Region region = Region::Europe;
  std::vector<std::uint8_t> bios; // 32K: the BIOS and MSX BASIC
  std::vector<std::uint8_t> logo; // C-BIOS's logo ROM (16K at &8000), else empty
  // the MSX2's (all empty on an MSX1)
  std::vector<std::uint8_t> sub_rom;     // 16K: the sub-ROM (the extended BIOS and BASIC)
  std::vector<std::uint8_t> disk_rom;    // 16K: the built-in disk drive's ROM, else empty
  std::vector<std::uint8_t> kanji_font;  // 256K: the kanji character ROM, read through ports &D8-&DB
  std::vector<std::uint8_t> kanji_basic; // 32K: Kanji BASIC (slot 3-1, &4000-&BFFF)
  std::vector<std::uint8_t> firmware;    // an MSX turbo R's whole 4 MB ROM, which slot 3-3 shows through its mapper
  std::vector<std::uint8_t> music_rom;   // 16K: the FM (and MIDI) BASIC, else empty
  std::vector<std::uint8_t> option_rom;  // 16K: slot 0-3
  std::size_t internal_ram = 0;          // its own memory
  bool plus = false;
  bool turbo = false;
  bool tc8566 = false;
  std::size_t ram_slot = 2, sub_slot = 0, disk_slot = 3;
  int music_slot = -1;
  bool cbios = false;
  bool pal = true;
  msx::Layout layout = msx::Layout::International;
};

// An MSX turbo R: every ROM but the kanji font is a part of the 4 MB one (the parts are at the same places in both
// machines').
void setup_turbo_r(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> font, const Msx2Model& model, Setup& s) {
  const auto part = [&rom](std::size_t at, std::size_t bytes) {
    const auto first = rom.begin() + static_cast<std::ptrdiff_t>(at);
    return std::vector<std::uint8_t>(first, first + static_cast<std::ptrdiff_t>(bytes));
  };
  s.turbo = true;
  s.ram_slot = model.ram_slot;
  s.sub_slot = model.sub_slot;
  s.disk_slot = model.disk_slot;
  s.tc8566 = model.tc8566;
  s.option_rom = part(0x48000, 0x4000);
  s.bios = part(0x50000, 0x8000);
  s.disk_rom = part(0x60000, 0x10000);
  s.sub_rom = part(0x70000, 0x4000);
  s.kanji_basic = part(0x74000, 0x8000);
  s.music_rom = part(0x7C000, 0x4000);
  s.music_slot = model.music_slot;
  s.kanji_font = std::move(font);
  s.internal_ram = (std::string_view(model.id) == "FSA1GT" ? 512 : 256) * std::size_t{1024};
  s.firmware = std::move(rom);
}

// An MSX2's ROMs from the firmware manager (or C-BIOS's), and its slots.
void setup_msx2(const CoreCreateParams& params, const Msx2Model& model, Setup& s) {
  const auto& sync = params.sync_settings;
  const auto get = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
  const auto require = [&](const char* id, std::size_t bytes) {
    auto data = get(id);
    if (!data || data->size() != bytes) {
      throw std::runtime_error(std::string("The MSX2 needs its firmware ") + id + ": see the firmware manager.");
    }
    return std::move(*data);
  };
  const auto& choice = sync.get_string("bios");
  s.region = model.region;
  s.plus = model.plus;
  if (model.turbo) {
    setup_turbo_r(require(model.main_rom, 0x400000), require("msx.wxfont", 0x40000), model, s);
    if (sync.get_string("disk_drives") == "None") {
      s.disk_rom.clear();
    }
    return;
  }
  s.cbios = model.main_rom == nullptr || choice == "CBIOS";
  if (!s.cbios && choice == "Automatic" && !get(model.main_rom)) {
    s.cbios = true;
    if (params.message) {
      params.message("The MSX2's own ROMs aren't in the firmware manager: C-BIOS is used (cartridges only).");
    }
  }
  if (s.cbios) {
    // C-BIOS's own layout: the defaults in Setup, no disk drive
    s.bios = require(s.plus ? "msx.cbplus" : s.region == Region::Japan ? "msx.cb2jp" : "msx.cb2eu", 0x8000);
    s.logo = require(s.plus ? "msx.cbpluslogo" : "msx.cb2logo", 0x4000);
    s.sub_rom = require("msx.cbsub", 0x4000);
    if (auto music = get("msx.cbmusic"); s.plus && music && music->size() == 0x4000) {
      s.music_rom = std::move(*music);
      s.music_slot = 3;
    }
    return;
  }
  const bool drives = sync.get_string("disk_drives") != "None";
  const std::string_view id = model.id;
  s.ram_slot = model.ram_slot;
  s.sub_slot = model.sub_slot;
  s.disk_slot = model.disk_slot;
  s.tc8566 = model.tc8566;
  if (id == "NMS8245" || id == "FSA1") {
    // one system ROM: the BIOS and BASIC, the sub-ROM, then (the Philips's) the disk ROM
    const bool philips = id == "NMS8245";
    const auto rom = require(model.main_rom, philips ? 0x10000 : 0x20000);
    s.bios.assign(rom.begin(), rom.begin() + 0x8000);
    s.sub_rom.assign(rom.begin() + 0x8000, rom.begin() + 0xC000);
    if (philips && drives) {
      s.disk_rom.assign(rom.begin() + 0xC000, rom.end());
    }
  } else if (id == "HBF1XD") {
    s.bios = require("msx.xd", 0x8000);
    s.sub_rom = require("msx.xdsub", 0x4000);
    if (drives) {
      s.disk_rom = require("msx.xddisk", 0x4000);
    }
  } else {
    // the MSX2+ machines, with kanji
    const bool wx = id == "FSA1WX";
    s.bios = require(model.main_rom, 0x8000);
    s.sub_rom = require("msx.plus_sub", 0x4000);
    s.kanji_font = require(wx ? "msx.wxfont" : "msx.xvfont", 0x40000);
    s.kanji_basic = require(wx ? "msx.wxkanji" : "msx.xvkanji", 0x8000);
    if (drives) {
      s.disk_rom = require(wx ? "msx.wxdisk" : "msx.xvdisk", 0x4000);
    }
    s.music_slot = model.music_slot;
    if (auto music = get("msx.fmbasic"); music && music->size() == 0x4000) {
      s.music_rom = std::move(*music);
    } else if (params.message) {
      params.message("The MSX2+'s MSX-MUSIC ROM (msx.fmbasic) is missing: programs won't find its FM music.");
    }
  }
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.region = region_of(sync.get_string("model"));
  const auto get = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
  const auto& choice = sync.get_string("bios");
  if (const auto* model = msx2_model(sync.get_string("model"))) {
    setup_msx2(params, *model, s);
  } else if (choice != "CBIOS") {
    if (auto rom = get(bios_id(s.region)); rom && rom->size() == 0x8000) {
      s.bios = std::move(*rom);
    } else if (choice == "Original") {
      throw std::runtime_error(std::string("The MSX needs its BIOS and BASIC ROM (") + bios_id(s.region) +
                               "): see the firmware manager, or choose C-BIOS.");
    } else if (params.message) {
      params.message("The MSX's own BIOS isn't there: C-BIOS instead (no BASIC: cartridges only)");
    }
  }
  if (s.bios.empty()) {
    const char* main = s.region == Region::Japan ? "msx.cbios_main_jp"
                       : s.region == Region::Usa ? "msx.cbios_main"
                                                 : "msx.cbios_main_eu";
    auto rom = get(main);
    auto logo = get("msx.cbios_logo");
    if (!rom || rom->size() != 0x8000) {
      throw std::runtime_error(std::string("C-BIOS (") + main +
                               ") is missing: see the firmware manager (firmware/msx).");
    }
    s.bios = std::move(*rom);
    if (logo && logo->size() == 0x4000) {
      s.logo = std::move(*logo);
    }
    s.cbios = true;
  }
  // the BIOS's own idea of the machine: &002B bit 7 the interrupt rate (1: 50 Hz), &002C bits 0-3 the keyboard
  const auto& video = sync.get_string("video");
  s.pal = video == "PAL" ? true : video == "NTSC" ? false : (s.bios[0x2B] & 0x80) != 0;
  s.layout = (s.bios[0x2C] & 0x0F) == 0 ? msx::Layout::Japanese : msx::Layout::International;
  return s;
}

class Msx;

struct Link {
  Msx* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; } // (nothing drives the bus: IM 1, or &FF in IM 2)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// The MSX turbo R's other processor sees the same machine.
struct R800Link {
  Msx* m;
  [[nodiscard]] devices::R800Memory speed(std::uint16_t address) const;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t value);
  std::uint8_t vector() { return 0xFF; }
  void on_exec(std::uint16_t pc);
};
using FastCpu = devices::R800<R800Link>;

// What an MSX turbo R has beside an MSX2+.
struct TurboR {
  explicit TurboR(Msx* machine) : cpu(R800Link{machine}) { sound.reserve(4096); }

  FastCpu cpu;
  msx::S1990 engine;
  msx::Pcm pcm;
  msx::FirmwareMapper firmware;
  devices::Ym2413 music;
  std::unique_ptr<msx::MidiInterface> midi; // the FS-A1GT's
  std::vector<std::uint8_t> sram;           // the firmware's battery-backed RAM
  std::uint8_t lights = 0;                  // &A7: bit 0 the PAUSE light, bit 1 PAUSE stops the Z80, bit 7 the R800's
  bool paused = false, pause_held = false;  // the PAUSE key, which locks down
  std::int64_t vdp_ready = 0;               // when the R800 may use the VDP again (7.16 MHz clocks, not rebased)
  // The frame's sound where the PCM port has the machine silent: from the frame's start, or since the last change.
  bool silent = true;
  std::int64_t silent_from = 0;
  std::vector<std::pair<std::int64_t, std::int64_t>> silences;
  std::vector<std::int16_t> sound;
};

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "B1", "B2"};

class Msx final : public Core,
                  private MemoryDomains,
                  private MediaBay,
                  private OnScreenKeyboard,
                  private DriveLight,
                  private TapeDeckStatus,
                  private SoundChipLog,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private emu::Printer,
                  private SaveRam,
                  private CartridgeInfo,
                  private DriveActivity,
                  private DiskInfo {
  friend struct Link;
  friend struct R800Link;
  friend class devices::Ppi8255<Msx>;

public:
  explicit Msx(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}), ppi_(*this),
        vdp_(setup_.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9918A, 16384),
        controller_def_("MSX Controller") {
    const auto& sync = params.sync_settings;
    // an MSX2 (it has a sub-ROM): the V9938 or V9958 in place of the TMS9918A, and the clock
    if (!setup_.sub_rom.empty()) {
      v9938_ = std::make_unique<devices::V9938>(
          setup_.plus ? devices::V9938::Model::V9958 : devices::V9938::Model::V9938, setup_.pal);
      if (!rtc_.start(sync.get_string("rtc_start"))) {
        throw std::runtime_error("The MSX2's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
      }
    }
    const int ram_kb = std::stoi(sync.get_string(v9938_ ? "mapper_ram" : "ram"));
    ram_.assign(std::max(static_cast<std::size_t>(ram_kb) * 1024, setup_.internal_ram), 0);
    if (setup_.turbo) {
      const bool gt = sync.get_string("model") == "FSA1GT";
      turbo_ = std::make_unique<TurboR>(this);
      turbo_->sram.assign(gt ? 0x8000 : 0x4000, 0);
      turbo_->engine.firmware_switch = sync.get_bool("firmware_switch");
      turbo_->silences.reserve(kSilenceRoom);
      if (gt) {
        turbo_->midi = std::make_unique<msx::MidiInterface>();
      }
      // The turbo R has no cassette port.
      media_slots_.pop_back();
      tape_slot_ = kNoSlot;
      first_disk_ = 2;
    }
    empty_.assign(kPage, 0xFF);
    for (std::size_t c = 0; c < 2; ++c) {
      const auto& m = sync.get_string(c == 0 ? "cart1_mapper" : "cart2_mapper");
      cart_auto_[c] = !mapper_from_key(m, cart_mapper_[c]);
    }
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");
    auto_tape_ = sync.get_bool("auto_tape");
    flash_load_ = sync.get_bool("flash_load");
    accelerate_ = sync.get_bool("accelerate_loaders");
    printer_fitted_ = sync.get_bool("printer");
    printed_.reserve(kPrintedRoom);

    // the disk drives: on an MSX1 the interface's ROM in slot 3-3 (slot 3 expanded, the RAM in 3-2); on an MSX2 its
    // own drive, if it has one, where the model has it
    const auto& drives = sync.get_string("disk_drives");
    if (drives != "None" && (!v9938_ || !setup_.disk_rom.empty())) {
      std::optional<std::vector<std::uint8_t>> rom;
      if (v9938_) {
        rom = std::move(setup_.disk_rom);
      } else if (params.firmware) {
        rom = params.firmware("msx.disk");
      }
      if (rom && rom->size() == (turbo_ ? 0x10000u : 0x4000u)) {
        disk_rom_ = std::move(*rom);
        disk_ = std::make_unique<msx::DiskInterface>(kCpuHz, setup_.tc8566, turbo_ != nullptr);
        disk_->set_drive_count(drives == "2" ? 2 : 1);
        media_slots_.push_back({"disk1", "Drive A", devices::with_flux_extensions({"dsk"})});
        if (drives == "2") {
          media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"dsk"})});
        }
      } else if (params.message) {
        params.message("The MSX's disk ROM (msx.disk) is missing: no disk drives. See the firmware manager.");
      }
    }

    // the slots: 0 the BIOS (and C-BIOS's logo), 1 and 2 the cartridges, 3 the RAM at the top. With the disk drive,
    // slot 3 is expanded as Philips's machines have it (the NMS 8245/8250, whose disk ROM this is): the RAM in 3-2,
    // the disk ROM in 3-3. Loaders written for them select the RAM with POKE -1,&HAA (every page on 3-2).
    // An MSX2's slot 3 is always expanded, its subslots as the model has them (kMsx2Models): the memory mapper (all
    // 64K, its pages chosen by ports &FC-&FF), the sub-ROM at &0000, Kanji BASIC in 3-1 at &4000-&BFFF, the disk ROM.
    // An MSX1's drive can also be a cartridge in slot 2, which leaves the RAM a slot of its own.
    const bool disk_in_slot2 = !v9938_ && disk_ && sync.get_string("disk_interface") == "Slot2";
    const std::size_t ram_sub = v9938_ ? setup_.ram_slot : disk_ && !disk_in_slot2 ? 2 : 0;
    for (std::size_t p = 0; p < 8; ++p) {
      layout_[0][0][p] = p < 4 ? Dev::Bios : (p < 6 && !setup_.logo.empty() ? Dev::Logo : Dev::Empty);
      layout_[1][0][p] = Dev::Cart0;
      layout_[2][0][p] = disk_in_slot2 ? Dev::Empty : Dev::Cart1;
      layout_[3][ram_sub][p] = v9938_ || p * kPage >= 0x10000 - ram_.size() ? Dev::Ram : Dev::Empty;
      if (v9938_ && p < 2) {
        layout_[3][setup_.sub_slot][p] = Dev::SubRom;
      }
      if (!setup_.kanji_basic.empty() && p >= 2 && p < 6) {
        layout_[3][1][p] = Dev::Kanji;
      }
      // An MSX2's disk ROM is mirrored at &8000-&BFFF too: MSX-DOS 1 runs its driver from RAM and polls the
      // controller through the mirror (seen at &F0DA reading &BFF8).
      if (disk_ && (p == 2 || p == 3 || (v9938_ && (p == 4 || p == 5)))) {
        (disk_in_slot2 ? layout_[2][0] : layout_[3][setup_.disk_slot])[p] = Dev::DiskRom;
      }
      if (!setup_.music_rom.empty() && (p == 2 || p == 3)) {
        layout_[static_cast<std::size_t>(setup_.music_slot)][setup_.music_slot == 0 ? 2 : 3][p] = Dev::Music;
      }
      if (turbo_) {
        layout_[0][3][p] = p == 2 || p == 3 ? Dev::Option : Dev::Empty;
        layout_[3][3][p] = Dev::Firmware;
      }
    }
    expanded_[0] = setup_.music_slot == 0;
    fm_built_in_ = setup_.music_slot >= 0;
    if (sync.get_string("fm_pac") == "Slot2") {
      if (auto rom = params.firmware ? params.firmware("msx.fmpac") : std::nullopt; rom && rom->size() == 0x10000) {
        fm_pac_ = std::move(*rom);
        fit_fm_pac();
      } else if (params.message) {
        params.message("The FM-PAC's ROM (msx.fmpac) is missing: slot 2 stays empty. See the firmware manager.");
      }
    }
    expanded_[3] = v9938_ || (disk_ && !disk_in_slot2);

    for (std::size_t row = 0; row < msx::kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        key_index_[row][bit] = static_cast<int>(controller_def_.add_button(msx::kMatrix[row][bit], "Keyboard"));
      }
    }
    const auto& mouse = sync.get_string("mouse");
    mouse_port_ = mouse == "Port1" ? 0 : mouse == "Port2" ? 1 : -1;
    if (mouse_port_ >= 0) {
      mouse_axes_ = {controller_def_.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
                     controller_def_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
      mouse_buttons_ = {controller_def_.add_button("Mouse Left", "Mouse"),
                        controller_def_.add_button("Mouse Right", "Mouse")};
    }
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 6; ++b) {
        if (static_cast<int>(p) == mouse_port_) {
          continue;
        }
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick (port " + std::to_string(p + 1) + ")");
      }
    }
    if (turbo_) {
      btn_pause_ = controller_def_.add_button("Key Pause", "Keyboard");
    } else {
      for (const char* t :
           {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
        tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
      }
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    psg_.set_variant(sync.get_string("psg") == "YM2149" ? devices::Ay3891x::Variant::YM2149
                                                        : devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kPsgHz, kPsgHz * 2);
    psg_.set_pan(devices::Ay3891x::Pan::Mono);
    psg_.port_a_input = [this] { return psg_port_a(); };
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);
    vdp_frame_end_ = vdp_.frame_dots();
    find_tape_loops();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    chip_log_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine(); // the machine comes out of reset as the button is let go
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    read_controls(input);
    polled_ = false;
    if (turbo_) {
      begin_turbo_frame(input.pressed(btn_pause_));
    }

    const auto frame_end = cycle_of(vdp_frame_end_) - frame_base_;
    frame_end_ = frame_end;
    while (cpu_.TotalExecutedCycles < frame_end) {
      if (now() >= next_sync_) {
        sync();
      }
      if (reset_held_ || z80_paused()) {
        // the reset button held: the CPU waits; the rest of the machine runs on
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      if (turbo_ && turbo_->engine.r800()) {
        turbo_->cpu.step();
        cpu_.TotalExecutedCycles = turbo_->cpu.cycles >> 1;
        continue;
      }
      cpu_.ExecuteOne();
    }
    sync();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_run_to(vdp_frame_end_);
    if (disk_) {
      disk_->catch_up(now());
    }
    if (composite_ && flags.render_video) {
      decode_tv();
    }
    if (turbo_) {
      end_turbo_frame(static_cast<int>(cycles));
    }
    psg_.end_frame(synth_, static_cast<int>(cycles));
    if (own_fm()) {
      fm_.end_frame(static_cast<int>(cycles), synth_);
    }
    for (auto& c : cart_) {
      if (c.has_scc()) {
        c.scc().end_frame(synth_, cycles);
      }
    }
    cpu_.TotalExecutedCycles -= frame_end;
    if (v9938_)
      rtc_.advance(frame_end, kCpuHz);
    frame_base_ += frame_end;
    vdp_frame_end_ += v9938_ ? v9938_->frame_dots() : vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
    if (turbo_) {
      silence_sound(frame_end);
    }
    if (!flags.render_audio) {
      audio_ = {};
    }
    logged_cycles_ = cycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    if (v9938_) {
      constexpr int width = devices::V9938::kWidth;
      int height = v9938_->visible_lines() * 2;
      return {v9938_->pixels(), width, height, width, setup_.pal ? width * 103 / 75 : width * 8 / 7, height};
    }
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto* pixels = composite_ && !decoded_.empty() ? decoded_.data() : vdp_.pixels();
    // a dot is 5.369 MHz: square pixels are 12.27 MHz at 480 lines (NTSC), 14.75 MHz at 576 (PAL)
    return {pixels, w, h, w, setup_.pal ? w * 206 / 75 : w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    // dots: the master clock / 4
    return Rational{kMasterNum, kMasterDen * 4 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    composite_ = !v9938_ && s.get_string("signal") == "Composite";
    if (composite_) {
      devices::TvDecoder::Params p;
      p.standard = setup_.pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
      // the subcarrier against the 5.369 MHz dots: NTSC's is exactly 2/3 of it; PAL's 4.4336 MHz about 33/40
      p.subcarrier_num = setup_.pal ? 33 : 2;
      p.subcarrier_den = setup_.pal ? 40 : 3;
      p.pixel_hz = kCpuHzExact * 1.5;
      p.luma_hz = setup_.pal ? 3'000'000.0 : 2'800'000.0;
      p.chroma_hz = 800'000.0;
      p.delay_line = setup_.pal;
      p.chroma_scale = 1.0f;
      decoder_.set_params(p);
      const auto size =
          static_cast<std::size_t>(Tms9918::kVisibleWidth) * static_cast<std::size_t>(vdp_.visible_lines());
      sig_y_.resize(size); // (room made here: run_frame allocates nothing)
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    psg_.set_volume(static_cast<int>(s.get_int("psg_volume")));
    for (auto& c : cart_) {
      c.scc().set_volume(static_cast<int>(s.get_int("scc_volume")));
    }
    scc_volume_ = static_cast<int>(s.get_int("scc_volume"));
    click_amp_ = static_cast<int>(s.get_int("click_volume")) * 60;
    fm_.set_gain(static_cast<int>(s.get_int("fm_volume")) * 5);
    if (turbo_) {
      turbo_->music.set_gain(static_cast<int>(s.get_int("fm_volume")) * 5);
      turbo_->pcm.set_volume(static_cast<int>(s.get_int("pcm_volume")));
      if (turbo_->midi) {
        turbo_->midi->record = s.get_bool("record_midi");
      }
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("msx", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", v9938_ ? 2 : 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync_array("sub", std::span(sub_));
        if (v9938_) {
          ar.sync("boot_status", boot_status_);
          ar.sync_array("mapper", std::span(mapper_));
          ar.sync_array("kanji", std::span(kanji_address_));
          rtc_.sync_state(ar);
        }
        ar.sync("click", click_);
        ar.sync("click_level", click_level_);
        ar.sync("tape_out", tape_out_);
        ar.sync("motor", motor_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_strobe", printer_strobe_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync("flash_block", flash_block_);
        ar.sync("flash_pos", flash_pos_);
      });
      ppi_.sync_state(ar);
      for (std::size_t c = 0; c < 2; ++c) {
        ar.section(c == 0 ? "cart1" : "cart2", 1, [&] { cart_[c].sync_state(ar); });
      }
      if (disk_) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "msx/disk" + std::to_string(d + 1));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(d);
            }
          }
          for (auto& q : disks_) {
            for (auto& e : q.entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "msx/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      if (v9938_) {
        v9938_->sync_state(ar);
      } else {
        vdp_.sync_state(ar);
      }
      psg_.sync_state(ar);
      synth_.sync_state(ar);
      if (mouse_port_ >= 0) {
        mouse_.sync_state(ar);
      }
      if (own_fm()) {
        ar.section("fm", 1, [&] { fm_.sync_state(ar); });
      }
      if (turbo_) {
        sync_turbo_state(ar);
      }
      if (ar.is_reading()) {
        page();
      }
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (a == 0xFFFF && expanded_[slot_of(3)]) [[unlikely]] {
      return static_cast<std::uint8_t>(~sub_[slot_of(3)]);
    }
    const auto p = static_cast<std::size_t>(a >> 13);
    if (const auto* r = read_[p]) {
      return r[a & (kPage - 1)];
    }
    if (cart_of_[p] < 2) {
      return cart_[cart_of_[p]].read(a);
    }
    if (cart_of_[p] == kFirmwarePage) {
      std::uint8_t v = 0xFF;
      return turbo_->firmware.read(a, v) ? v : firmware_window(3).first[a & (kPage - 1)];
    }
    return disk_read(a);
  }

  // The disk ROM's slot: its ROM, its registers at &7FF8-&7FFF.
  [[nodiscard]] std::uint8_t disk_read(std::uint16_t a) const {
    std::uint8_t v = 0xFF;
    if (disk_->read(a, now(), v) || (turbo_ && a >= 0x8000)) {
      return v;
    }
    return disk_rom_[disk_->rom_bank() * 0x4000 + (static_cast<std::size_t>(a - 0x4000) & 0x3FFF)];
  }
  // The same without disturbing the FDC (the debugger's view).
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const {
    const auto p = static_cast<std::size_t>(a >> 13);
    const int registers = turbo_ ? 0x3FF0 : 0x3FF8;
    if (read_[p] == nullptr && cart_of_[p] == kDiskPage && (a & registers) == registers) {
      return disk_->peek(a);
    }
    return read(a);
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true); // (the debugger's Write watchpoints)
    }
    if (turbo_) {
      turbo_->engine.wrote(v);
    }
    if (a == 0xFFFF && expanded_[slot_of(3)]) [[unlikely]] {
      sub_[slot_of(3)] = v;
      page();
      return;
    }
    const auto p = static_cast<std::size_t>(a >> 13);
    if (auto* w = write_[p]) {
      w[a & (kPage - 1)] = v;
    } else if (cart_of_[p] == kDiskPage) {
      if (disk_->write(a, v, now()) && turbo_) {
        page(); // (its ROM's bank)
      }
    } else if (cart_of_[p] == kFirmwarePage) {
      write_firmware(a, v);
    } else if (cart_of_[p] < 2) {
      if ((a & 0xFFFE) == 0x7FF4 && cart_[cart_of_[p]].has_fm()) {
        write_fm(a & 1, v);
      }
      cart_[cart_of_[p]].write(a, v, synth_, static_cast<std::uint32_t>(sound_time()));
    }
  }

  // The cycle of a port access. The V9958's WTE holds the CPU (with /WAIT) at a VDP port until the chip's last VRAM
  // access is done.
  std::int64_t io_time(std::uint16_t port) {
    if (turbo_ && turbo_->engine.r800() && (port & 0xFC) == 0x98) {
      wait_for_vdp();
    }
    if (v9938_ && (port & 0xFC) == 0x98) {
      cpu_.TotalExecutedCycles += std::max<std::int64_t>(0, cycle_of(v9938_->port_ready()) - now());
    }
    return now();
  }

  std::uint8_t in(std::uint16_t port) {
    const auto t = io_time(port);
    switch (port & 0xFF) {
    case 0xF4: // the MSX2+'s cold-start latch (see power_on)
      return setup_.plus ? boot_status_ : 0xFF;
    case 0xB5: // the clock's register (the top four bits float high)
      return v9938_ ? static_cast<std::uint8_t>(0xF0 | rtc_.read()) : 0xFF;
    case 0xFC: // the memory mapper's page registers (&0000, &4000, &8000, &C000): the bits above the RAM fitted
    case 0xFD: // read as ones
    case 0xFE:
    case 0xFF:
      return v9938_ ? static_cast<std::uint8_t>(mapper_[port & 3] | ~(ram_.size() / 0x4000 - 1)) : 0xFF;
    case 0xD9: // the kanji ROM's data: the first level (JIS 1) at &D9, the second at &DB; each read steps through
    case 0xDB: // a character's 32 bytes
    {
      if (setup_.kanji_font.empty()) {
        return 0xFF;
      }
      const unsigned level = (port >> 1) & 1;
      auto& address = kanji_address_[level];
      const auto value = setup_.kanji_font[level * 0x20000 + (address & 0x1FFFF)];
      address = (address & ~31u) | ((address + 1) & 31);
      return value;
    }
    case 0x90: // the printer's status: bit 1 BUSY
      return printer_fitted_ ? 0xFD : 0xFF;
    case 0x98: {
      const auto v = v9938_ ? v9938_->read_data(dot_now(t)) : vdp_.read_data(dot_now(t));
      next_sync_ = t;
      return v;
    }
    case 0x99: {
      const auto v = v9938_ ? v9938_->read_status(dot_now(t)) : vdp_.read_status(dot_now(t));
      next_sync_ = t; // (the interrupt line drops)
      return v;
    }
    case 0xA2: {
      psg_time_ = t;
      if (psg_.selected_register() == 14) {
        polled_ = true;
      }
      return static_cast<std::uint8_t>(psg_.read());
    }
    case 0xA8:
    case 0xA9:
    case 0xAA:
    case 0xAB:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    default:
      return turbo_ ? turbo_in(port & 0xFF, t) : 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = io_time(port);
    switch (port & 0xFF) {
    case 0x9A: // the V9938's palette
      if (v9938_) {
        v9938_->write_palette(v, dot_now(t));
      }
      return;
    case 0x9B: // and its indirect register writes
      if (v9938_) {
        v9938_->write_indirect(v, dot_now(t));
        next_sync_ = t;
      }
      return;
    case 0xF4:
      if (setup_.plus) {
        boot_status_ = v;
      }
      return;
    case 0xB4: // the clock's register number
      if (v9938_) {
        rtc_.select(v);
      }
      return;
    case 0xB5: // and its value
      if (v9938_) {
        rtc_.write(v);
      }
      return;
    case 0xFC: // the memory mapper's page registers
    case 0xFD:
    case 0xFE:
    case 0xFF:
      if (v9938_) {
        mapper_[port & 3] = v;
        page();
      }
      return;
    case 0xD8: // the kanji ROM's address, a level's character in two 6-bit halves: &D8/&DA the low (bits 5-10),
    case 0xD9: // &D9/&DB the high (bits 11-16); a character's 32 bytes follow
    case 0xDA:
    case 0xDB: {
      auto& address = kanji_address_[(port >> 1) & 1];
      if ((port & 1) != 0) {
        address = (address & 0x7E0) | ((v & 63u) << 11);
      } else {
        address = (address & 0x1F800) | ((v & 63u) << 5);
      }
      return;
    }
    case 0x90: { // the printer's strobe (bit 0, low to strobe)
      const bool strobe = (v & 1) == 0;
      if (strobe && !printer_strobe_ && printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(printer_data_);
      }
      printer_strobe_ = strobe;
      return;
    }
    case 0x91:
      printer_data_ = v;
      return;
    case 0x98:
      if (v9938_) {
        v9938_->write_data(v, dot_now(t));
      } else {
        vdp_.write_data(v, dot_now(t));
      }
      next_sync_ = t;
      return;
    case 0x99:
      if (v9938_) {
        v9938_->write_control(v, dot_now(t));
      } else {
        vdp_.write_control(v, dot_now(t));
      }
      next_sync_ = t;
      return;
    case 0xA0:
      psg_.select_register(v & 0x0F);
      return;
    case 0xA1: {
      psg_.update(synth_, static_cast<int>(sound_time()));
      const int reg = psg_.selected_register();
      if (chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
        chip_log_.push_back({static_cast<std::uint32_t>(sound_time()), SoundChipLog::Kind::Ay,
                             static_cast<std::uint8_t>(reg), v});
      }
      psg_.write(v);
      if (mouse_port_ >= 0 && reg == 15) {
        mouse_.set_strobe((v & (mouse_port_ == 0 ? 0x10 : 0x20)) != 0, t);
      }
      return;
    }
    case 0xA8:
    case 0xA9:
    case 0xAA:
    case 0xAB:
      ppi_.write(port & 3, v);
      page(); // (port A is the slot register; a mode word clears it)
      return;
    case 0x7C:
    case 0x7D:
      if (fm_built_in_ || cart_[0].fm_ports() || cart_[1].fm_ports()) {
        write_fm(port & 1, v);
      }
      return;
    default:
      if (turbo_) {
        turbo_out(port & 0xFF, v, t);
      }
      return;
    }
  }

  // ---- MSX-MUSIC: the YM2413 of an MSX2+, an MSX turbo R or an FM-PAC. A machine with two of them has one here: a
  // program plays on the one that it finds first. ----

  [[nodiscard]] bool own_fm() const { return !turbo_ && (fm_built_in_ || cart_[0].has_fm() || cart_[1].has_fm()); }

  void write_fm(int port, std::uint8_t v) {
    auto& music = turbo_ ? turbo_->music : fm_;
    music.run_to(static_cast<int>(sound_time()), synth_);
    if (port == 0) {
      music.write_address(v);
    } else {
      music.write_data(v);
    }
  }

  // The FM-PAC of the setting, in slot 2 whenever that is empty.
  void fit_fm_pac() {
    if (!fm_pac_.empty() && !cart_[1].loaded()) {
      cart_[1].load(fm_pac_, Mapper::FmPac, "FM-PAC");
      restore_sram(cart_[1]);
    }
  }

  // ---- the PPI's ports (Ppi8255's listener) ----

  void ppi_port_a_output(int) {}
  int ppi_port_a_input() { return 0xFF; }
  int ppi_port_b_input() {
    polled_ = true;
    const int row = ppi_.port_c_latch() & 0x0F;
    return row < static_cast<int>(matrix_.size()) ? matrix_[static_cast<std::size_t>(row)] : 0xFF;
  }
  void ppi_port_c_output(int latch, bool, bool upper_out) {
    if (!upper_out) {
      return;
    }
    const auto t = now();
    const bool motor = (latch & 0x10) == 0; // bit 4 low: the motor runs
    if (motor != motor_) {
      motor_ = motor;
      if (auto_tape_ && deck_.loaded()) {
        if (motor && !deck_.playing() && !deck_.recording()) {
          deck_.play();
        } else if (!motor && deck_.playing()) {
          deck_.stop(false);
        }
      }
      next_sync_ = t;
    }
    const bool out = (latch & 0x20) != 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, t);
    }
    const bool click = (latch & 0x80) != 0;
    if (click != click_) {
      click_ = click;
      const int level = click ? click_amp_ : 0;
      synth_.add_delta(static_cast<std::uint32_t>(sound_time()), level - click_level_, level - click_level_);
      click_level_ = level;
    }
  }
  int ppi_port_c_pins() { return 0xFF; }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return turbo_ ? nullptr : static_cast<TapeDeckStatus*>(this);
    case ServiceId::SoundChipLog:
      return static_cast<SoundChipLog*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::Printer:
      return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
    case ServiceId::MidiOut:
      return turbo_ && turbo_->midi ? static_cast<emu::MidiOut*>(turbo_->midi.get()) : nullptr;
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    case ServiceId::DriveActivity:
      return disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  // The time in this frame for the sound chips. (The R800's last instruction may pass the frame's end.)
  [[nodiscard]] std::int64_t sound_time() const {
    return std::clamp<std::int64_t>(cpu_.TotalExecutedCycles, 0, frame_end_);
  }
  // The video chip's time; it finishes the frame before it starts another.
  [[nodiscard]] std::int64_t dot_now(std::int64_t cycle) const {
    return turbo_ ? std::min(dot_of(cycle), vdp_frame_end_) : dot_of(cycle);
  }

  // ---- the MSX turbo R ----

  static constexpr std::size_t kSilenceRoom = 64;
  // The R800's accesses to the VDP are kept 8 us apart (the MSX Assembly Page).
  static constexpr std::int64_t kVdpClocks = 57;

  [[nodiscard]] bool z80_paused() const {
    return turbo_ && turbo_->paused && (turbo_->lights & 0x02) != 0 && !turbo_->engine.r800();
  }

  void wait_for_vdp() {
    auto& cpu = turbo_->cpu;
    const std::int64_t base = frame_base_ * 2;
    cpu.cycles = std::max(cpu.cycles, turbo_->vdp_ready - base);
    // (and the V9958's own wait)
    cpu.cycles = std::max(cpu.cycles, cycle_of(v9938_->port_ready()) * 2 - base);
    turbo_->vdp_ready = base + cpu.cycles + kVdpClocks;
    cpu_.TotalExecutedCycles = cpu.cycles >> 1;
  }

  void begin_turbo_frame(bool pause) {
    auto& t = *turbo_;
    if (pause && !t.pause_held) {
      t.paused = !t.paused;
    }
    t.pause_held = pause;
    t.silences.clear();
    t.silent_from = 0;
    if (t.midi) {
      t.midi->begin_frame();
    }
  }

  void end_turbo_frame(int cycles) {
    auto& t = *turbo_;
    t.music.end_frame(cycles, synth_);
    t.pcm.run_to(frame_base_ + cycles - 1, frame_base_, synth_);
    if (t.engine.r800()) {
      t.cpu.rebase(std::int64_t{cycles} * 2);
    }
    if (t.midi) {
      t.midi->run_to(frame_base_ + cycles);
    }
  }

  // The PCM port's control register may have changed whether the machine is heard.
  void check_silence() {
    auto& t = *turbo_;
    const bool silent = t.pcm.muted();
    if (silent == t.silent) {
      return;
    }
    if (!silent && t.silences.size() < kSilenceRoom) {
      t.silences.emplace_back(t.silent_from, sound_time());
    }
    t.silent = silent;
    t.silent_from = sound_time();
  }

  void silence_sound(std::int64_t frame_end) {
    auto& t = *turbo_;
    if (!t.silent && t.silences.empty()) {
      return;
    }
    t.sound.assign(audio_.begin(), audio_.end());
    const auto frames = static_cast<std::int64_t>(t.sound.size() / 2);
    const auto mute = [&](std::int64_t from, std::int64_t to) {
      const auto first = std::clamp<std::int64_t>(from * frames / frame_end, 0, frames) * 2;
      const auto last = std::clamp<std::int64_t>(to * frames / frame_end, 0, frames) * 2;
      std::fill(t.sound.begin() + first, t.sound.begin() + last, std::int16_t{0});
    };
    for (const auto& [from, to] : t.silences) {
      mute(from, to);
    }
    if (t.silent) {
      mute(t.silent_from, frame_end);
    }
    audio_ = t.sound;
  }

  std::uint8_t turbo_in(int port, std::int64_t t) {
    switch (port) {
    case 0xA4:
      return turbo_->pcm.counter(t);
    case 0xA5:
      turbo_->pcm.run_to(sound_time() + frame_base_, frame_base_, synth_);
      return turbo_->pcm.status();
    case 0xA7:
      return turbo_->paused ? 0x01 : 0x00;
    case 0xE5:
      return turbo_->engine.read();
    case 0xE6:
    case 0xE7:
      return turbo_->engine.counter(port & 1, t);
    default:
      if (turbo_->midi && port >= 0xE8 && port <= 0xEF) {
        const auto value = turbo_->midi->read(port, t);
        next_sync_ = t;
        return value;
      }
      return 0xFF;
    }
  }

  void turbo_out(int port, std::uint8_t v, std::int64_t t) {
    const auto heard = sound_time() + frame_base_;
    switch (port) {
    case 0xA4:
      turbo_->pcm.write_data(v, heard, frame_base_, synth_);
      return;
    case 0xA5:
      turbo_->pcm.write_control(v, heard, frame_base_, synth_);
      check_silence();
      return;
    case 0xA7:
      turbo_->lights = v;
      return;
    case 0xE4:
      turbo_->engine.select(v);
      return;
    case 0xE5: {
      const bool fast = turbo_->engine.r800();
      turbo_->engine.write(v);
      if (turbo_->engine.r800() && !fast) {
        // The Z80 stops where it is, and the R800 goes on from where it stopped (at first, from its reset).
        turbo_->cpu.resume_at((cpu_.TotalExecutedCycles + 1) * 2);
      }
      page();
      next_sync_ = t; // (the interrupt line, for the one that starts)
      return;
    }
    case 0xE6:
      turbo_->engine.restart_counter(t);
      return;
    default:
      if (turbo_->midi && port >= 0xE8 && port <= 0xEF) {
        turbo_->midi->write(port, v, t);
        next_sync_ = t;
      }
      return;
    }
  }

  // One of the firmware mapper's windows: what it reads, and where it writes (or null).
  [[nodiscard]] std::pair<const std::uint8_t*, std::uint8_t*> firmware_window(std::size_t window) const {
    const auto bank = static_cast<std::size_t>(turbo_->firmware.bank(window));
    constexpr std::size_t kSram = msx::FirmwareMapper::kSram, kRam = msx::FirmwareMapper::kRam;
    if (bank >= kRam) {
      auto* r = const_cast<std::uint8_t*>(ram_.data()) + (((bank - kRam) * kPage) & (ram_.size() - 1));
      return {r, r};
    }
    if (bank >= kSram && bank < kSram + turbo_->sram.size() / kPage) {
      auto* r = turbo_->sram.data() + (bank - kSram) * kPage;
      return {r, r};
    }
    return {setup_.firmware.data() + bank * kPage, nullptr};
  }

  void write_firmware(std::uint16_t a, std::uint8_t v) {
    if (turbo_->firmware.write(a, v)) {
      page();
    } else if (auto* w = firmware_window(3).second) {
      w[a & (kPage - 1)] = v;
    }
  }

  void sync_turbo_state(StateArchive& ar) {
    ar.section("turbor", 1, [&] {
      auto& t = *turbo_;
      t.cpu.sync_state(ar);
      t.engine.sync_state(ar);
      t.pcm.sync_state(ar);
      t.firmware.sync_state(ar);
      t.music.sync_state(ar);
      if (t.midi) {
        t.midi->sync_state(ar);
      }
      ar.sync_array("sram", std::span(t.sram));
      ar.sync("lights", t.lights);
      ar.sync("paused", t.paused);
      ar.sync("pause_held", t.pause_held);
      ar.sync("vdp_ready", t.vdp_ready);
      ar.sync("silent", t.silent);
    });
  }

  [[nodiscard]] bool interrupt() const {
    return (v9938_ ? v9938_->interrupt() : vdp_.interrupt()) || (turbo_ && turbo_->midi && turbo_->midi->interrupt());
  }

  // ---- the TV: the VDP's Y, R-Y and B-Y levels (TI's data manual's, in hundredths of the luminance's swing) on
  // the colour subcarrier, and a TV's decoding ----
  void decode_tv() {
    static constexpr std::array<std::array<int, 3>, 16> kLevels = {{{0, 47, 47},
                                                                    {0, 47, 47},
                                                                    {53, 7, 20},
                                                                    {67, 17, 27},
                                                                    {40, 40, 100},
                                                                    {53, 43, 93},
                                                                    {47, 83, 30},
                                                                    {73, 0, 70},
                                                                    {53, 93, 27},
                                                                    {67, 93, 27},
                                                                    {73, 57, 7},
                                                                    {80, 57, 17},
                                                                    {47, 13, 23},
                                                                    {53, 73, 67},
                                                                    {80, 47, 47},
                                                                    {100, 47, 47}}};
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    const auto* idx = vdp_.colour_indices();
    for (std::size_t i = 0; i < size; ++i) {
      const auto& l = kLevels[idx[i] & 15];
      sig_y_[i] = static_cast<float>(l[0]) / 100.0f;
      sig_u_[i] = static_cast<float>(l[2] - 47) / 100.0f * (0.493111f / 1.772f);
      sig_v_[i] = static_cast<float>(l[1] - 47) / 100.0f * (0.877283f / 1.402f);
    }
    const double ratio = setup_.pal ? 33.0 / 40.0 : 2.0 / 3.0;
    const double per_line = std::fmod(Tms9918::kLineDots * ratio, 1.0);
    const double per_frame = std::fmod(per_line * vdp_.lines(), 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (counters_.frame & 1) != 0,
                    decoded_.data(), w);
  }

  // ---- the devices' clocks, brought up to the CPU ----

  // The video chip catches up to `dot`: the MSX1's TMS9918A family, or the MSX2's V9938 (the V9958 on an MSX2+).
  void vdp_run_to(std::int64_t dot) {
    if (v9938_) {
      v9938_->run_to(dot);
    } else {
      vdp_.run_to(dot);
    }
  }

  void sync() {
    const auto t = now();
    vdp_run_to(dot_now(t));
    auto next = cycle_of(v9938_ ? v9938_->next_event() : vdp_.next_event());
    if (turbo_ && turbo_->midi) {
      turbo_->midi->run_to(t);
      next = std::min(next, turbo_->midi->next_event());
    }
    cpu_.FlagI = interrupt();
    if (turbo_) {
      turbo_->cpu.irq = cpu_.FlagI;
    }
    next_sync_ = std::max(next, t + 1);
  }

  // The PSG's port A: the joystick port register 15 bit 6 picks (bits 0-5: up, down, left, right, trigger A, trigger
  // B; low when pressed; a trigger reads low too while its pin's output in register 15 is low), bit 6 the keyboard
  // layout (1: JIS, on the Japanese machines), bit 7 the cassette's input.
  std::uint8_t psg_port_a() {
    polled_ = true;
    const int r15 = psg_.registers()[15];
    const std::size_t port = (r15 & 0x40) != 0 ? 1 : 0;
    std::uint8_t v = static_cast<int>(port) == mouse_port_ ? mouse_.pins() : stick_[port];
    const int pins = port == 0 ? r15 & 0x03 : (r15 >> 2) & 0x03;
    v = static_cast<std::uint8_t>(v & (0xCF | (pins << 4)));
    v = static_cast<std::uint8_t>((v & 0x3F) | (setup_.layout == msx::Layout::Japanese ? 0x40 : 0x00));
    if (tape_level(psg_time_)) {
      v |= 0x80;
    }
    return v;
  }

  [[nodiscard]] bool tape_level(std::int64_t t) { return deck_.playing() && deck_.ear_bit(t); }

  // ---- loader acceleration: the BIOS's two loops that time the tape's signal ----
  //
  // TAPION and TAPIN measure the signal with two loops (the BIOS's code at &1B25 and &1B09 on Microsoft's MSX1
  // BIOS; found by their bytes, so another BIOS's copy is found where it is):
  //   - the edge timer: INC C : JR Z,out : IN A,(&A2) : XOR E : JP P,loop: counts passes (41 cycles each, with the
  //     M1 waits) until the input changes from E's bit 7;
  //   - the window: IN A,(&A2) : XOR E : JP P,quiet ... DJNZ: B passes of 62 cycles, counting the edges in them.
  // Where the next edge is further off than a few passes, the passes before it are made at once: C (or B) and R step
  // as they would, and the tape moves on by their time. The loop then meets the edge itself, so every bit is read
  // from the signal with the count it would have had, in a fraction of the time.
  static constexpr int kTimerPass = 41, kWindowPass = 62, kMarginPasses = 3;

  void find_tape_loops() {
    const auto& b = setup_.bios;
    for (std::size_t i = 0; i + 12 < 0x4000; ++i) {
      if (b[i] == 0x0C && b[i + 1] == 0x28 && b[i + 3] == 0xDB && b[i + 4] == 0xA2 && b[i + 5] == 0xAB &&
          b[i + 6] == 0xF2 && (b[i + 7] | (b[i + 8] << 8)) == static_cast<int>(i)) {
        timer_loop_ = static_cast<int>(i);
      }
      if (b[i] == 0xDB && b[i + 1] == 0xA2 && b[i + 2] == 0xAB && b[i + 3] == 0xF2 && b[i + 6] == 0x7B &&
          b[i + 7] == 0x2F && b[i + 8] == 0x5F && b[i + 9] == 0x0C && b[i + 10] == 0x10) {
        window_loop_ = static_cast<int>(i);
      }
    }
  }

  void step_r(int m1s) {
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + m1s) & 0x7F));
  }

  void accelerate(std::uint16_t a) {
    if (read_[0] != setup_.bios.data() || cpu_.IFF1()) {
      return; // (the BIOS's own loops, with interrupts off as TAPION leaves them)
    }
    const auto t = now();
    // (both loops wait while the input matches E's bit 7: if it already differs, the first pass sees it)
    if (deck_.ear_bit(t) != ((cpu_.Regs[Cpu::E] & 0x80) != 0)) {
      return;
    }
    const auto to_edge = deck_.cycles_to_next_edge(t);
    if (to_edge < 0) {
      return;
    }
    if (a == timer_loop_) {
      const int c = cpu_.Regs[Cpu::C];
      auto passes = to_edge / kTimerPass - kMarginPasses;
      passes = std::min<std::int64_t>(passes, 254 - c); // (C mustn't reach the loop's overflow exit early)
      if (passes <= 0) {
        return;
      }
      cpu_.Regs[Cpu::C] = static_cast<std::uint16_t>(c + passes);
      step_r(static_cast<int>(passes) * 5);
      deck_.advance(t, passes * kTimerPass);
    } else {
      const int b = cpu_.Regs[Cpu::B] == 0 ? 256 : cpu_.Regs[Cpu::B];
      auto passes = std::min<std::int64_t>(to_edge / kWindowPass - kMarginPasses, b - 1);
      if (passes <= 0) {
        return;
      }
      cpu_.Regs[Cpu::B] = static_cast<std::uint16_t>((b - passes) & 0xFF);
      step_r(static_cast<int>(passes) * 8);
      deck_.advance(t, passes * kWindowPass);
    }
    ++accelerated_;
  }

  // ---- the joysticks and keyboard ----

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < msx::kMatrix.size(); ++row) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        if (input.pressed(static_cast<std::size_t>(key_index_[row][bit]))) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      matrix_[row] = bits;
    }
    if (mouse_port_ >= 0) {
      mouse_.move(input.axis(mouse_axes_[0]), input.axis(mouse_axes_[1]), input.pressed(mouse_buttons_[0]),
                  input.pressed(mouse_buttons_[1]));
    }
    for (std::size_t p = 0; p < 2; ++p) {
      if (static_cast<int>(p) == mouse_port_) {
        continue;
      }
      std::uint8_t v = 0xFF;
      for (std::size_t b = 0; b < 6; ++b) {
        if (input.pressed(stick_index_[p][b])) {
          v = static_cast<std::uint8_t>(v & ~(1u << b));
        }
      }
      stick_[p] = v;
    }
  }

  // ---- power and reset ----

  void power_on() {
    // The MSX2+'s cold-start latch at &F4: the BIOS reads it to tell a reset from a power-on (seen at &146A). The
    // FS-A1WX's latch is inverted (its BIOS complements what it reads and writes), so it powers on as &FF.
    boot_status_ = setup_.tc8566 && !setup_.turbo ? 0xFF : 0x00;
    // RAM at power-on: a fixed pattern (&00 and &FF in alternate 128-byte runs), so runs repeat
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    if (v9938_) {
      v9938_->power_on(vdp_frame_end_ - v9938_->frame_dots());
    } else {
      vdp_.power_on();
    }
    psg_.reset();
    mouse_.reset();
    reset_machine();
  }

  // The reset button: the CPU, the VDP, the PSG and the PPI reset (all slots back to 0), the cartridges' mappers too.
  void reset_machine() {
    cpu_.ResetLine();
    if (v9938_) {
      v9938_->reset();
    } else {
      vdp_.reset();
    }
    psg_.update(synth_, static_cast<int>(sound_time()));
    psg_.reset();
    if (own_fm()) {
      fm_.run_to(static_cast<int>(sound_time()), synth_);
      fm_.reset();
    }
    if (turbo_) {
      reset_turbo();
    }
    ppi_.reset();
    sub_.fill(0);
    mapper_ = {3, 2, 1, 0};
    kanji_address_.fill(0);
    for (auto& c : cart_) {
      if (c.loaded()) {
        c.reset();
      }
    }
    motor_ = false;
    flash_block_ = -1;
    if (disk_) {
      disk_->reset(now());
    }
    page();
    next_sync_ = now();
  }

  void reset_turbo() {
    auto& t = *turbo_;
    boot_status_ = 0; // (the S1990 holds the latch, and the BIOS starts afresh from a reset)
    t.engine.reset(now());
    t.cpu.reset();
    t.firmware.reset();
    t.pcm.reset(sound_time() + frame_base_, frame_base_, synth_);
    check_silence();
    t.music.run_to(static_cast<int>(sound_time()), synth_);
    t.music.reset();
    t.lights = 0;
    if (t.midi) {
      t.midi->run_to(now());
      t.midi->reset(now());
    }
  }

  // ---- the memory map: the primary slot register (the PPI's port A, 2 bits per 16K page) and, for an expanded
  // slot, its secondary register at &FFFF ----

  [[nodiscard]] std::size_t slot_of(std::size_t page16) const {
    const int a8 = ppi_.dir_a_input() ? 0 : ppi_.port_a_bus();
    return static_cast<std::size_t>((a8 >> (page16 * 2)) & 3);
  }

  void page() {
    // An MSX turbo R in its DRAM mode: the top 64K of the memory holds the BIOS, the sub-ROM and the first half of
    // Kanji BASIC (the BIOS copied them there), read in place of the ROMs and written by nobody.
    const std::uint8_t* const copies = turbo_ && turbo_->engine.dram() ? ram_.data() + ram_.size() - 0x10000 : nullptr;
    for (std::size_t p = 0; p < 8; ++p) {
      const auto ps = slot_of(p / 2);
      const auto ss = expanded_[ps] ? static_cast<std::size_t>((sub_[ps] >> ((p / 2) * 2)) & 3) : 0;
      const auto dev = layout_[ps][ss][p];
      read_[p] = nullptr;
      write_[p] = nullptr;
      cart_of_[p] = 2;
      speed_[p] = devices::R800Memory::Rom;
      switch (dev) {
      case Dev::Bios:
        read_[p] = (copies != nullptr ? copies : setup_.bios.data()) + p * kPage;
        speed_[p] = copies != nullptr ? devices::R800Memory::Fast : devices::R800Memory::Rom;
        break;
      case Dev::Logo:
        read_[p] = setup_.logo.data() + (p - 4) * kPage;
        break;
      case Dev::SubRom:
        read_[p] = (copies != nullptr ? copies + 0x8000 : setup_.sub_rom.data()) + p * kPage;
        speed_[p] = copies != nullptr ? devices::R800Memory::Fast : devices::R800Memory::Rom;
        break;
      case Dev::Kanji:
        if (copies != nullptr && p < 4) {
          read_[p] = copies + 0xC000 + (p - 2) * kPage;
          speed_[p] = devices::R800Memory::Fast;
        } else {
          read_[p] = setup_.kanji_basic.data() + (p - 2) * kPage;
        }
        break;
      case Dev::Ram: {
        // an MSX2's memory mapper: the 16K segment its page register names (wrapping at the RAM fitted); an MSX1's
        // RAM at the top of the address space
        const std::size_t offset =
            v9938_ ? ((mapper_[p / 2] * 2 + (p & 1)) * kPage) & (ram_.size() - 1) : p * kPage - (0x10000 - ram_.size());
        auto* r = ram_.data() + offset;
        read_[p] = r;
        write_[p] = copies != nullptr && r >= copies ? nullptr : r;
        speed_[p] = devices::R800Memory::Fast;
        break;
      }
      case Dev::Music:
        read_[p] = setup_.music_rom.data() + (p - 2) * kPage;
        break;
      case Dev::Option:
        read_[p] = setup_.option_rom.data() + (p - 2) * kPage;
        break;
      case Dev::Firmware:
        if (p == 3) {
          cart_of_[p] = kFirmwarePage; // (the mapper's registers)
        } else {
          std::tie(read_[p], write_[p]) = firmware_window(p);
        }
        break;
      case Dev::Cart0:
      case Dev::Cart1: {
        const std::size_t c = dev == Dev::Cart0 ? 0 : 1;
        speed_[p] = devices::R800Memory::External;
        if (cart_[c].loaded()) {
          cart_of_[p] = c;
        } else {
          read_[p] = empty_.data();
        }
        break;
      }
      case Dev::DiskRom:
        // At &8000-&BFFF the controller's registers show alone, where MSX-DOS 1's driver polls them (&F0D3 reading
        // &BFF4). With the ROM there too, the BIOS starts it twice, and the memory for four drives is taken from under
        // Seed of Dragon, Fray, Illusion City (turbo R) and Aleste (MSX2); Twinkle Star says there are too many drives.
        if (p == 4) {
          read_[p] = empty_.data();
        } else if (p == 2 || p == 4) {
          read_[p] = disk_rom_.data() + disk_->rom_bank() * 0x4000; // (&4000-&5FFF: the ROM alone)
        } else {
          cart_of_[p] = kDiskPage; // (&6000-&7FFF: the registers at its top)
        }
        break;
      default:
        read_[p] = empty_.data();
        break;
      }
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Msx* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
    next_sync_ = now();
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    flash_block_ = -1;
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_ = now();
  }

  // ---- flash loading: the BIOS's TAPION (&00E1: find a block's header) and TAPIN (&00E4: read a byte) answered
  // from the tape's blocks (a CAS file's or a TSX's data) without playing it ----
  static constexpr std::uint16_t kTapion = 0x00E1, kTapin = 0x00E4;

  void on_exec_fetch(std::uint16_t a) {
    if (accelerate_ && deck_.playing() && (a == timer_loop_ || a == window_loop_)) {
      accelerate(a);
      return;
    }
    if (!flash_load_ || read_[0] != setup_.bios.data()) {
      return; // (the BIOS isn't in at &0000)
    }
    if (a == kTapion) {
      flash_tapion();
    } else if (a == kTapin) {
      flash_tapin();
    }
  }

  // The block with data the head is at (the next one if it has started on it), or -1.
  [[nodiscard]] int next_data_block() const {
    const auto& blocks = deck_.blocks();
    int b = deck_.current_block();
    if (b < 0) {
      return -1;
    }
    if (deck_.position() > 0) {
      ++b;
    }
    while (b < static_cast<int>(blocks.size()) && blocks[static_cast<std::size_t>(b)].data.empty()) {
      ++b;
    }
    return b < static_cast<int>(blocks.size()) ? b : -1;
  }

  void bios_return(bool carry) {
    auto& c = cpu_;
    auto sp = c.reg16(Cpu::SPl, Cpu::SPh);
    const auto pc = static_cast<std::uint16_t>(read(sp) | (read(static_cast<std::uint16_t>(sp + 1)) << 8));
    c.set_reg16(Cpu::SPl, Cpu::SPh, static_cast<std::uint16_t>(sp + 2));
    c.set_reg16(Cpu::PCl, Cpu::PCh, pc);
    c.Regs[Cpu::F] = static_cast<std::uint16_t>(carry ? (c.Regs[Cpu::F] | 1) : (c.Regs[Cpu::F] & ~1));
  }

  void flash_tapion() {
    if (!deck_.loaded() || deck_.playing()) {
      return; // (a tape playing: the BIOS reads the signal)
    }
    const int b = next_data_block();
    if (b < 0) {
      return; // (nothing left with bytes: the BIOS waits for a header, as on the machine)
    }
    flash_block_ = b;
    flash_pos_ = 0;
    deck_.set_current_block(b);
    cpu_.SetIFF1(false); // (TAPION leaves interrupts off for TAPIN)
    cpu_.SetIFF2(false);
    bios_return(false);
    ++flash_loads_;
    next_sync_ = now();
  }

  void flash_tapin() {
    if (flash_block_ < 0 || deck_.playing() || flash_block_ >= static_cast<int>(deck_.blocks().size())) {
      return;
    }
    const auto& data = deck_.blocks()[static_cast<std::size_t>(flash_block_)].data;
    if (static_cast<std::size_t>(flash_pos_) >= data.size()) {
      bios_return(true); // (past the block's end: a read error, as the following silence would give)
      return;
    }
    cpu_.Regs[Cpu::A] = data[static_cast<std::size_t>(flash_pos_++)];
    if (static_cast<std::size_t>(flash_pos_) >= data.size()) {
      // the block read: the head moves on to the next
      deck_.set_current_block(std::min(flash_block_ + 1, static_cast<int>(deck_.blocks().size()) - 1));
    }
    bios_return(false);
    next_sync_ = now();
  }

  // ---- MediaBay: the cartridges and the tape ----

  static constexpr std::size_t kCart0Slot = 0, kCart1Slot = 1, kNoSlot = ~std::size_t{0};
  std::size_t tape_slot_ = 2, first_disk_ = 3; // (an MSX turbo R: no tape, the disks at 2)

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_ && slot >= first_disk_ && slot < media_slots_.size();
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    disk_->drive(static_cast<int>(d)).disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = msx::load_msx_disk(image);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - first_disk_;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kCart0Slot || slot == kCart1Slot) {
      auto& c = cart_[slot];
      keep_sram(c);
      const Mapper m = cart_auto_[slot] ? msx::guess_mapper(image) : cart_mapper_[slot];
      c.load(std::move(image), m, std::move(name));
      c.scc().set_volume(scc_volume_);
      restore_sram(c);
      power_on(); // (a cartridge changed with the power on would crash the machine: it starts again)
      return 0;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such slot on this MSX");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = devices::is_msx_cas(image) ? devices::read_msx_cas(image) : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      disk_->catch_up(now());
      disks_[slot - first_disk_].set_current(index);
      load_drive(slot - first_disk_);
      disk_->disk_changed(static_cast<int>(slot - first_disk_));
      return;
    }
    if (slot == kCart0Slot || slot == kCart1Slot) {
      if (!index && cart_[slot].loaded()) {
        keep_sram(cart_[slot]);
        cart_[slot].eject();
        fit_fm_pac();
        power_on();
      }
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - first_disk_];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - first_disk_] = q.current();
      return;
    }
    if (slot == kCart0Slot || slot == kCart1Slot) {
      select(slot, std::nullopt);
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - first_disk_].names();
    }
    if (slot == kCart0Slot || slot == kCart1Slot) {
      return cart_[slot].loaded() ? std::vector<std::string>{cart_[slot].name()} : std::vector<std::string>{};
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - first_disk_].current();
    }
    if (slot == kCart0Slot || slot == kCart1Slot) {
      return cart_[slot].loaded() ? std::optional<std::size_t>(0) : std::nullopt;
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    flash_block_ = -1;
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - first_disk_].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - first_disk_].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - first_disk_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *q.entries()[index].value;
      if (auto captured = devices::written_capture(disk, q.entries()[index].name)) {
        return captured;
      }
      return devices::checked_disk(disk, msx::dsk_from_flux(disk), "dsk", msx::load_msx_disk);
    }
    if (slot != tape_slot_ || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- SaveRam: the cartridges' battery-backed RAM, every game's kept in one file by its ROM's hash ----
  //
  // The file: for each game, its ROM's hash (8 bytes), its RAM's size (4) and the RAM. A cartridge put in gets its
  // RAM back from it; the file is written with every game's.

  void keep_sram(const Cartridge& c) {
    if (c.loaded() && c.has_sram()) {
      sram_library_[c.hash()] = c.sram();
    }
  }
  void restore_sram(Cartridge& c) {
    if (!c.has_sram()) {
      return;
    }
    if (const auto it = sram_library_.find(c.hash()); it != sram_library_.end()) {
      c.load_sram(it->second);
    }
  }
  [[nodiscard]] std::string save_ram_name() const override { return "MSX-cartridge-sram"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    // Keep the original record format. Hash zero identifies the RTC's two
    // banks of 13 nibbles and survives opening the same library on MSX1.
    auto library = sram_library_;
    if (v9938_)
      library[0] = {rtc_.ram().begin(), rtc_.ram().end()};
    if (turbo_) {
      library[turbo_->sram.size()] = turbo_->sram; // (its size its key: the two models' differ)
    }
    for (const auto& c : cart_) {
      if (c.loaded() && c.has_sram()) {
        library[c.hash()] = c.sram();
      }
    }
    std::vector<std::uint8_t> out;
    for (const auto& [hash, ram] : library) {
      for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>(hash >> (8 * i)));
      }
      const auto size = static_cast<std::uint32_t>(ram.size());
      for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>(size >> (8 * i)));
      }
      out.insert(out.end(), ram.begin(), ram.end());
    }
    return out;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    sram_library_.clear();
    rtc_.ram().fill(0);
    std::size_t i = 0;
    while (i + 12 <= data.size()) {
      std::uint64_t hash = 0;
      for (int k = 0; k < 8; ++k) {
        hash |= static_cast<std::uint64_t>(data[i + static_cast<std::size_t>(k)]) << (8 * k);
      }
      std::uint32_t size = 0;
      for (int k = 0; k < 4; ++k) {
        size |= static_cast<std::uint32_t>(data[i + 8 + static_cast<std::size_t>(k)]) << (8 * k);
      }
      i += 12;
      if (size > data.size() - i) {
        break;
      }
      sram_library_[hash].assign(data.begin() + static_cast<std::ptrdiff_t>(i),
                                 data.begin() + static_cast<std::ptrdiff_t>(i + size));
      i += size;
    }
    if (v9938_ && sram_library_.contains(0) && sram_library_[0].size() == rtc_.ram().size())
      std::copy_n(sram_library_[0].begin(), rtc_.ram().size(), rtc_.ram().begin());
    if (turbo_) {
      const auto it = sram_library_.find(turbo_->sram.size());
      if (it != sram_library_.end() && it->second.size() == turbo_->sram.size()) {
        std::ranges::copy(it->second, turbo_->sram.begin());
      }
    }
    for (auto& c : cart_) {
      restore_sram(c);
    }
  }

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    for (const auto& c : cart_) {
      if (c.loaded()) {
        CartridgeInfo::Report r;
        r.name = c.name();
        r.type = msx::mapper_name(c.mapper());
        r.rom = c.describe_rom();
        r.ram = c.has_sram() ? std::to_string(c.sram_size() / 1024) + "K" : std::string();
        return r;
      }
    }
    return std::nullopt;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    CartridgeInfo::Live live;
    for (std::size_t s = 0; s < 2; ++s) {
      const auto& c = cart_[s];
      if (!c.loaded() || c.mapper() == Mapper::Plain) {
        continue;
      }
      const auto b = c.banks();
      std::string banks;
      const auto k = c.mapper();
      const int windows = k == Mapper::Ascii16 || k == Mapper::Ascii16Sram || k == Mapper::RType ||
                                  k == Mapper::CrossBlaim || k == Mapper::HarryFox
                              ? 2
                              : 4;
      for (int i = 0; i < windows; ++i) {
        banks += (i ? " " : "") + std::to_string(b[static_cast<std::size_t>(i)]);
      }
      live.values.push_back({"Slot " + std::to_string(s + 1) + " banks", banks});
      if (c.has_scc()) {
        live.lines.push_back({"SCC",
                              c.scc().scc_plus() ? "The SCC+ is mapped in at &B800" : "The SCC is mapped in at &9800",
                              c.scc_enabled()});
      }
    }
    return live;
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return deck_.playing() || (disk_ && disk_->busy()); }
  [[nodiscard]] std::string light_label() const override { return disk_ && disk_->busy() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the disk drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "3.5inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 3;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_->drive_count(); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = disk_->drive(drive).disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return msx::keyboard_rows(setup_.layout, turbo_ != nullptr);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"msx"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if ((ppi_.port_c_latch() & 0x40) == 0) {
      lit.emplace_back("Key Caps");
    }
    if (turbo_ && (turbo_->lights & 0x01) != 0) {
      lit.emplace_back("Key Pause");
    }
    return lit;
  }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Ay;
    c.clock = kPsgHz;
    c.ay_type = psg_.variant() == devices::Ay3891x::Variant::YM2149 ? 0x10 : 0x00;
    return {c};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return logged_cycles_; }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Ay) {
      return {};
    }
    std::vector<std::uint8_t> out;
    for (const int r : psg_.registers()) {
      out.push_back(static_cast<std::uint8_t>(r));
    }
    return out;
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    if (turbo_ && turbo_->engine.r800()) {
      return r800_registers();
    }
    const auto& c = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"Slots", static_cast<std::uint64_t>(ppi_.dir_a_input() ? 0 : ppi_.port_a_bus()), 8},
            {"PPI C", static_cast<std::uint64_t>(ppi_.port_c_latch()), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (turbo_ && turbo_->engine.r800() && name != "Slots" && name != "PPI C") {
      return set_r800_register(name, value);
    }
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& p : kPairs) {
      if (name == p.name) {
        c.set_reg16(p.lo, p.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& s : kSingles) {
      if (name == s.name) {
        c.Regs[s.r] = v8;
        return true;
      }
    }
    if (name == "Slots") {
      ppi_.write(0, static_cast<int>(v8));
      return true;
    }
    if (name == "PPI C") {
      ppi_.write(2, static_cast<int>(v8));
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  // The debugger's hooks for an instruction of the R800's. (Its R800-only instructions show as the Z80's no-ops.)
  void on_r800_exec(std::uint16_t pc) {
    const auto& r = turbo_->cpu.regs;
    if (trace_sink_) {
      static constexpr char kHex[] = "0123456789ABCDEF";
      std::string line = "R800";
      const auto add = [&line](const char* name, unsigned value) {
        line += name;
        for (int shift = 12; shift >= 0; shift -= 4) {
          line += kHex[(value >> shift) & 15];
        }
      };
      add(" AF:", static_cast<unsigned>((r.a << 8) | r.f));
      add(" BC:", r.bc);
      add(" DE:", r.de);
      add(" HL:", r.hl);
      add(" IX:", r.ix);
      add(" IY:", r.iy);
      add(" SP:", r.sp);
      trace_sink_({devices::z80_trace_disassembly(pc, peek()), std::move(line)});
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, r.sp, false});
    }
  }
  [[nodiscard]] std::vector<RegisterValue> r800_registers() const {
    const auto& r = turbo_->cpu.regs;
    return {{"A", r.a, 8},
            {"F", r.f, 8},
            {"AF", static_cast<std::uint64_t>((r.a << 8) | r.f), 16},
            {"BC", r.bc, 16},
            {"DE", r.de, 16},
            {"HL", r.hl, 16},
            {"IX", r.ix, 16},
            {"IY", r.iy, 16},
            {"SP", r.sp, 16},
            {"PC", r.pc, 16},
            {"I", r.i, 8},
            {"R", r.r, 8},
            {"Shadow AF", r.af2, 16},
            {"Shadow BC", r.bc2, 16},
            {"Shadow DE", r.de2, 16},
            {"Shadow HL", r.hl2, 16},
            {"IM", static_cast<std::uint64_t>(r.mode), 8},
            {"IFF1", r.iff1 ? 1u : 0u, 1},
            {"IFF2", r.iff2 ? 1u : 0u, 1},
            {"Slots", static_cast<std::uint64_t>(ppi_.dir_a_input() ? 0 : ppi_.port_a_bus()), 8},
            {"PPI C", static_cast<std::uint64_t>(ppi_.port_c_latch()), 8}};
  }
  bool set_r800_register(std::string_view name, std::uint64_t value) {
    auto& r = turbo_->cpu.regs;
    const auto wide = static_cast<std::uint16_t>(value);
    const auto narrow = static_cast<std::uint8_t>(value);
    const std::array<std::pair<std::string_view, std::uint16_t*>, 7> pairs = {{{"BC", &r.bc},
                                                                               {"DE", &r.de},
                                                                               {"HL", &r.hl},
                                                                               {"IX", &r.ix},
                                                                               {"IY", &r.iy},
                                                                               {"SP", &r.sp},
                                                                               {"PC", &r.pc}}};
    for (const auto& [key, target] : pairs) {
      if (name == key) {
        *target = wide;
        return true;
      }
    }
    if (name == "AF") {
      r.a = static_cast<std::uint8_t>(wide >> 8);
      r.f = narrow;
      return true;
    }
    const std::array<std::pair<std::string_view, std::uint8_t*>, 4> singles = {
        {{"A", &r.a}, {"F", &r.f}, {"I", &r.i}, {"R", &r.r}}};
    for (const auto& [key, target] : singles) {
      if (name == key) {
        *target = narrow;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t a) { return peek_bus(a); };
  }

  // ---- MemoryDomains: RAM, the CPU's view, the video RAM, the BIOS, the cartridges ----

  struct SystemBusDomain final : MemoryDomain {
    Msx* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto p = static_cast<std::size_t>((a & 0xFFFF) >> 13);
      if (m->write_[p] != nullptr) {
        m->write_[p][a & (kPage - 1)] = v;
      }
    }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const Msx* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return m->v9938_ ? 48 : 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      if (m->v9938_)
        return a < 47 ? m->v9938_->reg(int(a)) : m->v9938_->status();
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartDomain final : MemoryDomain {
    const Msx* m = nullptr;
    std::size_t slot = 0;
    std::string label;
    [[nodiscard]] std::string_view name() const override { return label; }
    [[nodiscard]] std::uint64_t size() const override {
      return std::max<std::uint64_t>(1, m->cart_[slot].rom().size());
    }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      const auto rom = m->cart_[slot].rom();
      return a < rom.size() ? rom[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bios_domain_.rebind(setup_.bios);
      vram_domain_.rebind(v9938_ ? v9938_->vram() : vdp_.vram());
      bus_domain_.m = this;
      for (std::size_t c = 0; c < 2; ++c) {
        cart_domain_[c].m = this;
        cart_domain_[c].slot = c;
        cart_domain_[c].label = "Cartridge " + std::to_string(c + 1) + " ROM";
      }
      vdp_regs_domain_.m = this;
      domain_ptrs_ = {&ram_domain_,     &bus_domain_,     &vram_domain_,    &bios_domain_,
                      &cart_domain_[0], &cart_domain_[1], &vdp_regs_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  devices::Ppi8255<Msx> ppi_;
  Tms9918 vdp_;
  // the MSX2's: the video chip in place of vdp_ (null on an MSX1), the clock, the MSX2+'s cold-start latch, the
  // memory mapper's four page registers and the kanji ROM's two address counters
  std::unique_ptr<devices::V9938> v9938_;
  devices::Rp5c01 rtc_;
  std::uint8_t boot_status_ = 0;
  std::array<std::uint8_t, 4> mapper_{};
  std::array<unsigned, 2> kanji_address_{};
  devices::Ay3891x psg_;
  static constexpr int kPsgHz = 1'789'773; // (the CPU's clock / 2; the PSG is run at exactly half the CPU's)
  devices::StereoSynth synth_;
  std::array<Cartridge, 2> cart_;
  std::array<Mapper, 2> cart_mapper_{Mapper::Plain, Mapper::Plain};
  std::array<bool, 2> cart_auto_{true, true};
  int scc_volume_ = 75;
  std::map<std::uint64_t, std::vector<std::uint8_t>> sram_library_; // the games' battery RAM, by ROM hash
  std::vector<std::uint8_t> ram_, empty_;
  // the disk interface (when fitted) and its ROM; its drives' queues
  std::unique_ptr<msx::DiskInterface> disk_;
  std::vector<std::uint8_t> disk_rom_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  // cart_of_: the disk ROM's register page, and the turbo R's firmware mapper's
  static constexpr std::size_t kDiskPage = 3, kFirmwarePage = 4;
  std::unique_ptr<TurboR> turbo_; // an MSX turbo R's, else null
  devices::Ym2413 fm_;            // the FM music of any other machine
  bool fm_built_in_ = false;
  std::vector<std::uint8_t> fm_pac_; // the ROM of the setting's FM-PAC, else empty
  std::size_t btn_pause_ = 0;
  std::array<devices::R800Memory, 8> speed_{};
  std::int64_t frame_end_ = 0; // this frame's length in cycles
  // the slots: what each primary slot (and its secondary slots, when expanded) holds in each 8K page
  std::array<std::array<std::array<Dev, 8>, 4>, 4> layout_{};
  std::array<bool, 4> expanded_{};
  std::array<std::uint8_t, 4> sub_{};
  std::array<const std::uint8_t*, 8> read_{};
  std::array<std::uint8_t*, 8> write_{};
  std::array<std::size_t, 8> cart_of_{}; // a page's cartridge (0, 1), or 2
  // the keyboard and joysticks (active low)
  std::array<std::uint8_t, 11> matrix_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint8_t, 2> stick_{0xFF, 0xFF};
  bool click_ = false, tape_out_ = false, motor_ = false;
  int click_level_ = 0, click_amp_ = 3000;
  std::uint8_t printer_data_ = 0;
  bool printer_strobe_ = false;
  std::int64_t frame_base_ = 0;    // the cycles of the frames before this one
  std::int64_t vdp_frame_end_ = 0; // the dot at which this frame ends
  std::int64_t next_sync_ = 0;
  std::int64_t psg_time_ = 0; // when the PSG's port is being read (for the tape)
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the tape
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, kCpuHzExact / 3'500'000.0}; // tape timings are 3.5 MHz T-states
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true, flash_load_ = false, accelerate_ = true;
  int flash_block_ = -1, flash_pos_ = 0;   // the block TAPION found, and TAPIN's place in it
  std::uint64_t flash_loads_ = 0;          // (not state: for tests)
  std::uint64_t accelerated_ = 0;          // (loop runs skipped: not state)
  int timer_loop_ = -1, window_loop_ = -1; // the BIOS's tape loops (found in it), or -1
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the TV's decoder (cosmetic: not state)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 11> key_index_{};
  std::array<std::array<std::size_t, 6>, 2> stick_index_{};
  int mouse_port_ = -1; // the joystick port (0, 1) with a mouse in it, or -1
  std::array<std::size_t, 2> mouse_axes_{}, mouse_buttons_{};
  devices::MsxMouse mouse_{3'579'545};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // the printer: what it printed this frame (emu::Printer; output only)
  bool printer_fitted_ = false;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // sound chip logging (not state)
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;
  std::span<const std::int16_t> audio_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain bios_domain_{"BIOS ROM", {}, false};
  std::array<CartDomain, 2> cart_domain_;
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"cart1", "Cartridge slot 1", {"rom", "mx1", "mx2", "bin"}, false},
                                      {"cart2", "Cartridge slot 2", {"rom", "mx1", "mx2", "bin"}, false},
                                      {"tape", "Tape", {"cas", "tsx", "tzx", "wav", "csw"}}};
};

// Every M1 cycle (an opcode or prefix fetch, an interrupt acknowledge) has one wait state: the MSX engine pulls
// /WAIT for a cycle on each.
std::uint8_t Link::FetchMemory(std::uint16_t a) {
  ++m->cpu_.TotalExecutedCycles;
  return m->read(a);
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  // the CPU's data reads (not its opcode fetches): the debugger's Read watchpoints
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::IRQACKCallback() { ++m->cpu_.TotalExecutedCycles; }
void Link::OnExecFetch(std::uint16_t a) {
  if ((m->flash_load_ && (a == Msx::kTapion || a == Msx::kTapin)) ||
      (m->accelerate_ && (a == m->timer_loop_ || a == m->window_loop_))) [[unlikely]] {
    m->on_exec_fetch(a);
  }
}

// ---- the R800's view: the clock the machine keeps is the Z80's, brought up to the R800's at every access ----

devices::R800Memory R800Link::speed(std::uint16_t address) const { return m->speed_[address >> 13]; }
std::uint8_t R800Link::read(std::uint16_t address) {
  m->cpu_.TotalExecutedCycles = m->turbo_->cpu.cycles >> 1;
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(address, false);
  }
  return m->read(address);
}
void R800Link::write(std::uint16_t address, std::uint8_t value) {
  m->cpu_.TotalExecutedCycles = m->turbo_->cpu.cycles >> 1;
  m->write(address, value);
}
std::uint8_t R800Link::in(std::uint16_t port) {
  m->cpu_.TotalExecutedCycles = m->turbo_->cpu.cycles >> 1;
  return m->in(port);
}
void R800Link::out(std::uint16_t port, std::uint8_t value) {
  m->cpu_.TotalExecutedCycles = m->turbo_->cpu.cycles >> 1;
  m->out(port, value);
}
void R800Link::on_exec(std::uint16_t pc) {
  if (m->cpu_.TraceCallback) [[unlikely]] {
    m->on_r800_exec(pc);
  }
}

class MsxFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"europe", "MSX1 (Europe)", "A European MSX1 (Sony HB-10P style).", {{"model", s("Europe")}}},
        {"usa", "MSX1 (America)", "An American MSX1 (Spectravideo SVI-728).", {{"model", s("USA")}}},
        {"japan", "MSX1 (Japan)", "A Japanese MSX1.", {{"model", s("Japan")}}},
        {"nms8245", "Philips NMS 8245", "Philips's MSX2 with a disk drive.", {{"model", s("NMS8245")}}},
        {"hbf1xd", "Sony HB-F1XD", "Sony's MSX2 with a disk drive.", {{"model", s("HBF1XD")}}},
        {"nms8245fm",
         "Philips NMS 8245 with an FM-PAC",
         "Philips's MSX2 with the FM music cartridge in slot 2.",
         {{"model", s("NMS8245")}, {"fm_pac", s("Slot2")}}},
        {"fsa1", "Panasonic FS-A1", "Panasonic's MSX2.", {{"model", s("FSA1")}}},
        {"fsa1wx", "Panasonic FS-A1WX", "Panasonic's MSX2+.", {{"model", s("FSA1WX")}}},
        {"hbf1xv", "Sony HB-F1XV", "Sony's MSX2+.", {{"model", s("HBF1XV")}}},
        {"fsa1st", "Panasonic FS-A1ST", "Panasonic's first MSX turbo R.", {{"model", s("FSA1ST")}}},
        {"fsa1gt", "Panasonic FS-A1GT", "Panasonic's MSX turbo R with MIDI.", {{"model", s("FSA1GT")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"msx",
                                "MSX",
                                "MSX",
                                "MSX",
                                "Vitrine contributors",
                                "MSX1, MSX2, MSX2+ and MSX turbo R with Philips NMS 8245, Sony HB-F1XD and HB-F1XV, "
                                "Panasonic FS-A1, FS-A1WX, FS-A1ST and FS-A1GT, and C-BIOS.",
                                "ASCII / Microsoft", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9929A", "General Instrument AY-3-8910", "64K",
         "cartridge, cassette, disk"},
        {"USA|Japan|CBIOS2EU|CBIOS2JP", "", "Texas Instruments TMS9918A", "", "", ""},
        {"CBIOS2EU|CBIOS2JP|CBIOS2P|NMS8245|FSA1", "", "Yamaha V9938", "General Instrument AY-3-8910", "", ""},
        {"NMS8245", "", "", "Yamaha YM2149", "128K", "cartridge, cassette, 3.5-inch disk (WD2793)"},
        {"HBF1XD", "", "Yamaha V9938", "Yamaha YM2149", "64K", "cartridge, cassette, 3.5-inch disk (WD2793)"},
        {"FSA1WX|HBF1XV", "", "Yamaha V9958", "Yamaha YM2149, Yamaha YM2413 (MSX-MUSIC)", "64K",
         "cartridge, cassette, 3.5-inch disk"},
        {"CBIOS2P", "", "Yamaha V9958", "General Instrument AY-3-8910, Yamaha YM2413 (MSX-MUSIC)", "", ""},
        {"FSA1ST|FSA1GT", "ASCII R800, 7.16 MHz, and Zilog Z80A, 3.58 MHz", "Yamaha V9958",
         "Yamaha YM2149, Yamaha YM2413 (MSX-MUSIC), 8-bit PCM", "256K", "cartridge, 3.5-inch disk (TC8566AF)"},
        {"FSA1GT", "", "", "", "512K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const auto kFirmware = emu::with_midi_module_firmware({
        {"msx.bios_eu",
         "MSX1 BIOS and BASIC, European (32K)",
         false,
         {{"8963fc041975f31dc2ab1019cfdd4967999de53e", 32768,
           "Sony HB-75P (UK; also the CX5M, HB-55P, MPC-100, HC-7GB, ML-F80, V-20)", S::Ideal},
          {"829c00c3114f25b3dae5157c0a238b52a3ac37db", 32768,
           "Philips VG-8020 (international; also the HX-51I, FC-200)", S::Acceptable},
          {"42252cf87deeb58181a7bfec7c874190a1351779", 32768, "Philips VG-8000 / VG-8010", S::Acceptable},
          {"5e7c8eab238712d1e18b0219c0f4d4dae180420d", 32768, "Sony HB-10P / HB-101P / HB-201P / HB-501P",
           S::Acceptable},
          {"4dad9de7c28b452351cc12910849b51bd9a37ab3", 32768, "Toshiba HX-10", S::Acceptable},
          {"e998f0c441f4f1800ef44e42cd1659150206cf79", 32768, "Philips VG-8020/20", S::Acceptable},
          {"c53b3f2c00f31683914f7452f3f4d94ae2929c0d", 32768, "Spectravideo SVI-738", S::Acceptable},
          {"38a645febd0e0fe86d594f27c2d14be995acc730", 32768, "Sony HB-75D (German keyboard)", S::Acceptable},
          {"7a4ecfad3edf3acdb21cd4365870f1917c00bb19", 32768, "Sony HB-75F (French keyboard)", S::Acceptable},
          {"ae4a6632d4456ef44603e72f5acd5bbcd6c0d124", 32768, "Philips VG-8020F (French keyboard)", S::Acceptable}}},
        {"msx.bios_us",
         "MSX1 BIOS and BASIC, American (32K)",
         false,
         {{"706dd67036baeec7127e4ccd8c8db8f6ce7d0e4c", 32768, "Yamaha CX5MU", S::Ideal},
          {"ea6a82cf8c6e65eb30b98755c8577cde8d9186c0", 32768, "Spectravideo SVI-728", S::Acceptable}}},
        {"msx.bios_jp",
         "MSX1 BIOS and BASIC, Japanese (32K)",
         false,
         {{"c7a2c5baee6a9f0e1c6ee7d76944c0ab1886796c", 32768,
           "National CF-2700 (also the CF-1200, CF-3000, CF-3300, FS-1300)", S::Ideal},
          {"302afb5d8be26c758309ca3df611ae69cced2821", 32768, "Sony HB-10 / HB-701, National CF-2000, Pioneer PX-V60",
           S::Acceptable}}},
        {"msx.disk",
         "MSX disk ROM (16K: Disk BASIC and the MSX-DOS kernel, for the WD2793 at &7FF8, Sony's and Philips's)",
         false,
         {{"c3f3ca454d66a0bc791f1d4b60e6857b44eb8755", 16384, "Philips NMS 8245 (double-sided drives)", S::Ideal},
          {"c3efedda7ab947a06d9345f7b8261076fa7ceeef", 16384, "Philips NMS 8250 (double-sided drives)", S::Acceptable},
          {"1566532146fcfc28c707753777c66585dc12418a", 16384, "Sony HB-F500P (double-sided drives)", S::Acceptable},
          {"be86a0c2004142f2e8b7d65bf03733cc3d041ec1", 16384,
           "Sony HB-701FD (its drive single-sided: 720K disks don't read)", S::Acceptable},
          {"8954e59aa79310c7b719ecf0cde1e82fb731dcd1", 16384,
           "Philips VG-8235 (its drive single-sided: 720K disks don't read)", S::Acceptable}}},
        {"msx.8245",
         "Philips NMS 8245 system ROM: BIOS, BASIC, sub-ROM and disk ROM (MSX2, 64K)",
         false,
         {{"cc57c1dcd7249ea9f8e2547244592e7d97308ed0", 65536, "NMS8245SystemROM1.08.bin", S::Ideal}}},
        {"msx.a1",
         "Panasonic FS-A1 system ROM: BIOS, BASIC, sub-ROM and firmware (MSX2, 128K)",
         false,
         {{"7bbe3f355d3129592268ae87f40ea7e3ced88f98", 131072, "Panasonic_FS-A1_firmware.rom", S::Ideal}}},
        {"msx.xd",
         "Sony HB-F1XD BIOS and MSX BASIC (MSX2)",
         false,
         {{"4ce41fcc1a603411ec4e99556409c442078f0ecf", 32768, "hb-f1xd_basic-bios2.rom", S::Ideal}}},
        {"msx.xdsub",
         "Sony HB-F1XD sub-ROM (MSX2)",
         false,
         {{"0fbd45ef3dd7bb82d4c31f1947884f411f1ca344", 16384, "hb-f1xd_msx2sub.rom", S::Ideal}}},
        {"msx.xddisk",
         "Sony HB-F1XD disk ROM (WD2793)",
         false,
         {{"12f2cc79b3d09723840bae774be48c0d721ec1c6", 16384, "hb-f1xd_disk.rom", S::Ideal}}},
        {"msx.wx",
         "Panasonic FS-A1WX BIOS and MSX BASIC (MSX2+)",
         false,
         {{"e90f80a61d94c617850c415e12ad70ac41e66bb7", 32768, "fs-a1wx_basic-bios2p.rom", S::Ideal}}},
        {"msx.plus_sub",
         "MSX2+ sub-ROM (the FS-A1WX's; the HB-F1XV's is the same)",
         false,
         {{"fe0254cbfc11405b79e7c86c7769bd6322b04995", 16384, "fs-a1wx_msx2psub.rom", S::Ideal}}},
        {"msx.wxdisk",
         "Panasonic FS-A1WX disk ROM (TC8566AF)",
         false,
         {{"bb59c849898d46a23fdbd0cc04ab35088e74a18d", 16384, "fs-a1wx_disk.rom", S::Ideal}}},
        {"msx.wxfont",
         "Panasonic FS-A1WX kanji font (JIS levels 1 and 2)",
         false,
         {{"5aff2d9b6efc723bc395b0f96f0adfa83cc54a49", 262144, "fs-a1wx_kanjifont.rom", S::Ideal}}},
        {"msx.wxkanji",
         "Panasonic FS-A1WX Kanji BASIC",
         false,
         {{"1ef3956f7f918873fb9b031339bba45d1e5e5878", 32768, "fs-a1wx_kanjibasic.rom", S::Ideal}}},
        {"msx.xv",
         "Sony HB-F1XV BIOS and MSX BASIC (MSX2+)",
         false,
         {{"174c9254f09d99361ff7607630248ff9d7d8d4d6", 32768, "f1xvbios.rom", S::Ideal}}},
        {"msx.xvdisk",
         "Sony HB-F1XV disk ROM (WD2793)",
         false,
         {{"5a4e7dbbfb759109c7d2a3b38bda9c60bf6ffef5", 16384, "f1xvdisk.rom", S::Ideal}}},
        {"msx.xvfont",
         "Sony HB-F1XV kanji font (JIS levels 1 and 2)",
         false,
         {{"218d91eb6df2823c924d3774a9f455492a10aecb", 262144, "f1xvkfn.rom", S::Ideal}}},
        {"msx.xvkanji",
         "Sony HB-F1XV Kanji BASIC",
         false,
         {{"dcc3a67732aa01c4f2ee8d1ad886444a4dbafe06", 32768, "f1xvkdr.rom", S::Ideal}}},
        {"msx.fmbasic",
         "MSX-MUSIC ROM: FM BASIC and the music BIOS (the FS-A1WX's; the HB-F1XV's is the same)",
         false,
         {{"aad42ba4289b33d8eed225d42cea930b7fc5c228", 16384, "fs-a1wx_fmbasic.rom", S::Ideal}}},
        {"msx.fmpac",
         "Panasoft FM-PAC, the FM music cartridge (64K)",
         false,
         {{"9d789166e3caf28e4742fe933d962e99618c633d", 65536, "fmpac.rom", S::Ideal}}},
        {"msx.st",
         "Panasonic FS-A1ST firmware: every ROM but the kanji font (MSX turbo R, 4 MB)",
         false,
         {{"c212b11fda13f83dafed688c54d098e7e47ab225", 4194304, "a1stfirm.rom", S::Ideal}}},
        {"msx.gt",
         "Panasonic FS-A1GT firmware: every ROM but the kanji font (MSX turbo R, 4 MB)",
         false,
         {{"e779c338eb91a7dea3ff75f3fde76b8af22c4a3a", 4194304, "a1gtfirm.rom", S::Ideal}}},
        {"msx.cb2eu",
         "C-BIOS 0.29a, MSX2 European (free; shipped in firmware/msx)",
         false,
         {{"d6aad8b5f84fe1dcd3f9018b81aa0ff3e30e4886", 32768, "cbios_main_msx2_eu.rom", S::Ideal}}},
        {"msx.cb2jp",
         "C-BIOS 0.29a, MSX2 Japanese (free; shipped in firmware/msx)",
         false,
         {{"47cc280f0d8b0611fdb1069e6fd7b854cae93546", 32768, "cbios_main_msx2_jp.rom", S::Ideal}}},
        {"msx.cbplus",
         "C-BIOS 0.29a, MSX2+ (free; shipped in firmware/msx)",
         false,
         {{"eedb8e7fa7a3add746b76a87077b3af8c2fc07aa", 32768, "cbios_main_msx2+.rom", S::Ideal}}},
        {"msx.cbsub",
         "C-BIOS 0.29a sub-ROM for MSX2 and MSX2+ (free; shipped in firmware/msx)",
         false,
         {{"2fcb40413e7d373f0f2dbdc815ce18746ddf3684", 16384, "cbios_sub.rom", S::Ideal}}},
        {"msx.cbmusic",
         "C-BIOS 0.29a's MSX-MUSIC ROM, MSX2+ (free; shipped in firmware/msx)",
         false,
         {{"5c5eb001e6a1fe29edb7abd428a3967bb388e5db", 16384, "cbios_music.rom", S::Ideal}}},
        {"msx.cb2logo",
         "C-BIOS 0.29a logo ROM, MSX2 (free; shipped in firmware/msx)",
         false,
         {{"d4e5b98ce23573669fb44447582d656e390791c0", 16384, "cbios_logo_msx2.rom", S::Ideal}}},
        {"msx.cbpluslogo",
         "C-BIOS 0.29a logo ROM, MSX2+ (free; shipped in firmware/msx)",
         false,
         {{"db2635ef7e3f8589518dca65f2e3b515edc5372d", 16384, "cbios_logo_msx2+.rom", S::Ideal}}},
        {"msx.cbios_main_eu",
         "C-BIOS 0.29a, MSX1 European (free; shipped in firmware/msx)",
         false,
         {{"baf2e9c69252fd9b350b488d89c71887b9d05eec", 32768, "cbios_main_msx1_eu.rom", S::Ideal}}},
        {"msx.cbios_main",
         "C-BIOS 0.29a, MSX1 international, 60 Hz (free; shipped in firmware/msx)",
         false,
         {{"2f997e8a57528518c82ab3693fdae243dbbcc508", 32768, "cbios_main_msx1.rom", S::Ideal}}},
        {"msx.cbios_main_jp",
         "C-BIOS 0.29a, MSX1 Japanese (free; shipped in firmware/msx)",
         false,
         {{"933719a975a62395068b0a251dd4395b67217630", 32768, "cbios_main_msx1_jp.rom", S::Ideal}}},
        {"msx.cbios_logo",
         "C-BIOS 0.29a's logo ROM, MSX1 (free; shipped in firmware/msx)",
         false,
         {{"9fbbe400dbaf186aeba42e170d9424b032412c42", 16384, "cbios_logo_msx1.rom", S::Ideal}}},
    });
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Msx>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Esc", "Escape"},
        {"Key BS", "Backspace"},
        {"Key Tab", "Tab"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Caps", "CapsLock"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Graph", "Left Alt"},
        {"Key Code", "Right Alt"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Backslash", "\\"},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Quote", "'"},
        {"Key Backquote", "`"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Dead", "#"},
        {"Key Home", "Home"},
        {"Key Ins", "Insert"},
        {"Key Del", "Delete"},
        {"Key Select", "End"},
        {"Key Stop", "Page Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Pad *", "Keypad *"},
        {"Key Pad +", "Keypad +"},
        {"Key Pad /", "Keypad /"},
        {"Key Pad -", "Keypad -"},
        {"Key Pad .", "Keypad ."},
        {"Key Pad ,", "Keypad Enter"},
        // (F1-F5: the host's hotkeys are on the PC's F-keys; left for the on-screen keyboard and remapping)
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
      b[n + "B1"] = pad + "A";
      b[n + "B2"] = pad + "B";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& msx_factory() {
  static const MsxFactory factory;
  return factory;
}

} // namespace vitrine::cores
