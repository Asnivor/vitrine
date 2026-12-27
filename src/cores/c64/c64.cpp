// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: VIC-II Kawari (github.com/randyrossi/vicii-kawari), hdl/comp_sync.v, hdl/equalization.v and
//   hdl/serration.v (the composite sync timings in vic_sync), GPL-3.0, Copyright (c) 2022 Randy Rossi

// The Commodore 64 (see docs/c64.md). The machine is in machine.h; this is the core around it: settings,
// the controller, the firmware and the picture.

#include "cores/c64/c64.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "cores/c64/keyboard.h"
#include "cores/c64/machine.h"
#include "cores/c64/osk.h"
#include "cores/c64/program_disk.h"
#include "cores/c64/tape_media.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "devices/video/vic2/vic2_palette.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using c64::Model;

// The MEGA65 Open ROMs (firmware/c64/README.md): the fallback when Commodore's aren't found.
constexpr const char* kOpenKernal = "2ecf1bf1553bf77ba8a007a18a1a7c291d215b33";
constexpr const char* kOpenBasic = "4468852d4fde3394ca750f45d1c83914e218dac5";
constexpr const char* kOpenChargen = "466e399a5e994b52f6cef6019b32b9f6b504cd14";

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The C64 to emulate. They differ in their VIC-II (timing and colours: NTSC 60 Hz or PAL 50 Hz), "
               "their CIAs and their SID. The NTSC breadbin (6567R8) is the default.",
               "C64Ntsc",
               {{"C64Ntsc", "C64 (NTSC)"},
                {"C64Pal", "C64 (PAL)"},
                {"C64NtscEarly", "C64 (NTSC, early: 6567R56A)"},
                {"C64PalEarly", "C64 (PAL, early: 6569R1)"},
                {"C64cNtsc", "C64C (NTSC)"},
                {"C64cPal", "C64C (PAL)"},
                {"C64Gs", "C64GS (PAL console)"},
                {"C64PalN", "C64 Drean (PAL-N, Argentina)"},
                {"C64Sx", "SX-64 (PAL portable)"},
                {"MaxMachine", "Commodore MAX Machine (Ultimax)"}});
    s.add_enum("rom_set", "ROMs",
               "Commodore's own KERNAL and BASIC, or MEGA65's Open ROMs, a free replacement (shipped with "
               "Vitrine). Automatic uses Commodore's when they are found.",
               "Auto", {{"Auto", "Automatic"}, {"Commodore", "Commodore"}, {"OpenRoms", "MEGA65 Open ROMs"}});
    s.add_enum("drive", "Disk drive",
               "A disk drive on the serial bus as device 8, emulated in full (its own 6502 and DOS ROM and its "
               "mechanism): the 1541 or 1541-II (5.25\", D64 and G64), the 1571 (5.25\" double-sided, D71 and G71 "
               "as well), the 1581 (3.5\", D81), or none. The 1541 uses the 1541-II's ROM when the first one's "
               "isn't found. Automatic: a 1541-II, else a 1541, when its ROM is found (the drives' ROMs are "
               "Commodore's: see the firmware manager).",
               "Auto",
               {{"Auto", "Automatic"},
                {"1541", "Commodore 1541"},
                {"1541II", "Commodore 1541-II"},
                {"1571", "Commodore 1571"},
                {"1581", "Commodore 1581 (3.5\")"},
                {"None", "None"}});
    s.add_enum("program_load", "Program files",
               "How a program file (PRG, P00, T64) in the tape slot loads. Put in memory: at once, as LOAD would leave it, "
               "then RUN for a BASIC program. From a disk: on a disk made for it in drive 8 (a 1541), loaded with "
               "LOAD\"*\",8,1 and RUN. From the tape: the KERNAL loads it from tape at the tape's speed. Tapes (TAP) "
               "and disks always load as the machine loads them.",
               "Inject", {{"Inject", "Put in memory"}, {"Disk", "From a disk"}, {"Tape", "From the tape"}});
    s.add_enum("reu", "RAM Expansion Unit",
               "A Commodore RAM Expansion Unit on the expansion port: the 1700 (128K), 1764 (256K) or 1750 (512K), or "
               "a larger one as made since (to 16 MB). GEOS, many demos and copiers use one; a game that doesn't "
               "never sees it. Its registers are at $DF00, so a cartridge using that area conflicts.",
               "None",
               {{"None", "None"},
                {"128", "1700 (128K)"},
                {"256", "1764 (256K)"},
                {"512", "1750 (512K)"},
                {"1024", "1 MB"},
                {"2048", "2 MB"},
                {"4096", "4 MB"},
                {"8192", "8 MB"},
                {"16384", "16 MB"}});
    s.add_enum("georam", "GeoRAM",
               "A GeoRAM (Berkeley Softworks', or a clone such as the NeoRAM) on the expansion port: memory seen through "
               "a 256-byte window at $DE00, the page chosen at $DFFE/$DFFF. GEOS and some demos and utilities use it. "
               "It shares $DE00-$DFFF with cartridges and with an REU.",
               "None",
               {{"None", "None"},
                {"64", "64K"},
                {"128", "128K"},
                {"256", "256K"},
                {"512", "512K (GeoRAM)"},
                {"1024", "1 MB"},
                {"2048", "2 MB"},
                {"4096", "4 MB"}});
    for (const char* port : {"1", "2"}) {
      s.add_enum(std::string("port") + port, std::string("Control port ") + port,
                 std::string("What is plugged into control port ") + port +
                     ": a joystick, a pair of paddles (each a knob and a fire button; moving the pointer across the "
                     "picture turns paddle X, up and down paddle Y, and its buttons fire them; most paddle games "
                     "read port 1's), or Commodore's 1351 mouse in its proportional mode (GEOS, art programs: the "
                     "host's mouse moves it; most read it on port 1).",
                 "Joystick", {{"Joystick", "Joystick"}, {"Paddles", "Paddles"}, {"Mouse", "1351 mouse"}});
    }
    s.add_bool("autostart", "Start media when inserted",
               "A disk or tape put in while BASIC waits at READY. starts itself: LOAD\"*\",8,1 for a disk, LOAD with PLAY "
               "pressed for a tape, then RUN once it has loaded. The machine still loads it (every loader and copy "
               "protection works); only the typing is done for you.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the serial bus as device 4 (an MPS-801 or 1525): what is sent to it (OPEN 4,4: "
               "PRINT#4) is written to a file, as the bytes sent. A sync setting: the printer answers on the bus.",
               false);
    s.add_bool("debug_register", "Test bench register",
               "VICE's test bench register: a program's write to $D7FF is its result (shown in the Debug memory "
               "domain) instead of reaching the SID. For running test programs; off on a real C64.",
               false);
    // the SID (docs/research/sid.md): libresidfp's chip models, and its analogue settings
    s.add_enum("sid_chip", "SID",
               "The sound chip. The breadbin C64s have the 6581 (its filter dark and distorted, digis through the "
               "volume register loud); the C64C has the 8580 (a clean, bright filter; volume-register digis near "
               "silent). Automatic: the model's own. The 6581 is libresidfp's measured chip (a 6581R4AR 0687 14), "
               "the 8580 a CSG 8580R5.",
               "Auto", {{"Auto", "Automatic"}, {"6581R4AR", "MOS 6581R4AR"}, {"8580R5", "CSG 8580R5"}});
    s.add_enum("sid2", "Second SID",
               "A second SID (a stereo SID board or cartridge) at this address, heard on the right while the first "
               "is on the left; stereo SID music and demos say where they want it. The same chip as the first. "
               "$DE00 and $DF00 are the expansion port's I/O areas: there it hides 32 bytes of a cartridge's own.",
               "None", {{"None", "None"}, {"D420", "$D420"}, {"D500", "$D500"}, {"DE00", "$DE00"}, {"DF00", "$DF00"}});
    s.add_int("sid_6581_curve", "6581 filter curve",
              "The 6581's filter cutoff curve, dark (0) to bright (100); every 6581 differed. 50: the measured chip's.",
              50, 0, 100);
    s.add_int("sid_6581_range", "6581 filter range",
              "The 6581's filter cutoff range: where the curve sits, low (0) to high (100). 50: the measured chip's.",
              50, 0, 100);
    s.add_int("sid_8580_curve", "8580 filter curve",
              "The 8580's filter cutoff curve, dark (0) to bright (100). 50: libresidfp's fit.", 50, 0, 100);
    s.add_enum("sid_combined", "Combined waveforms",
               "How strongly the combined waveforms (triangle with sawtooth, pulse with either) pull their bits "
               "down: they varied chip to chip, and tunes that use them sound different.",
               "Average", {{"Average", "Average"}, {"Weak", "Weak"}, {"Strong", "Strong"}});
    s.add_enum("sid_caps", "6581 filter capacitors",
               "The two capacitors by the 6581's filter: 470 pF on the C64, 2200 pF (the 6581's data sheet, on "
               "the earliest boards), or 330 pF.",
               "470", {{"470", "470 pF"}, {"2200", "2200 pF"}, {"330", "330 pF"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "Monitor or TV",
               "What the C64 is plugged into, and the bezel drawn round it (docs/research/commodore-monitors.md): "
               "the Commodore 1702 (the C64's own monitor, from JVC), the 1701 before it, the 1084S of the C64C "
               "and Amiga years, or a TV through the RF modulator. Automatic: the 1702 for a breadbin, the 1084S "
               "for a C64C.",
               "Auto",
               {{"Auto", "Automatic"}, {"1702", "Commodore 1702"}, {"1701", "Commodore 1701"},
                {"1084S", "Commodore 1084S"}, {"TV", "TV through the modulator"}});
    s.add_enum("signal", "Signal",
               "How the picture reaches the screen, and how the monitor decodes it: the C64's own cable to the "
               "monitor's luma and chroma sockets (sharp; the colour soft, as its bandwidth is), composite (the "
               "1702's front socket, or a TV: luma and chroma share the signal, so fine detail shows false "
               "colour and dot crawl), or clean (the colours as measured, no monitor). Automatic: what the "
               "monitor chosen takes (luma and chroma for a monitor, composite for a TV). PAL monitors average "
               "each line's colour with the last (the delay line).",
               "Auto",
               {{"Auto", "Automatic"}, {"LumaChroma", "Luma and chroma (S-video)"}, {"Composite", "Composite"},
                {"Clean", "Clean (no monitor)"}});
    s.add_bool("green_screen", "Green screen (1084S)",
               "The 1084S's GREEN switch: the picture in monochrome on the green phosphor alone, for text "
               "(the luma drives the green gun). Only the 1084S has it.",
               false);
    s.add_int("h_hold", "H-Hold (1701/1702)",
              "The 1701/1702's horizontal hold knob: the line oscillator's own frequency, 50 Hz a step. Turned a "
              "little, the picture moves across; turned too far, it loses lock and tears into slanting bands.",
              0, -20, 20);
    s.add_int("v_hold", "V-Hold (1701/1702)",
              "The 1701/1702's vertical hold knob: when the field oscillator retraces by itself. Turned too far "
              "down it runs ahead of the C64's field sync and the picture rolls.",
              0, -20, 20);
    return s;
  }();
  return schema;
}

// The SID's settings from the sync settings: the model's own chip unless one is chosen.
devices::Sid::Config sid_config(const SettingsValues& s, Model model) {
  devices::Sid::Config c;
  const auto& chip = s.get_string("sid_chip");
  const bool c64c = is_c64c(model);
  c.chip = chip == "8580R5" || (chip == "Auto" && c64c) ? devices::Sid::Chip::Csg8580 : devices::Sid::Chip::Mos6581;
  c.sample_rate = static_cast<int>(kAudioSampleRate);
  c.filter_6581_curve = static_cast<double>(s.get_int("sid_6581_curve")) / 100.0;
  c.filter_6581_range = static_cast<double>(s.get_int("sid_6581_range")) / 100.0;
  c.filter_8580_curve = static_cast<double>(s.get_int("sid_8580_curve")) / 100.0;
  const auto& cws = s.get_string("sid_combined");
  c.combined = cws == "Weak"     ? devices::Sid::CombinedWaveforms::Weak
               : cws == "Strong" ? devices::Sid::CombinedWaveforms::Strong
                                 : devices::Sid::CombinedWaveforms::Average;
  const auto& caps = s.get_string("sid_caps");
  c.caps = caps == "2200" ? devices::Sid::Caps6581::Caps2200
           : caps == "330" ? devices::Sid::Caps6581::Caps330
                           : devices::Sid::Caps6581::Caps470;
  return c;
}

Model model_of(const std::string& v) {
  if (v == "C64Pal") return Model::C64Pal;
  if (v == "C64NtscEarly") return Model::C64NtscEarly;
  if (v == "C64PalEarly") return Model::C64PalEarly;
  if (v == "C64cNtsc") return Model::C64cNtsc;
  if (v == "C64cPal") return Model::C64cPal;
  if (v == "C64Gs") return Model::C64Gs;
  if (v == "C64PalN") return Model::C64PalN;
  if (v == "C64Sx") return Model::C64Sx;
  if (v == "MaxMachine") return Model::Max;
  return Model::C64Ntsc;
}

std::string sha1_of(const std::vector<std::uint8_t>& data) { return sha1_hex(std::as_bytes(std::span(data))); }

// The picture: the visible part of the VIC's frame (its vertical blanking left out, and the
// horizontal blanking by Bauer's first and last visible X), in the frame's pixels.
struct Window {
  int x = 0, width = 0;
};
Window visible_window(devices::Vic2Revision rev) {
  switch (rev) {
    case devices::Vic2Revision::Ntsc6567R56A: return {88, 412};
    case devices::Vic2Revision::Ntsc6567R8:
    case devices::Vic2Revision::Ntsc8562:
    case devices::Vic2Revision::PalN6572: return {80, 420};  // (the 65-cycle line's)
    default: return {88, 404};
  }
}

// The VIC-II's composite sync and blanking, in the frame's pixels (cycle 1 first) and rasters: from VIC-II
// Kawari (comp_sync.v, equalization.v, serration.v), the FPGA re-creation of the chips' video output.
// - the line sync: pixels 10 to `hsync_end`; the picture from 90 to `visible_end`, the rest blanked;
// - from raster `vblank_first`, nine lines: three of equalising pulses (10-30 and `eq_second` for 20 pixels;
//   the 6567R8's second 21), three of broad pulses (10 to `broad_first_end`, `eq_second` to
//   `broad_second_end`), three of equalising pulses; then a blank line.
struct VicSync {
  int hsync_end, visible_end, eq_second, eq_second_end, broad_first_end, broad_second_end, vblank_first;
};
VicSync vic_sync(devices::Vic2Revision rev) {
  switch (rev) {
    case devices::Vic2Revision::Ntsc6567R56A: return {48, 502, 266, 286, 230, 486, 14};
    case devices::Vic2Revision::Ntsc6567R8:
    case devices::Vic2Revision::Ntsc8562: return {49, 510, 270, 291, 234, 494, 14};
    case devices::Vic2Revision::PalN6572: return {49, 510, 270, 291, 234, 494, 301};  // (the 65-cycle line; PAL's field)
    default: return {48, 494, 262, 282, 227, 479, 301};
  }
}
constexpr int kHsyncStart = 10, kEqEnd = 30, kVisibleStart = 90;

// The datasette's keys, as the other machines' (BizHawk's names).
constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Get Tape Status"};

class C64Core final : public Core,
                      private MemoryDomains,
                      private OnScreenKeyboard,
                      private MediaBay,
                      private TapeDeckStatus,
                      private DriveLight,
                      private DriveActivity,
                      private DiskInfo,
                      private CartridgeInfo,
                      private Debuggable,
                      private Disassembler,
                      private Tracer,
                      private ExecHooks,
                      private Printer {
public:
  explicit C64Core(const CoreCreateParams& params) : controller_def_("Commodore 64 Controller") {
    const auto& sync = params.sync_settings;
    c64::Config config;
    config.model = model_of(sync.get_string("model"));
    const auto get = [&](std::string_view id) {
      return params.firmware ? params.firmware(id) : std::nullopt;
    };
    const bool max_machine = config.model == Model::Max;
    const auto& set = sync.get_string("rom_set");
    // the C64GS and the SX-64 have KERNALs of their own (cartridge games check the GS's: Myth reads $F72C; the SX-64's
    // loads from disk by default and starts in its own colours); BASIC is the C64's
    auto kernal = config.model == Model::C64Gs ? get("c64.kernal.gs")
                  : config.model == Model::C64Sx ? get("c64.kernal.sx")
                                                  : get("c64.kernal");
    auto basic = get("c64.basic");
    const bool originals = kernal && basic && sha1_of(*kernal) != kOpenKernal && sha1_of(*basic) != kOpenBasic;
    if (max_machine) {
      // (no ROM of its own: BASIC, the KERNAL and the characters are in its cartridges)
      kernal.emplace();
      basic.emplace();
    } else if (set == "Commodore" || (set == "Auto" && originals)) {
      if (!originals) {
        throw std::runtime_error(config.model == Model::C64Gs
                                     ? "The C64GS's KERNAL (c64.kernal.gs) or Commodore's BASIC (c64.basic) is missing: see "
                                       "the firmware manager, or choose the Open ROMs."
                                 : config.model == Model::C64Sx
                                     ? "The SX-64's KERNAL (c64.kernal.sx) or Commodore's BASIC (c64.basic) is missing: see "
                                       "the firmware manager, or choose the Open ROMs."
                                     : "Commodore's KERNAL and BASIC ROMs are missing (c64.kernal, c64.basic): see the "
                                       "firmware manager, or choose the Open ROMs.");
      }
    } else {
      // the Open ROMs' KERNAL and BASIC go together
      kernal = get("c64.openroms_kernal");
      basic = get("c64.openroms_basic");
      if (!kernal || !basic) {
        throw std::runtime_error("The MEGA65 Open ROMs are missing (firmware/c64/open-roms).");
      }
    }
    auto chargen = get("c64.chargen");
    if (max_machine) {
      chargen.emplace();
    } else if (!chargen) {
      throw std::runtime_error("The character ROM is missing (c64.chargen): see the firmware manager.");
    }
    config.kernal = std::move(*kernal);
    config.basic = std::move(*basic);
    config.chargen = std::move(*chargen);
    config.sid = sid_config(sync, config.model);
    if (const auto& sid2 = sync.get_string("sid2"); sid2 != "None" && !max_machine) {
      config.extra_sid_base[0] = static_cast<std::uint16_t>(std::stoi(sid2, nullptr, 16));
      config.extra_sid_chip[0] = config.sid.chip;
    }
    config.debug_register = sync.get_bool("debug_register");
    config.printer = sync.get_bool("printer") && !max_machine;  // (the MAX Machine has no serial bus)
    if (const auto& reu = sync.get_string("reu"); reu != "None" && !max_machine) {
      config.reu_kb = std::stoi(reu);
    }
    if (const auto& georam = sync.get_string("georam"); georam != "None" && !max_machine) {
      config.georam_kb = std::stoi(georam);
    }
    // the 1581's or 1571's DOS (32K); else the 1541's: the first 1541's two halves or the 1541-II's 16K ROM
    const auto drive = max_machine ? std::string("None") : sync.get_string("drive");
    const auto first_1541 = [&]() -> std::optional<std::vector<std::uint8_t>> {
      auto lo = get("c64.1541.c000"), hi = get("c64.1541.e000");
      if (!lo || !hi) {
        return std::nullopt;
      }
      lo->insert(lo->end(), hi->begin(), hi->end());
      return lo;
    };
    if (drive == "1571") {
      auto rom = get("c64.1571");
      if (!rom) {
        throw std::runtime_error("The 1571's DOS ROM is missing (c64.1571): see the firmware manager, or choose "
                                 "another disk drive.");
      }
      config.drive1571_rom = std::move(*rom);
    } else if (drive == "1581") {
      auto rom = get("c64.1581");
      if (!rom) {
        throw std::runtime_error("The 1581's DOS ROM is missing (c64.1581): see the firmware manager, or choose "
                                 "another disk drive.");
      }
      config.drive1581_rom = std::move(*rom);
    } else if (drive == "1541") {
      if (auto rom = first_1541()) {
        config.drive_rom = std::move(*rom);
      } else if (auto ii = get("c64.1541ii")) {
        config.drive_rom = std::move(*ii);
      } else {
        throw std::runtime_error("The 1541's DOS ROM is missing (c64.1541.c000 and c64.1541.e000, or c64.1541ii): "
                                 "see the firmware manager, or choose no disk drive.");
      }
    } else if (drive == "1541II") {
      auto rom = get("c64.1541ii");
      if (!rom) {
        throw std::runtime_error("The 1541-II's DOS ROM is missing (c64.1541ii): see the firmware manager, or "
                                 "choose another disk drive.");
      }
      config.drive_rom = std::move(*rom);
    } else if (drive == "Auto") {
      if (auto ii = get("c64.1541ii")) {
        config.drive_rom = std::move(*ii);
      } else if (auto rom = first_1541()) {
        config.drive_rom = std::move(*rom);
      }
    }
    program_load_ = sync.get_string("program_load");
    autostart_ = sync.get_bool("autostart");
    paddles_on_ = {sync.get_string("port1") == "Paddles", sync.get_string("port2") == "Paddles"};
    mouse_on_ = {sync.get_string("port1") == "Mouse", sync.get_string("port2") == "Mouse"};
    machine_ = std::make_unique<c64::Machine>(std::move(config));
    palette_ = devices::vic2_rgb_palette(c64::vic_revision(machine_->config().model));
    window_ = visible_window(c64::vic_revision(machine_->config().model));
    build_controller();
    if (max_machine) {
      constexpr std::size_t kMaxRam = 0x800;
      const auto ram = std::span(machine_->ram());
      ram_domain_ = std::make_unique<ByteSpanDomain>("Main RAM", ram.first(kMaxRam));
      cart_ram_domain_ = std::make_unique<ByteSpanDomain>("Cartridge RAM", ram.subspan(kMaxRam, kMaxRam));
      domains_ = {ram_domain_.get(), cart_ram_domain_.get()};
    } else {
      ram_domain_ = std::make_unique<ByteSpanDomain>("Main RAM", std::span(machine_->ram()));
      domains_ = {ram_domain_.get()};
    }
    if (machine_->config().debug_register) {
      debug_domain_ = std::make_unique<ByteSpanDomain>("Debug", machine_->debug_register());
      domains_.push_back(debug_domain_.get());
    }
    if (auto* reu = machine_->reu()) {
      reu_domain_ = std::make_unique<ByteSpanDomain>("REU", std::span(reu->ram()));
      domains_.push_back(reu_domain_.get());
    }
    if (auto* georam = machine_->georam()) {
      georam_domain_ = std::make_unique<ByteSpanDomain>("GeoRAM", std::span(georam->ram()));
      domains_.push_back(georam_domain_.get());
    }
    const auto& vic = machine_->vic();
    picture_.assign(static_cast<std::size_t>(window_.width * (vic.lines_per_frame() - blank_lines())), 0xFF000000u);
    audio_.reserve(machine_->frame_audio().size() + 8192);  // (a frame never allocates)
    if (machine_->drive() != nullptr) {
      drive_slot_ = media_slots_.size();
      media_slots_.push_back({"drive8", "Drive 8", {"d64", "g64", "nib", "nbz", "p64"}});
    } else if (machine_->drive1571() != nullptr) {
      drive_slot_ = media_slots_.size();
      media_slots_.push_back({"drive8", "Drive 8", {"d64", "g64", "d71", "g71", "nib", "nbz", "p64"}});
    } else if (machine_->drive1581() != nullptr) {
      drive_slot_ = media_slots_.size();
      media_slots_.push_back({"drive8", "Drive 8", devices::disk_extensions_1581()});
    }
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"crt", "bin", "rom"}});
    if (max_machine) {
      media_slots_.back().extensions.push_back("e0");  // (TOSEC's name for a ROM at $E000)
    }
    put_settings(params.settings);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.execute_frame();
    if (autoload_.phase != 0 || !autoload_.keys.empty()) {
      service_autoload();
    }
    if (const auto d = gcr_drive()) {
      // the head's moves, for the drive's sounds (not the machine's state)
      steps_total_ += static_cast<std::uint64_t>(std::abs(d.take_steps()));
      if (d.take_bump()) {
        ++bumps_total_;
        ++steps_total_;
      }
    } else if (auto* d81 = m.drive1581()) {
      steps_total_ = d81->steps_taken();
    }
    if (flags.render_video) {
      render();
    }
    // the SID's samples, the same on both channels; with a second SID, the first left and the second right
    const auto sid = m.frame_audio();
    const auto sid2 = m.frame_audio_extra(0);
    audio_.resize(flags.render_audio ? sid.size() * kAudioChannels : 0);
    if (flags.render_audio) {
      for (std::size_t i = 0; i < sid.size(); ++i) {
        audio_[2 * i] = sid[i];
        audio_[2 * i + 1] = sid2.empty() ? sid[i] : sid2[i];
      }
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_cycles())};
  }

  [[nodiscard]] VideoView video() const override {
    if (!clean_) {
      const auto& mon = *monitor_;
      return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
    }
    const int h = machine_->vic().lines_per_frame() - blank_lines();
    // pixel aspect: the VIC's dot clock against square pixels (PAL 0.936, NTSC 0.75; the Drean's PAL-N 0.90, its
    // 8.19 MHz dot clock on PAL's lines)
    const bool pal = machine_->vic().pal();
    const bool paln = machine_->vic().revision() == devices::Vic2Revision::PalN6572;
    const int vw = paln ? window_.width * 9 / 10 : pal ? window_.width * 15 / 16 : window_.width * 3 / 4;
    return {picture_.data(), window_.width, h, window_.width, vw, h, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    const auto& vic = machine_->vic();
    return Rational{machine_->cpu_hz(), static_cast<std::uint64_t>(vic.cycles_per_line()) * static_cast<std::uint64_t>(vic.lines_per_frame())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    // the monitor's decoder (docs/research/commodore-monitors.md): its input and its bandwidths
    const bool pal = machine_->vic().pal();
    auto display = s.get_string("display");
    if (display == "Auto") {
      display = c64::is_c64c(machine_->config().model) ? "1084S" : "1702";
    }
    const auto& signal = s.get_string("signal");
    clean_ = signal == "Clean";
    devices::TvDecoder::Params p;
    p.standard = pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
    // the subcarrier against the VIC's dot clock: 9/16 PAL, 7/16 NTSC, and 7/16 the Drean's PAL-N (3.58 MHz)
    p.subcarrier_num = pal && machine_->vic().revision() != devices::Vic2Revision::PalN6572 ? 9 : 7;
    p.subcarrier_den = 16;
    p.pixel_hz = 8.0 * machine_->cpu_hz();
    const bool tv = display == "TV";
    p.input = signal == "Composite" || (signal == "Auto" && tv) ? devices::TvDecoder::Input::Composite
                                                                : devices::TvDecoder::Input::LumaChroma;
    if (tv) {
      p.luma_hz = 3'000'000.0;  // through the tuner's IF
      p.chroma_hz = 800'000.0;
    } else if (display == "1084S") {
      p.luma_hz = 5'200'000.0;  // the 1084-D's separated video
      p.chroma_hz = 1'000'000.0;
      p.aperture = 0.1f;        // its SHARPNESS knob at mid
    } else {
      p.luma_hz = 5'000'000.0;  // the 1701/1702
      p.chroma_hz = 1'000'000.0;
      p.aperture = 0.3f;        // the aperture compensation
    }
    p.delay_line = pal;
    p.green = display == "1084S" && s.get_bool("green_screen");
    decoder_.set_params(p);

    // the monitor's timebases: rebuilt when the monitor changes, the holds turned as set
    if (display != monitor_kind_ || !monitor_) {
      const auto& vic = machine_->vic();
      const auto sync = vic_sync(c64::vic_revision(machine_->config().model));
      devices::CrtMonitor::Profile::Signal sig;
      sig.pixel_hz = static_cast<int>(8 * machine_->cpu_hz());
      sig.line_pixels = vic.frame_width();
      sig.field_lines = vic.lines_per_frame();
      sig.sync_pixels = sync.hsync_end - kHsyncStart;
      sig.pal = pal;
      // the picture: Kawari's unblanked span of the line, and the VIC's visible lines (Bauer's), against the
      // field sync's broad pulses (three lines into the nine)
      sig.active_start = kVisibleStart - kHsyncStart;
      sig.active_width = sync.visible_end - kVisibleStart;
      const int field_sync = sync.vblank_first + 3;
      sig.active_first_line = (vic.vblank_last() + 1 - field_sync + vic.lines_per_frame()) % vic.lines_per_frame();
      sig.active_lines = vic.lines_per_frame() - blank_lines();
      using Profile = devices::CrtMonitor::Profile;
      monitor_ = std::make_unique<devices::CrtMonitor>(display == "1084S" ? Profile::c1084s(sig)
                                                       : tv                ? Profile::tv(sig)
                                                                           : Profile::c1702(sig));
      monitor_kind_ = display;
    }
    const bool knobs = display == "1702" || display == "1701";
    monitor_->set_h_hold(knobs ? static_cast<int>(s.get_int("h_hold")) : 0);
    monitor_->set_v_hold(knobs ? static_cast<int>(s.get_int("v_hold")) : 0);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("c64", 5, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      if (ar.section_version() >= 4) {
        ar.sync("freeze_held", freeze_held_);
      }
      if (ar.section_version() >= 5) {
        ar.sync_array("mouse_port1", std::span(mouse_at_[0]));
        ar.sync_array("mouse_port2", std::span(mouse_at_[1]));
      }
      // a program file's quick load, under way
      if (ar.section_version() >= 3) {
        ar.section("autoload", 1, [&] {
          ar.sync("phase", autoload_.phase);
          ar.sync("row", autoload_.row);
          auto count = static_cast<std::uint32_t>(autoload_.files.size());
          ar.sync("files", count);
          if (ar.is_reading()) {
            autoload_.files.resize(count);
          }
          for (auto& f : autoload_.files) {
            ar.sync("name", f.name);
            ar.sync("load", f.load);
            ar.sync_vector("data", f.data);
          }
          ar.sync_vector("disk", autoload_.disk);
          ar.sync_vector("keys", autoload_.keys);
        });
      }
      // the media are not in the state; which were queued and which was in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "c64/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        carts_.sync_state(ar, "c64/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          load_cartridge();
        }
        disks_.sync_state(ar, "c64/drive8");
        if (ar.is_reading() && disks_.current() != in_drive_) {
          load_drive();
        }
        if (ar.is_reading() && !autoload_.disk.empty() && !disks_.current()) {
          insert_virtual_disk();  // the program files' disk, made by the core
        }
        // what the machine wrote to every disk in the queue
        for (auto& e : disks_.entries()) {
          if (e.value.gcr) {
            e.value.gcr->sync_writes(ar);
          } else if (e.value.mfm) {
            e.value.mfm->sync_writes(ar);
          }
        }
      });
      machine_->sync_state(ar);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
      case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
      case ServiceId::OnScreenKeyboard:  // (none on the keyboardless C64GS)
        return key_buttons_.empty() ? nullptr : static_cast<OnScreenKeyboard*>(this);
      case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
      case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
      case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
      case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
      case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
      case ServiceId::Tracer: return static_cast<Tracer*>(this);
      case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
      case ServiceId::DriveActivity: return has_drive() ? static_cast<DriveActivity*>(this) : nullptr;
      case ServiceId::DiskInfo: return has_drive() ? static_cast<DiskInfo*>(this) : nullptr;
      case ServiceId::CartridgeInfo: return static_cast<CartridgeInfo*>(this);
      case ServiceId::Printer: return machine_->has_printer() ? static_cast<Printer*>(this) : nullptr;
      default: return nullptr;
    }
  }
  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }

  // ---- Printer: what the printer on the serial bus took this frame (output only, not in the state) ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed(); }

  // ---- CartridgeInfo (the cartridge panel) ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const auto& cart = machine_->cartridge();
    if (!cart) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart->name().empty() ? std::string("Cartridge") : cart->name();
    r.type = cart->type_name();
    const auto kb = cart->rom_bytes() / 1024;
    const int banks = cart->banks();
    r.rom = std::to_string(kb) + "K" +
            (banks > 1 ? ": " + std::to_string(banks) + " banks of " + std::to_string(kb / static_cast<std::size_t>(banks)) + "K"
                       : std::string());
    if (const auto ram = cart->ram_bytes(); ram > 0) {
      r.ram = ram >= 1024 ? std::to_string(ram / 1024) + "K" : std::to_string(ram) + " bytes";
    }
    r.freezer = cart->freezer();
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    CartridgeInfo::Live l;
    const auto& cart = machine_->cartridge();
    if (!cart) {
      return l;
    }
    const bool exrom = cart->exrom(), game = cart->game();
    l.values.push_back({"Bank", std::to_string(cart->bank())});
    l.values.push_back({"Map", exrom ? (game ? "16K" : "8K") : (game ? "Ultimax" : "Off")});
    l.lines.push_back({"EXROM", "EXROM pulled low", exrom});
    l.lines.push_back({"GAME", "GAME pulled low", game});
    if (cart->freezer()) {
      l.lines.push_back({"NMI", "NMI pulled low (frozen)", cart->nmi()});
    }
    if (cart->ram_bytes() > 0) {
      l.lines.push_back({"RAM", "Its RAM mapped in", cart->ram_in()});
    }
    if (cart->type() == c64::Cartridge::Type::EasyFlash) {
      // its flash: saved to since it went in (offered back as a CRT), and busy programming or erasing
      l.values.push_back({"Flash", cart->flash_written() ? "Saved to" : "As loaded"});
      l.lines.push_back({"FLASH", "The flash busy (programming or erasing) or giving its IDs", cart->flash_status_reads()});
    }
    return l;
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks (the 6510) ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu();
    // and the 6510's port as the CPU reads it ($00 its direction, $01 the memory configuration): read-only
    return {{"A", c.A, 8},  {"X", c.X, 8},   {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16},
            {"$00", machine_->peek(0), 8}, {"$01", machine_->peek(1), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu();
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") { c.A = v8; return true; }
    if (name == "X") { c.X = v8; return true; }
    if (name == "Y") { c.Y = v8; return true; }
    if (name == "S") { c.S = v8; return true; }
    if (name == "P") { c.P = v8; return true; }
    if (name == "PC") { c.PC = static_cast<std::uint16_t>(value); return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return "6510"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek_fn(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return "6510: PC, opcode, registers (A, X, Y, S, P), cycles, the VIC-II's line.cycle"; }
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
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    if (hook) {
      machine_->ram_access_hook = [h = std::move(hook)](std::uint16_t a, bool w) { h(a, w); };
    } else {
      machine_->ram_access_hook = nullptr;
    }
    return true;
  }
  // The C64's I/O is memory-mapped: a "port" write is a write to $D000-$DFFF (the SID's at $D400).
  bool set_port_write_hook(std::function<void(std::uint64_t port, std::uint8_t value)> hook) override {
    if (hook) {
      machine_->io_write_hook = [h = std::move(hook)](std::uint16_t a, std::uint8_t v) { h(a, v); };
    } else {
      machine_->io_write_hook = nullptr;
    }
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook = nullptr;
      return;
    }
    m.step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = machine_->cpu();
        const auto d = devices::disassemble_m6502(pc, peek_fn(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        // and where the VIC-II is: the raster line and the cycle (1-based) of this opcode fetch
        char regs[112];
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%s Cy:%llu Ln:%03d.%02d", c.A, c.X, c.Y, c.S,
                      flags.c_str(), static_cast<unsigned long long>(machine_->cycles()), machine_->vic().line(),
                      machine_->vic().cycle());
        char at[8];
        std::snprintf(at, sizeof at, "$%04X", pc);
        trace_sink_({std::string(at) + "  " + d.text, regs});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, 0x100u + machine_->cpu().S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek_fn() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  [[nodiscard]] MemoryDomain* main_memory() override { return ram_domain_.get(); }

  // ---- OnScreenKeyboard: the breadbin's brown keys, or the C64C's light ones ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return c64::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {is_max() ? "cmax" : c64::is_c64c(machine_->config().model) ? "c64c" : "c64"};
  }

private:
  [[nodiscard]] int blank_lines() const {
    const auto& vic = machine_->vic();
    return (vic.vblank_last() - vic.vblank_first() + 1 + vic.lines_per_frame()) % vic.lines_per_frame();
  }

  void render() {
    if (!clean_) {
      render_signal();
      return;
    }
    const auto& vic = machine_->vic();
    const std::uint8_t* f = vic.frame();
    const int skip = blank_lines();
    const int h = vic.lines_per_frame() - skip;
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = f + static_cast<std::ptrdiff_t>(y + skip) * vic.frame_stride() + window_.x;
      std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(y) * window_.width;
      for (int x = 0; x < window_.width; ++x) {
        out[x] = palette_[row[x] & 0x0F];
      }
    }
  }

  // The picture through the monitor: each pixel of the whole frame as the VIC-II's signal (its revision's
  // measured luma and chroma, PAL's odd and even lines each their own; black where it blanks), decoded, then
  // drawn by the monitor's timebases from the chip's composite sync.
  void render_signal() {
    const auto& vic = machine_->vic();
    const std::uint8_t* f = vic.frame();
    const int h = vic.lines_per_frame();
    const int w = vic.frame_width();
    const auto rev = c64::vic_revision(machine_->config().model);
    const auto sync = vic_sync(rev);
    const auto& sig = devices::vic2_signals(rev);
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    sig_y_.resize(size);
    sig_u_.resize(size);
    sig_v_.resize(size);
    // each colour's (y, u, v) for the two line types
    std::array<std::array<float, 3>, 16> odd{}, even{};
    for (std::size_t i = 0; i < 16; ++i) {
      for (int t = 0; t < 2; ++t) {
        const auto& s = vic.pal() ? (t == 0 ? sig.odd[i] : sig.even[i]) : sig.mean[i];
        const double a = s.angle * 3.14159265358979323846 / 180.0;
        auto& dst = t == 0 ? odd[i] : even[i];
        dst = {s.luma, static_cast<float>(s.saturation * std::cos(a)), static_cast<float>(s.saturation * std::sin(a))};
      }
    }
    const int first_raster = vic.vblank_first();
    // the rows of the frame's blank lines (the field sync's nine and the one after)
    const auto line_of_sync = [&](int y) { return ((first_raster + y) % h - sync.vblank_first + h) % h; };
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = f + static_cast<std::ptrdiff_t>(y) * vic.frame_stride();
      const auto& table = ((first_raster + y) & 1) != 0 ? odd : even;
      const auto base = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      const bool blank_line = line_of_sync(y) <= 9;
      for (int x = 0; x < w; ++x) {
        const auto i = base + static_cast<std::size_t>(x);
        if (blank_line || x < kVisibleStart || x >= sync.visible_end) {
          sig_y_[i] = sig_u_[i] = sig_v_[i] = 0.0f;
          continue;
        }
        const auto& c = table[row[x] & 0x0F];
        sig_y_[i] = c[0];
        sig_u_[i] = c[1];
        sig_v_[i] = c[2];
      }
    }
    // the subcarrier: its phase at the frame's first pixel, moving on each line and each frame
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(w * ratio, 1.0);
    const double per_frame = std::fmod(per_line * h, 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoded_.resize(size);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (first_raster & 1) != 0,
                    decoded_.data(), w);
    // the monitor: each pixel with the composite sync's two windows (the line pulses, and the field sync the
    // separator finds in the broad pulses)
    auto& mon = *monitor_;
    for (int y = 0; y < h; ++y) {
      const int k = line_of_sync(y);
      const bool equalising = k <= 2 || (k >= 6 && k <= 8);
      const bool broad = k >= 3 && k <= 5;
      const std::uint32_t* src = decoded_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      for (int x = 0; x < w; ++x) {
        bool hs;
        if (equalising) {
          hs = (x >= kHsyncStart && x < kEqEnd) || (x >= sync.eq_second && x < sync.eq_second_end);
        } else if (broad) {
          hs = (x >= kHsyncStart && x < sync.broad_first_end) || (x >= sync.eq_second && x < sync.broad_second_end);
        } else {
          hs = x >= kHsyncStart && x < sync.hsync_end;
        }
        mon.video_clock(src[x], hs, broad, true);
      }
    }
    mon.end_frame();
  }

  // ---- MediaBay: the tape ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == cart_slot_) {
      (void)c64::Cartridge::from_image(image, is_max());  // (throws for an image that isn't one)
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = carts_.add(std::move(name), hash, std::make_shared<std::vector<std::uint8_t>>(std::move(image)));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == drive_slot_) {
      DiskImage disk;
      if (machine_->drive1581() != nullptr) {
        disk.mfm = std::make_shared<devices::FluxDisk>(devices::load_1581_disk(image, name));
        disk.format = "d81";
      } else {
        try {
          const bool gcr = devices::is_g64(image) || devices::is_d64(image);
          if (!gcr && devices::is_p64(image)) {
            // flux: its pulses through the 1541's read logic, and written back as pulses again
            disk.gcr = std::make_shared<devices::GcrDisk>(devices::load_p64(image));
            disk.format = "p64";
          } else if (!gcr && (devices::is_nib(image) || devices::is_nbz(image))) {
            disk.gcr = std::make_shared<devices::GcrDisk>(devices::load_nib(image));
            disk.format = "g64";  // (a NIB's raw reads go back as the tracks they made)
          } else if (gcr) {
            disk.gcr = std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image));
            disk.format = devices::is_g64(image) ? (devices::is_g71(image) ? "g71" : "g64")
                          : devices::is_d71(image) ? "d71"
                                                   : "d64";
          } else {
            throw std::runtime_error(name + (machine_->drive1571() != nullptr
                                                 ? " is not a disk image the 1571 reads (D64, G64, D71, G71, NIB, NBZ, P64)"
                                                 : " is not a disk image the 1541 reads (D64, G64, NIB, NBZ, P64)"));
          }
        } catch (const devices::GcrFormatError& e) {
          throw std::runtime_error(e.what());
        }
      }
      const auto index = disks_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(disk));
      if (!disks_.current()) {
        select(slot, index);
        if (autostart_ && autoload_.phase == 0) {
          autoload_ = {};
          autoload_.phase = kAutoTypeLoad;
        }
      }
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto hz = machine_->cpu_hz();
    auto blocks = devices::c64_tape_blocks(c64::tape_pulses(image, name, hz), hz);
    // a program file loads as the "Program files" setting says (decision 21); on the tape it stays either way
    if (is_max() && c64::is_program_file(image, name)) {
      constexpr std::size_t kMaxRamWithBasic = 0x1000;
      for (const auto& file : c64::program_files(image, name)) {
        if (file.load + file.data.size() > kMaxRamWithBasic) {
          throw std::runtime_error(name + " is too big for the MAX Machine, which has 4K of RAM with MAX BASIC in");
        }
      }
    }
    if (c64::is_program_file(image, name) && program_load_ != "Tape") {
      autoload_ = {};
      autoload_.files = c64::program_files(image, name);
      if (program_load_ == "Disk" && gcr_drive()) {
        autoload_.disk = c64::program_disk(autoload_.files);
        insert_virtual_disk();
        autoload_.phase = kAutoTypeLoad;
      } else {
        autoload_.phase = kAutoInject;
      }
    }
    const bool started = autoload_.phase != 0;
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
      if (autostart_ && !started) {
        autoload_ = {};
        autoload_.phase = kAutoTypeTapeLoad;
      }
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == cart_slot_) {
      carts_.set_current(index);
      load_cartridge();
      return;
    }
    if (slot == drive_slot_) {
      disks_.set_current(index);
      load_drive();
      return;
    }
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == cart_slot_) {
      if (carts_.current() == index) {
        select(slot, std::nullopt);
      }
      carts_.remove(index);
      in_port_ = carts_.current();
      return;
    }
    if (slot == drive_slot_) {
      if (disks_.current() == index) {
        select(slot, std::nullopt);
      }
      disks_.remove(index);
      in_drive_ = disks_.current();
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
    return slot == tape_slot_    ? tapes_.names()
           : slot == drive_slot_ ? disks_.names()
           : slot == cart_slot_  ? carts_.names()
                                 : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == tape_slot_    ? tapes_.current()
           : slot == drive_slot_ ? disks_.current()
           : slot == cart_slot_  ? carts_.current()
                                 : std::nullopt;
  }
  // ---- a written disk, tape or cartridge, back as a file (decision 20) ----
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot == drive_slot_ && machine_->drive1581() != nullptr ? devices::merge_flux_streams(files) : std::nullopt;
  }

  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      // the tape in the datasette, recorded on: a TAP of its whole signal
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_c64_tap(machine_->deck.blocks(), machine_->cpu_hz()), "tap"};
    }
    if (slot == cart_slot_) {
      // an EasyFlash its game has saved to: a CRT of its flash as it now stands
      const auto& cart = machine_->cartridge();
      if (carts_.current() != index || !cart || !cart->flash_written()) {
        return std::nullopt;
      }
      return Written{cart->to_crt(), "crt"};
    }
    if (slot != drive_slot_ || index >= disks_.entries().size()) {
      return std::nullopt;
    }
    const auto& d = disks_.entries()[index].value;
    if (d.gcr && d.gcr->dirty) {
      if (d.format == "d64" && devices::sectors_all_read(*d.gcr)) {
        return Written{devices::to_d64(*d.gcr), "d64"};
      }
      if (d.format == "d71" && devices::sectors_all_read(*d.gcr)) {
        return Written{devices::to_d71(*d.gcr), "d71"};
      }
      if (d.format == "p64") {
        return Written{devices::to_p64(*d.gcr), "p64"};
      }
      const bool lossy = d.format == "d64" || d.format == "d71";
      return Written{devices::to_g64(*d.gcr), d.gcr->double_sided ? "g71" : "g64", lossy,
                     lossy ? "saved with its tracks as they are: it has sectors its own kind of file can't hold" : ""};
    }
    if (d.mfm && d.mfm->has_writes()) {
      return devices::written_1581_disk(*d.mfm, disks_.entries()[index].name);
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    if (e == nullptr) {
      return std::nullopt;
    }
    return e->value.gcr ? e->value.gcr->write_protected : e->value.mfm ? e->value.mfm->write_protected : false;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    if (e->value.gcr) {
      e->value.gcr->write_protected = on;
    } else if (e->value.mfm) {
      e->value.mfm->write_protected = on;
    }
    return true;
  }
  [[nodiscard]] bool is_max() const { return machine_->config().model == Model::Max; }
  // A cartridge goes in or out with the power off: the machine powers on.
  void load_cartridge() {
    in_port_ = carts_.current();
    if (const auto* e = carts_.current_entry()) {
      machine_->insert_cartridge(c64::Cartridge::from_image(*e->value, is_max()));
    } else if (machine_->cartridge()) {
      machine_->eject_cartridge();
    }
  }
  void load_drive() {
    in_drive_ = disks_.current();
    const auto* e = disks_.current_entry();
    if (const auto d = gcr_drive()) {
      if (e != nullptr && e->value.gcr) {
        d.insert(e->value.gcr);
      } else {
        d.eject();
      }
    } else if (auto* d81 = machine_->drive1581()) {
      if (e != nullptr && e->value.mfm) {
        d81->insert(e->value.mfm);
      } else {
        d81->eject();
      }
    }
  }
  [[nodiscard]] bool has_drive() const { return gcr_drive() || machine_->drive1581() != nullptr; }

  // The GCR drive in place (a 1541 or a 1571), as the core asks either.
  struct GcrDrive {
    devices::Cbm1541* d1541 = nullptr;
    devices::Cbm1571* d1571 = nullptr;
    explicit operator bool() const { return d1541 != nullptr || d1571 != nullptr; }
    void insert(std::shared_ptr<devices::GcrDisk> disk) const {
      d1541 != nullptr ? d1541->insert(std::move(disk)) : d1571->insert(std::move(disk));
    }
    void eject() const { d1541 != nullptr ? d1541->eject() : d1571->eject(); }
    [[nodiscard]] const std::shared_ptr<devices::GcrDisk>& disk() const {
      return d1541 != nullptr ? d1541->disk() : d1571->disk();
    }
    [[nodiscard]] bool led() const { return d1541 != nullptr ? d1541->led() : d1571->led(); }
    [[nodiscard]] bool motor() const { return d1541 != nullptr ? d1541->motor() : d1571->motor(); }
    [[nodiscard]] int half_track() const { return d1541 != nullptr ? d1541->half_track() : d1571->half_track(); }
    [[nodiscard]] int take_steps() const { return d1541 != nullptr ? d1541->take_steps() : d1571->take_steps(); }
    [[nodiscard]] bool take_bump() const { return d1541 != nullptr ? d1541->take_bump() : d1571->take_bump(); }
  };
  [[nodiscard]] GcrDrive gcr_drive() const { return {machine_->drive(), machine_->drive1571()}; }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }
  void load_tape() {
    in_deck_ = tapes_.current();
    machine_->tape_press_stop();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& d : block_details()) {
      out.push_back(d.title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0; }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_c64_tap({}, machine_->cpu_hz()), "tap"};  // (as a recording is written back)
  }

  // The tape as the KERNAL's files: a header names a program, and the program's data follows it; anything
  // else is turbo data (a fast loader's own format) or a pause.
  [[nodiscard]] std::vector<TapeDeckStatus::Block> block_details() const override {
    namespace cbm = devices::cbm_tape;
    std::vector<TapeDeckStatus::Block> out;
    const auto& deck = machine_->deck;
    const auto& blocks = deck.blocks();
    int program = -1;
    std::string program_name;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const auto& b = blocks[i];
      TapeDeckStatus::Block d;
      d.start_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i))) / 3'500'000.0;
      d.length_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i) + 1)) / 3'500'000.0 - d.start_seconds;
      if (b.type == devices::TapeBlockType::Pause) {
        d.type = "Pause";
        d.title = "Pause, " + std::to_string(b.pause_ms) + " ms";
      } else if (b.type == devices::TapeBlockType::C64RomData) {
        d.type = "Standard (KERNAL) data";
        const auto records = cbm::decode([&] {
          std::vector<std::uint32_t> p;  // the block's pulses, from its periods
          const double f = static_cast<double>(machine_->cpu_hz()) / 3'500'000.0;
          for (std::size_t k = 0; k + 1 < b.periods.size(); k += 2) {
            p.push_back(static_cast<std::uint32_t>(b.periods[k] * f) + static_cast<std::uint32_t>(b.periods[k + 1] * f));
          }
          return p;
        }());
        bool ok = !records.empty();
        for (const auto& r : records) {
          ok = ok && r.checksum_ok;
        }
        d.checksum_ok = ok;
        if (const auto h = cbm::header(b.data)) {
          static constexpr const char* kTypes[] = {"", "BASIC program", "", "Program", "Data file header", "End of tape"};
          d.title = "Header: " + h->name;
          d.fields.emplace_back("File type", kTypes[static_cast<int>(h->type)]);
          char buf[16];
          std::snprintf(buf, sizeof buf, "$%04X", h->start);
          d.fields.emplace_back("Start", buf);
          std::snprintf(buf, sizeof buf, "$%04X", h->end);
          d.fields.emplace_back("End", buf);
          d.starts_program = true;
          ++program;
          program_name = h->name;
        } else {
          d.title = "Program data, " + std::to_string(b.data.size()) + " bytes";
        }
        d.fields.emplace_back("Copies", std::to_string(records.size()));
      } else {
        d.type = "Turbo data";
        d.title = "Turbo data, " + std::to_string(b.periods.size() / 2) + " pulses";
      }
      if (program < 0) {
        program = 0;
        d.starts_program = true;
      }
      d.program = program;
      d.program_name = program_name;
      out.push_back(std::move(d));
    }
    return out;
  }

  // ---- program files' quick loading (decision 21) ----

  static constexpr int kAutoInject = 1;    // put the first file in memory once BASIC is ready
  static constexpr int kAutoTypeLoad = 2;  // type LOAD"*",8,1 once BASIC is ready (the program's disk is in drive 8)
  static constexpr int kAutoTypeRun = 3;   // type RUN once the LOAD has finished
  static constexpr int kAutoTypeTapeLoad = 4;  // type LOAD"",1 and press PLAY once BASIC is ready
  struct AutoLoad {
    int phase = 0;
    int row = 0;  // the screen row the LOAD was typed on
    std::vector<c64::ProgramFile> files;
    std::vector<std::uint8_t> disk;  // the D64 made for them (the "From a disk" setting)
    std::vector<std::uint8_t> keys;  // typed keys still to go into the keyboard buffer
  };

  // The program files' disk, in drive 8 (it isn't in the slot's queue: the core made it).
  void insert_virtual_disk() {
    if (const auto d = gcr_drive()) {
      d.insert(std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(autoload_.disk)));
    }
  }

  // BASIC waiting for a line: "READY." on the row above the cursor, and nothing typed waiting.
  [[nodiscard]] bool basic_ready() const {
    const auto& ram = machine_->ram();
    const int row = ram[0xD6];
    if (ram[0xC6] != 0 || row < 1 || row > 24) {
      return false;
    }
    static constexpr std::uint8_t kReady[] = {18, 5, 1, 4, 25, 46};  // "READY." in screen codes
    const std::size_t at = 0x0400 + static_cast<std::size_t>(row - 1) * 40;
    return std::equal(std::begin(kReady), std::end(kReady), ram.begin() + static_cast<std::ptrdiff_t>(at));
  }

  // Keys to type, as if typed: they go into the KERNAL's keyboard buffer ten at a time, as the editor empties it
  // (both ROM sets' BASIC take the commands in full; the Open ROMs' don't take keyword abbreviations).
  void type_keys(std::string_view keys) {
    autoload_.keys.insert(autoload_.keys.end(), keys.begin(), keys.end());
    feed_keys();
  }
  void feed_keys() {
    auto& ram = machine_->ram();
    if (autoload_.keys.empty() || ram[0xC6] != 0) {
      return;
    }
    const std::size_t n = std::min<std::size_t>(10, autoload_.keys.size());
    std::copy_n(autoload_.keys.begin(), n, ram.begin() + 0x0277);
    ram[0xC6] = static_cast<std::uint8_t>(n);
    autoload_.keys.erase(autoload_.keys.begin(), autoload_.keys.begin() + static_cast<std::ptrdiff_t>(n));
  }

  void service_autoload() {
    if (!autoload_.keys.empty()) {
      feed_keys();
      return;
    }
    if (!basic_ready() || (autoload_.phase == kAutoInject && autoload_.files.empty())) {
      return;
    }
    auto& ram = machine_->ram();
    if (autoload_.phase == kAutoInject) {
      // the first file at its address; the end where LOAD leaves it ($AE), and BASIC's pointers past a BASIC program
      const auto& f = autoload_.files.front();
      const std::size_t n = std::min<std::size_t>(f.data.size(), 0x10000 - static_cast<std::size_t>(f.load));
      std::copy_n(f.data.begin(), n, ram.begin() + f.load);
      const auto end = static_cast<std::uint16_t>(f.load + n);
      ram[0xAE] = static_cast<std::uint8_t>(end);
      ram[0xAF] = static_cast<std::uint8_t>(end >> 8);
      if (f.load == 0x0801) {
        for (const int ptr : {0x2D, 0x2F, 0x31}) {
          ram[static_cast<std::size_t>(ptr)] = static_cast<std::uint8_t>(end);
          ram[static_cast<std::size_t>(ptr + 1)] = static_cast<std::uint8_t>(end >> 8);
        }
        type_keys("RUN\r");
      }
      autoload_.phase = 0;
      autoload_.files.clear();
    } else if (autoload_.phase == kAutoTypeTapeLoad) {
      // LOAD"",1: the tape by number (a bare LOAD is the Open ROMs' disk)
      autoload_.row = ram[0xD6];
      type_keys("LOAD\"\",1\r");
      machine_->tape_press_play();
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeLoad) {
      autoload_.row = ram[0xD6];
      type_keys("LOAD\"*\",8,1\r");
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeRun && ram[0xD6] > autoload_.row + 1) {
      type_keys("RUN\r");
      autoload_.phase = 0;
      autoload_.files.clear();  // (the disk stays in the drive, and in the state)
    }
  }

  // ---- DriveLight: the 1541's LED, else the datasette's motor ----

  [[nodiscard]] bool disk_led() const {
    const auto d = gcr_drive();
    const auto* d81 = machine_->drive1581();
    return (d && d.led()) || (d81 != nullptr && d81->led());
  }
  [[nodiscard]] bool light_on() const override {
    return disk_led() || (machine_->tape_motor() && machine_->deck.playing());
  }
  [[nodiscard]] std::string light_label() const override { return disk_led() ? "Disk" : "Tape"; }

  // ---- DiskInfo: the 1541's disk, for the disk panel ----

  [[nodiscard]] int disk_drives() const override { return has_drive() ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int /*drive*/) const override {
    if (const auto* d81 = machine_->drive1581()) {
      return DiskInfo::Live{d81->cylinder(), d81->motor()};
    }
    const auto d = gcr_drive();
    return d ? DiskInfo::Live{d.half_track() / 2, d.motor()} : DiskInfo::Live{};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int /*drive*/) const override {
    if (const auto* d81 = machine_->drive1581()) {
      const devices::FluxDisk* disk = d81->disk().get();
      if (disk == nullptr) {
        return std::nullopt;
      }
      if (disk != report_mfm_ || disk->changes() != report_changes_) {
        report_mfm_ = disk;
        report_changes_ = disk->changes();  // (re-read once the machine has written to it)
        const auto* e = disks_.current_entry();
        report_ = devices::disk_info_report(devices::analyse_disk(*disk), e != nullptr ? e->name : std::string());
      }
      return report_;
    }
    const auto d = gcr_drive();
    const devices::GcrDisk* disk = d ? d.disk().get() : nullptr;
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_ || disk->changes != report_changes_) {
      report_disk_ = disk;
      report_changes_ = disk->changes;
      const auto* e = disks_.current_entry();
      report_ = devices::gcr_disk_report(*disk, e != nullptr ? e->name : std::string());
    }
    return report_;
  }
  mutable const devices::GcrDisk* report_disk_ = nullptr;
  mutable const devices::FluxDisk* report_mfm_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;

  // ---- DriveActivity: the 1541's mechanism, for its sounds ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (const auto d = gcr_drive()) {
      DriveActivity::Drive a;
      a.kind = "1541";
      a.motor = d.motor();
      a.disk = d.disk() != nullptr;
      a.steps = steps_total_;
      a.bumps = bumps_total_;
      a.step_ms = 12;
      out.push_back(a);
    } else if (const auto* d81 = machine_->drive1581()) {
      DriveActivity::Drive a;
      a.kind = "3.5inch";
      a.motor = d81->motor();
      a.disk = d81->disk() != nullptr;
      a.steps = steps_total_;
      a.step_ms = 3;
      out.push_back(a);
    }
    return out;
  }

  void build_controller() {
    for (int p = 1; p <= 2; ++p) {
      for (const char* d : {"Up", "Down", "Left", "Right", "Button"}) {
        joy_[static_cast<std::size_t>(p - 1)].push_back(
            controller_def_.add_button("P" + std::to_string(p) + " " + d, "Joystick " + std::to_string(p)));
      }
    }
    // the keyboard (the C64GS console had none: its controls are the joysticks, and what it has of the rest)
    if (machine_->config().model != c64::Model::C64Gs) {
      for (const auto& k : c64::kKeys) {
        key_buttons_.push_back(controller_def_.add_button(k.control, "Keyboard"));
      }
    }
    btn_prev_disk_ = controller_def_.add_button("Previous Disk", "Disk");
    btn_next_disk_ = controller_def_.add_button("Next Disk", "Disk");
    btn_power_ = controller_def_.add_button("Power", "Power");
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
    btn_freeze_ = controller_def_.add_button("Freeze", "Cartridge");
    // paddles, where a port has them: X and Y the two knobs (the pointer turns X), each with its fire button (the
    // joystick's left and right lines)
    for (int p = 0; p < 2; ++p) {
      if (paddles_on_[static_cast<std::size_t>(p)]) {
        const auto n = "P" + std::to_string(p + 1) + " Paddle ";
        const auto category = "Paddles " + std::to_string(p + 1);
        auto& pad = paddle_[static_cast<std::size_t>(p)];
        pad.x = controller_def_.add_axis(n + "X", {0, 255, 128}, category);
        pad.y = controller_def_.add_axis(n + "Y", {0, 255, 128}, category);
        pad.fire_x = controller_def_.add_button(n + "X Fire", category);
        pad.fire_y = controller_def_.add_button(n + "Y Fire", category);
      }
      // a 1351 mouse: its movement since the last frame (relative axes, as the SAM's), its left button on the fire
      // line and its right on the up line
      if (mouse_on_[static_cast<std::size_t>(p)]) {
        const auto n = "P" + std::to_string(p + 1) + " Mouse ";
        auto& mouse = mouse_[static_cast<std::size_t>(p)];
        mouse.x = controller_def_.add_axis(n + "X", {-127, 127, 0}, "Mouse");
        mouse.y = controller_def_.add_axis(n + "Y", {-127, 127, 0}, "Mouse");
        mouse.left = controller_def_.add_button(n + "Left", "Mouse");
        mouse.right = controller_def_.add_button(n + "Right", "Mouse");
      }
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    const bool reset = input.pressed(btn_reset_);
    if (reset && !held_[1]) {
      m.reset();
    }
    held_[1] = reset;
    // a freezer cartridge's button
    const bool freeze = input.pressed(btn_freeze_);
    if (freeze && !freeze_held_) {
      m.press_freeze();
    }
    freeze_held_ = freeze;
    // the datasette's keys
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[2 + t];
      held_[2 + t] = down;
      if (!fresh) {
        continue;
      }
      switch (t) {
        case 0: m.tape_press_play(); break;
        case 1: m.tape_press_stop(); break;
        case 2:
          m.tape_press_stop();
          m.deck.rewind();
          break;
        case 4:
        case 5:
          if (const auto n = tapes_.neighbour(t == 4)) {
            select(tape_slot_, *n);
          }
          break;
        case 3: m.tape_press_record(); break;  // RECORD with PLAY (decision 20)
        case 6: m.deck.skip_block(true); break;
        case 7: m.deck.skip_block(false); break;
        default: break;  // Get Tape Status: nothing to do
      }
    }
    m.clear_keys();
    m.set_shift_lock(false);
    m.set_restore(false);
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      if (!input.pressed(key_buttons_[i])) {
        continue;
      }
      const auto& k = c64::kKeys[i];
      if (k.row == c64::kRestore) {
        m.set_restore(true);
      } else if (k.row == c64::kShiftLock) {
        m.set_shift_lock(true);
      } else {
        m.set_key(k.column, k.row, true);
      }
    }
    // the joystick ports: port 1 on CIA1's port B, port 2 on port A
    for (int p = 0; p < 2; ++p) {
      std::uint8_t bits = 0;
      const auto& b = joy_[static_cast<std::size_t>(p)];
      for (std::size_t i = 0; i < b.size(); ++i) {
        if (input.pressed(b[i])) {
          bits = static_cast<std::uint8_t>(bits | (1 << i));
        }
      }
      if (paddles_on_[static_cast<std::size_t>(p)]) {
        // a knob turned right counts lower (as VICE's paddles): the pointer's right edge is 0
        const auto& pad = paddle_[static_cast<std::size_t>(p)];
        const auto pot = [&](std::size_t axis) { return static_cast<std::uint8_t>(255 - std::clamp(input.axis(axis), 0, 255)); };
        m.set_paddles(p, pot(pad.x), pot(pad.y));
        bits = static_cast<std::uint8_t>((input.pressed(pad.fire_x) ? 0x04 : 0) | (input.pressed(pad.fire_y) ? 0x08 : 0));
      }
      if (mouse_on_[static_cast<std::size_t>(p)]) {
        // the 1351 counts its position (Y up the screen) and gives it, modulo 64, in POT bits 1-6; a driver takes
        // the difference from its last read
        const auto& mouse = mouse_[static_cast<std::size_t>(p)];
        auto& at = mouse_at_[static_cast<std::size_t>(p)];
        at[0] = static_cast<std::uint8_t>(at[0] + input.axis(mouse.x));
        at[1] = static_cast<std::uint8_t>(at[1] - input.axis(mouse.y));
        m.set_paddles(p, static_cast<std::uint8_t>((at[0] & 0x3F) << 1), static_cast<std::uint8_t>((at[1] & 0x3F) << 1));
        bits = static_cast<std::uint8_t>((input.pressed(mouse.left) ? 0x10 : 0) | (input.pressed(mouse.right) ? 0x01 : 0));
      }
      m.set_joystick(p, bits);
    }
  }

  ControllerDefinition controller_def_;
  std::unique_ptr<c64::Machine> machine_;
  std::array<std::uint32_t, 16> palette_{};
  Window window_;
  devices::TvDecoder decoder_;
  std::unique_ptr<devices::CrtMonitor> monitor_;  // its timebases (display only: not in the state)
  std::string monitor_kind_;
  std::vector<std::uint32_t> decoded_;
  bool clean_ = false;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> picture_;
  std::vector<std::int16_t> audio_;
  FrameCounters counters_;
  std::array<std::vector<std::size_t>, 2> joy_;
  std::array<bool, 2> paddles_on_{};
  struct PaddleControls {
    std::size_t x = 0, y = 0, fire_x = 0, fire_y = 0;
  };
  std::array<PaddleControls, 2> paddle_{};
  std::array<bool, 2> mouse_on_{};
  struct MouseControls {
    std::size_t x = 0, y = 0, left = 0, right = 0;
  };
  std::array<MouseControls, 2> mouse_{};
  std::array<std::array<std::uint8_t, 2>, 2> mouse_at_{};  // each port's 1351's position counters (in the state)
  std::vector<std::size_t> key_buttons_;
  std::size_t btn_prev_disk_ = 0, btn_next_disk_ = 0, btn_power_ = 0, btn_reset_ = 0;
  std::array<bool, 2 + kTapeControls.size()> held_{};
  std::size_t btn_freeze_ = 0;
  bool freeze_held_ = false;
  std::vector<std::size_t> tape_buttons_;
  // the tape slot
  static constexpr std::size_t tape_slot_ = 0;
  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"tap", "prg", "t64", "p00"}}};
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  // the drive's slot (when there is a drive)
  std::size_t drive_slot_ = ~std::size_t{0};
  // drive 8's disks: GCR for a 1541, MFM for a 1581
  struct DiskImage {
    std::shared_ptr<devices::GcrDisk> gcr;
    std::shared_ptr<devices::FluxDisk> mfm;
    std::string format;  // what it is written back as (decision 20): "d64", "d71", "g64", "g71" or "d81"
  };
  emu::MediaQueue<DiskImage> disks_;
  std::string program_load_ = "Inject";
  bool autostart_ = true;
  AutoLoad autoload_;
  std::optional<std::size_t> in_drive_;
  std::uint64_t steps_total_ = 0, bumps_total_ = 0;
  // the expansion port's slot
  std::size_t cart_slot_ = ~std::size_t{0};
  emu::MediaQueue<std::shared_ptr<std::vector<std::uint8_t>>> carts_;
  std::optional<std::size_t> in_port_;  // the drive's head moves, for its sounds
  std::unique_ptr<ByteSpanDomain> ram_domain_, cart_ram_domain_, debug_domain_, reu_domain_, georam_domain_;
  std::vector<MemoryDomain*> domains_;
};

class C64Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"c64-pal", "Commodore 64 (PAL)", "The breadbin C64 as sold in Europe.", {{"model", s("C64Pal")}}},
        {"c64-ntsc",
         "Commodore 64 (NTSC)",
         "The breadbin C64 as sold in America and Japan.",
         {{"model", s("C64Ntsc")}}},
        {"c64c-pal", "Commodore 64C (PAL)", "The later, flatter C64C with the 8580 SID.", {{"model", s("C64cPal")}}},
        {"c64c-ntsc", "Commodore 64C (NTSC)", "The later, flatter C64C with the 8580 SID.", {{"model", s("C64cNtsc")}}},
        {"c64-reu",
         "C64 with a 512K REU",
         "A PAL C64 with Commodore's 1750 RAM Expansion Unit (512K).",
         {{"model", s("C64Pal")}, {"reu", s("512")}}},
        {"c64-geos",
         "C64 for GEOS",
         "A PAL C64 with a 1351 mouse in port 1 and a 512K REU, as GEOS users had it.",
         {{"model", s("C64Pal")}, {"port1", s("Mouse")}, {"reu", s("512")}}},
        {"c64-2sid",
         "C64 with a second SID",
         "A PAL C64 with a second SID at $D420, for stereo SID music.",
         {{"model", s("C64Pal")}, {"sid2", s("D420")}}},
        {"sx64", "SX-64", "Commodore's portable C64 with its built-in 1541 and monitor.", {{"model", s("C64Sx")}}},
        {"c64gs", "C64GS", "Commodore's cartridge console on the C64's board.", {{"model", s("C64Gs")}}},
        {"max",
         "Commodore MAX Machine",
         "Japan's cut-down C64 of 1982, the Ultimax elsewhere: 2K of RAM and its software on cartridge.",
         {{"model", s("MaxMachine")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"c64", "C64", "Commodore 64", "Commodore 64", "Vitrine contributors",
                                "The C64 and C64C, NTSC and PAL, the SX-64, the C64GS console and the MAX Machine.",
                                "Commodore", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6510 (a 6502), 0.985 MHz", "MOS VIC-II 6569", "MOS SID 6581", "64K",
         "cassette, 5.25-inch disk (1541), cartridge"},
        {"C64Ntsc|C64Sx", "MOS 6510 (a 6502), 1.023 MHz", "MOS VIC-II 6567", "", "", ""},
        {"C64NtscEarly", "MOS 6510 (a 6502), 1.023 MHz", "MOS VIC-II 6567 R56A", "", "", ""},
        {"C64cNtsc", "MOS 8500 (a 6502), 1.023 MHz", "MOS VIC-II 8562", "MOS SID 8580", "", ""},
        {"C64cPal", "MOS 8500 (a 6502), 0.985 MHz", "MOS VIC-II 8565", "MOS SID 8580", "", ""},
        {"C64Gs", "MOS 8500 (a 6502), 0.985 MHz", "MOS VIC-II 8565", "MOS SID 8580", "", "cartridge"},
        {"C64PalN", "MOS 6510 (a 6502), 1.023 MHz", "MOS VIC-II 6572", "", "", ""},
        {"MaxMachine", "MOS 6510 (a 6502), 1.023 MHz", "MOS VIC-II 6566", "", "2K", "cartridge, cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"c64.kernal", "KERNAL", false,
         {{"1d503e56df85a62fee696e7618dc5b4e781df1bb", 8192, "KERNAL 901227-03", S::Ideal},
          {"0e2e4ee3f2d41f00bed72f9ab588b83e306fdb13", 8192, "KERNAL 901227-02", S::Acceptable},
          {"87cc04d61fc748b82df09856847bb5c2754a2033", 8192, "KERNAL 901227-01", S::Acceptable}}},
        {"c64.kernal.gs", "C64GS KERNAL", false,
         {{"3ad6cc1837c679a11f551ad1cf1a32dd84ace719", 8192, "KERNAL 390852-01 (C64GS)", S::Ideal}}},
        {"c64.kernal.sx", "SX-64 KERNAL", false,
         {{"aa136e91ecf3c5ac64f696b3dbcbfc5ba0871c98", 8192, "KERNAL 251104-04 (SX-64)", S::Ideal}}},
        {"c64.basic", "BASIC V2", false,
         {{"79015323128650c742a3694c9429aa91f355905e", 8192, "BASIC 901226-01", S::Ideal}}},
        {"c64.chargen", "Character ROM", true,
         {{"adc7c31e18c7c7413d54802ef2f4193da14711aa", 4096, "Character ROM 901225-01", S::Ideal},
          {kOpenChargen, 4096, "MEGA65 Open ROMs character set", S::Acceptable}}},
        {"c64.openroms_kernal", "MEGA65 Open ROMs KERNAL", true,
         {{kOpenKernal, 8192, "Open ROMs KERNAL (generic)", S::Acceptable}}},
        {"c64.openroms_basic", "MEGA65 Open ROMs BASIC", true,
         {{kOpenBasic, 8192, "Open ROMs BASIC (generic)", S::Acceptable}}},
        {"c64.1571", "1571 DOS ROM", false,
         {{"f1be619c106641a685f6609e4d43d6fc9eac1e70", 32768, "1571 DOS 310654-05", S::Ideal}}},
        {"c64.1581", "1581 DOS ROM", false,
         {{"01228eae6f066bd9b7b2b6a7fa3f667e41dad393", 32768, "1581 DOS 318045-02", S::Ideal}}},
        {"c64.1541ii", "1541-II DOS ROM", false,
         {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", 16384, "1541-II DOS 251968-03", S::Ideal}}},
        {"c64.1541.c000", "1541 DOS ROM ($C000)", false,
         {{"8e0547430135ba462525c224e76356bd3d430f11", 8192, "1541 DOS 325302-01", S::Ideal}}},
        {"c64.1541.e000", "1541 DOS ROM ($E000)", false,
         {{"f5d60777440829e46dc91285e662ba072acd2d8b", 8192, "1541 DOS 901229-05", S::Ideal},
          {"03d17bd745066f1ead801c5183ac1d3af7809744", 8192, "1541 DOS 901229-03", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<C64Core>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the C64's keys sit, by position, on a UK PC keyboard; F1-F7 are left to the on-screen
    // keyboard and remapping (the host's hotkeys use the F-keys)
    std::map<std::string, std::string> b{
        {"Key Left Arrow", "`"},        {"Key Plus", "-"},             {"Key Minus", "="},
        {"Key Pound", "\\"},          {"Key Clear/Home", "Home"},    {"Key Insert/Delete", "Backspace"},
        {"Key Control", "Tab"},         {"Key At", "["},               {"Key Asterisk", "]"},
        {"Key Up Arrow", "Delete"},     {"Key Restore", "Page Up"},    {"Key Run/Stop", "Escape"},
        {"Freeze", "Page Down"},  // (a freezer cartridge's button, beside RESTORE)
        {"Key Lck", "CapsLock"},        {"Key Colon", ";"},            {"Key Semicolon", "'"},
        {"Key Equal", "#"},             {"Key Return", "Return"},      {"Key Commodore", "Left Ctrl"},
        {"Key Left Shift", "Left Shift"}, {"Key Right Shift", "Right Shift"},
        {"Key Comma", ","},             {"Key Period", "."},           {"Key Slash", "/"},
        {"Key Cursor Up/Down", "Down"}, {"Key Cursor Left/Right", "Right"},
        {"Key Space", "Space"},
        // the first pad on port 2 (where most games read the joystick), the second on port 1
        {"P2 Button", "Pad1 A"},        {"P1 Button", "Pad2 A"},
        {"P1 Paddle X Fire", "Mouse Left"}, {"P2 Paddle X Fire", "Mouse Left"},
        {"P1 Paddle Y Fire", "Mouse Right"}, {"P2 Paddle Y Fire", "Mouse Right"},
        {"P1 Mouse Left", "Mouse Left"},     {"P2 Mouse Left", "Mouse Left"},
        {"P1 Mouse Right", "Mouse Right"},   {"P2 Mouse Right", "Mouse Right"},
    };
    for (const auto& [p, pad] : {std::pair{"P2 ", "Pad1 "}, std::pair{"P1 ", "Pad2 "}}) {
      const std::string n = p, d = pad;
      b[n + "Up"] = d + "Up, " + d + "LStickUp";
      b[n + "Down"] = d + "Down, " + d + "LStickDown";
      b[n + "Left"] = d + "Left, " + d + "LStickLeft";
      b[n + "Right"] = d + "Right, " + d + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& c64_factory() {
  static const C64Factory factory;
  return factory;
}

} // namespace vitrine::cores
