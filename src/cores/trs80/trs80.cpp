// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80.cpp, trs80_m.cpp, trs80_v.cpp, trs80_quik.cpp, trs80m3.cpp,
//               trs80m3_m.cpp and trs80m3_v.cpp (the machine's wiring, memory map, ports, interrupts,
//               cassette port, display and /CMD quickload)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The TRS-80 Model I and Model III, written from Radio Shack's technical reference handbooks, the
// Model III's technical reference manual, and MAME's trs80/trs80m3 drivers and their disk and tape
// formats (all BSD-3-Clause; see docs/trs80.md). The machine: a Z80 at 1.774083 MHz (Model I, the
// 10.6445 MHz master / 6) or 2.02752 MHz (Model III, 20.2752 MHz / 10); the ROM at &0000; the
// memory-mapped keyboard at &3800; the 1K video RAM at &3C00; RAM from &4000; the cassette port at
// &FF with its motor relay; the Model I's Expansion Interface (the 25 ms interrupt, the FD1771 at
// &37EC-&37EF, the printer at &37E8, 32K more RAM); the Model III's ports
// (E0 the interrupt mask and status, E4 the NMI mask and status, EC the hardware latch, F0-F4 the
// FD1793 and its drive select, F8 the printer) and its 30 Hz interrupt and 1500-baud cassette.
// EACA's Video Genie family (Dick Smith's System 80, the PMC-80, Hungary's HT-1080Z) is a Model I with a ROM of its
// own at &3000, a second cassette (port &FE bit 4), the printer at port &FD, a hardware switch for 32 columns and a
// reset key that is an NMI; the HT-1080Z adds an AY-3-8910 at ports &1E and &1F (EACA's Video Genie service manual,
// the EG3014 expander's manual and MAME's drivers).
// The LNW80 is LNW Research's: a Model I with its interface built in, a Z80A at 4 MHz or 1.77 MHz, 480 x 192 graphics
// and colour at port &FE, and a second disk controller for double density (its technical and operations manuals). The
// CP-500 is Prologica's Model III, with a machine code monitor in its ROM beneath the keyboard and the screen. The
// Meritum I and II are Mera-Elzab's Model I's with a U880 at 1.67 or 2.5 MHz and the boards in meritum.h.

#include "cores/trs80/trs80.h"

#include "common/hash.h"
#include "cores/trs80/aster_video.h"
#include "cores/trs80/disk.h"
#include "cores/trs80/genie3.h"
#include "cores/trs80/graphics_board.h"
#include "cores/trs80/keyboard.h"
#include "cores/trs80/lnw80_video.h"
#include "cores/trs80/max80.h"
#include "cores/trs80/meritum.h"
#include "cores/trs80/tape.h"
#include "cores/trs80/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "devices/storage/program/trs80_cmd/trs80_cmd.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using trs80::Disk;
using trs80::Video;

constexpr double kModelICpuHzExact = 10'644'500.0 / 6.0;
constexpr int kModelICpuHz = 1'774'083;
constexpr int kModelIFrameCycles = 29'568;  // the 672-dot line, 264 lines, / 6
// The Video Genie for 50 Hz televisions: a slower crystal and 312 lines (MAME's trs80.cpp).
constexpr double kGeniePalCpuHzExact = 10'480'000.0 / 6.0;
constexpr int kGeniePalCpuHz = 1'746'667;
constexpr int kGeniePalFrameCycles = 34'944;
constexpr int kModelIIICpuHz = 2'027'520;
constexpr int kModelIIIFrameCycles = 33'792;  // 60 Hz exactly
constexpr int kModelIRtcHz = 40;              // the Expansion Interface's 25 ms timer
constexpr int kModelIIIRtcHz = 30;            // the Model III's 1/33 second timer
// The Model 4's time is counted in its fast clock, 20.2752 MHz / 5; a T-state of the 2 MHz clock is two of these.
constexpr int kModel4FastHz = 4'055'040;
constexpr int kModel4FrameTicks = 67'584;  // 60 Hz exactly
constexpr int kModel4WaitTicks = 4'152;    // WAITIMOUT: the disk's /WAIT lets go after 1024 us
// The LNW80's time is counted in its 16 MHz crystal, whose CPU clock is that / 4 (HIGH) or / 9 (LOW). Its picture has a
// clock of its own, 3 x 3.579545 MHz, for 682 dots by 264 lines.
constexpr int kLnw80Hz = 16'000'000;
constexpr int kLnw80FrameTicks = 268'263;
constexpr int kLnw80HighTicks = 4;
constexpr int kLnw80LowTicks = 9;
// AUTO: a disk access drops the clock to LOW for the length of a one-shot. The manual doesn't give it; a second covers
// a track's reads and the steps between them.
constexpr std::int64_t kLnw80AutoLowTicks = kLnw80Hz;
// The Aster CT-80's time is counted in its fast clock, 14.1926 MHz / 4; a T-state of the slow one is two of these. Its
// 6845 makes 314 lines of 64 us, 49.8 Hz.
constexpr int kAsterFastHz = 3'548'150;
constexpr int kAsterFrameTicks = 71'304;
// The Meritums count their picture and their processor from one 10 MHz crystal: 107 cells of 6 dots by 312 lines, and a
// quarter or a sixth of it, by a jumper (MAME's meritum.cpp). Tapes saved by a real one have a bit every 2.153 ms,
// which the ROM's 3,580 cycles make at a sixth.
constexpr int kMeritumDots = 10'000'000;
constexpr int kMeritumFrameDots = 107 * 6 * 312;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

enum class Machine {
  LevelI,
  LevelII,
  ModelIII,
  Model4,
  Model4P,
  VideoGenie,
  GenieI,
  GenieII,
  HT1080Z,
  HT1080Z2,
  LNW80,
  CT80,
  CP500,
  MeritumI,
  MeritumII
};

Machine machine_of(const std::string& value) {
  if (value == "LevelI") {
    return Machine::LevelI;
  }
  if (value == "ModelIII") {
    return Machine::ModelIII;
  }
  if (value == "Model4") {
    return Machine::Model4;
  }
  if (value == "Model4P") {
    return Machine::Model4P;
  }
  if (value == "VideoGenie") {
    return Machine::VideoGenie;
  }
  if (value == "GenieI") {
    return Machine::GenieI;
  }
  if (value == "GenieII") {
    return Machine::GenieII;
  }
  if (value == "HT1080Z") {
    return Machine::HT1080Z;
  }
  if (value == "HT1080Z2") {
    return Machine::HT1080Z2;
  }
  if (value == "LNW80") {
    return Machine::LNW80;
  }
  if (value == "CT80") {
    return Machine::CT80;
  }
  if (value == "CP500") {
    return Machine::CP500;
  }
  if (value == "MeritumI") {
    return Machine::MeritumI;
  }
  if (value == "MeritumII") {
    return Machine::MeritumII;
  }
  return Machine::LevelII;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum(
        "model", "Model",
        "The machine: the Model I with Level I BASIC (4K) or Level II BASIC (16K), the Model III "
        "(48K, its Level II BASIC and built-in disk controller), the Model 4 (a Model III with a 4 MHz clock, "
        "an 80 x 24 screen and all its memory RAM for TRSDOS 6) or the portable Model 4P (which starts from a "
        "disk: it has no BASIC and no cassette port). The others are EACA's Model I compatibles: the Video Genie "
        "with its built-in cassette deck (sold as the System 80 and the PMC-80), the later Genie I with lower "
        "case and a machine code monitor, the Genie II with a numeric keypad in place of the deck, and the "
        "HT-1080Z of Hungary's schools with an AY-3-8910 sound chip. The LNW80 is LNW Research's: 48K and the disk "
        "interface built in, a 4 MHz clock, and 480 x 192 graphics with eight colours. The Aster CT-80 is Dutch: "
        "64K, 80-track drives, and a second memory map with an 80 x 25 screen for CP/M. The Lobo MAX-80 is American, "
        "with "
        "128K, a 5 MHz Z80B, an 80 x 24 screen and drives of both sizes: it has no BASIC in ROM, and starts from an "
        "LDOS or CP/M disk of its own. The CP-500 is Prologica's Model III from Brazil, with a machine code "
        "monitor. The Meritum I and II are Polish, from Mera-Elzab: Model I's with a U880 processor, a "
        "printer port and Polish letters, the II with 48K and a disk unit. The Genie III is EACA's business machine: a "
        "Z80A "
        "at 4 MHz, 64K, 80 columns, two 80-track drives and no BASIC in ROM. It starts from a disk of its own, G-DOS "
        "or "
        "CP/M.",
        "LevelII",
        {{"LevelI", "Model I (Level I BASIC, 4K)"},
         {"LevelII", "Model I (Level II BASIC, 16K)"},
         {"ModelIII", "Model III (48K)"},
         {"Model4", "Model 4"},
         {"Model4P", "Model 4P (portable)"},
         {"VideoGenie", "EACA Video Genie (System 80, PMC-80)"},
         {"GenieI", "EACA Genie I (System 80 blue label)"},
         {"GenieII", "EACA Genie II (System 80 Mark II, PMC-81)"},
         {"GenieIII", "EACA Genie III (Germany)"},
         {"HT1080Z", "HT-1080Z Series I"},
         {"HT1080Z2", "HT-1080Z Series II"},
         {"LNW80", "LNW Research LNW80"},
         {"CT80", "Aster CT-80"},
         {"MAX80", "Lobo MAX-80"},
         {"CP500", "Prologica CP-500"},
         {"MeritumI", "Mera-Elzab Meritum I"},
         {"MeritumII", "Mera-Elzab Meritum II"}});
    s.add_bool("expansion_interface", "Expansion Interface",
               "The Model I's Expansion Interface: 32K more RAM (48K in all), the 25 ms interrupt, the "
               "FD1771 disk controller and the printer port. Without it the Model I has 16K, no disks and "
               "no timer interrupt. On a Video Genie it is EACA's EG3014 Expander, which adds the same.",
               false);
    s.add_enum("model4_memory", "Model 4 memory",
               "The Model 4's and 4P's RAM: 64K as sold, or 128K with the second bank fitted, which TRSDOS 6 uses as a "
               "RAM disk.",
               "64", {{"64", "64K"}, {"128", "128K"}});
    s.add_bool(
        "graphics_board", "High-resolution graphics board",
        "Radio Shack's plug-in board for the Model 4 and 4P: 640 x 240 dots in 32K of its own, for BASICG and the "
        "programs that draw on it.",
        false);
    s.add_enum("disk_drives", "Disk drives",
               "The drives: the Expansion Interface's FD1771 with its 5.25\" single-sided drives (the Model I) "
               "or the Model III's and Model 4's built-in FD1793 and drives. None: a machine with no disk controller.",
               "2", {{"None", "None"}, {"1", "One"}, {"2", "Two"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette routine waits for the signal's next edge, the tape is moved on to "
               "just before it, and the loop's passes are accounted for. Every bit is still read from the "
               "signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape runs while the ROM's cassette relay is on (the Model I's port &FF bit 2, the Model "
               "III's port &EC bit 1), as a recorder's remote lead would.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the printer port, printing to a file (the GUI keeps each job in userdata/printer). "
               "Without one the status reads busy.",
               false);
    s.add_enum("television", "Television",
               "The Video Genie's picture: 50 Hz as sold in Europe and Australia, or 60 Hz as in North America. Its "
               "clock differs a little with it.",
               "50", {{"50", "50 Hz"}, {"60", "60 Hz"}})
        .for_models({"VideoGenie", "GenieI", "GenieII"});
    s.add_enum("lnw80_speed", "LNW80 speed",
               "Where the LNW80's HIGH/LOW key stands when it is switched on: LOW, the Model I's 1.77 MHz, for the Model "
               "I's games and tapes; or HIGH, 4 MHz, with tapes at 1000 baud. The key changes it while it runs.",
               "low", {{"low", "LOW (1.77 MHz)"}, {"high", "HIGH (4 MHz)"}})
        .for_models({"LNW80"});
    s.add_bool("ct80_ram_disk", "CT-80 RAM disk",
               "The Aster CT-80's RAM disk board: 512K at ports &D0 to &D7, which its CP/M uses as a drive. The CP/M "
               "disk that survives stops when it finds none.",
               true)
        .for_models({"CT80"});
    s.add_enum(
         "meritum_clock", "Meritum clock",
         "The jumper on the Meritum's board that sets its processor's speed. Tapes saved by a real Meritum were made "
         "at 1.67 MHz. At 2.5 MHz it needs tapes that run half as fast again.",
         "1.67", {{"1.67", "1.67 MHz"}, {"2.5", "2.5 MHz"}})
        .for_models({"MeritumI", "MeritumII"});
    s.add_enum("max80_boot", "MAX-80 starts from",
               "The Lobo MAX-80's switches, which name the kind of drive its boot ROM reads. Automatic follows the disk in "
               "the first drive.",
               "auto", {{"auto", "Automatic"}, {"5", "A 5.25-inch drive"}, {"8", "An 8-inch drive"}})
        .for_models({"MAX80"});
    s.add_string("max80_clock", "Clock start",
                 "The date and time the battery clock of the MAX-80 and the Genie III begins with: YYYY-MM-DD "
                 "HH:MM:SS. It is fixed so that a "
                 "recording replays alike.",
                 "1983-12-23 12:00:00")
        .for_models({"MAX80", "GenieIII"});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The speaker fed from the cassette port's output, and the HT-1080Z's sound chip.", 70, 0, 100);
    return s;
  }();
  return schema;
}

// The firmware and the machine's shape, worked out before the chips are made.
struct Setup {
  Machine machine = Machine::LevelII;
  bool expansion = false;
  int drive_count = 0;
  int cpu_hz = kModelICpuHz;
  double cpu_hz_exact = kModelICpuHzExact;
  int frame_cycles = kModelIFrameCycles;
  int meritum_dots = 6; // of its crystal, for each of the processor's cycles
  int ram_kb = 16;
  bool graphics_board = false;
  std::vector<std::uint8_t> rom;      // 0x3800 bytes (the CP-500 0x4000), &FF where the machine has none
  std::vector<std::uint8_t> chargen;  // 1K (Model I) or 2K (Model III, HT-1080Z)
  bool pal = false;                   // a Video Genie with a 50 Hz picture

  // The Model III and its successors, whose ports, keyboard and interrupts are the Model III's.
  [[nodiscard]] bool model_iii() const { return machine == Machine::ModelIII || cp500() || model_4(); }
  [[nodiscard]] bool cp500() const { return machine == Machine::CP500; }
  // The Model 4 and the 4P: the options register, 80 columns, the fast clock and the sound port.
  [[nodiscard]] bool model_4() const { return machine == Machine::Model4 || model_4p(); }
  [[nodiscard]] bool model_4p() const { return machine == Machine::Model4P; }
  // EACA's Model I compatibles and, among them, Hungary's HT-1080Z.
  [[nodiscard]] bool genie() const {
    return machine == Machine::VideoGenie || machine == Machine::GenieI || machine == Machine::GenieII || hungarian();
  }
  [[nodiscard]] bool hungarian() const { return machine == Machine::HT1080Z || machine == Machine::HT1080Z2; }
  // The Genie II has a numeric keypad where the others have their cassette deck, and one cassette socket.
  [[nodiscard]] bool second_cassette() const { return genie() && machine != Machine::GenieII; }
  [[nodiscard]] bool lnw80() const { return machine == Machine::LNW80; }
  // A CPU clock that a program or a key changes: time is counted in ticks of a faster one.
  [[nodiscard]] bool variable_clock() const { return model_4() || lnw80() || aster(); }
  [[nodiscard]] bool aster() const { return machine == Machine::CT80; }
  [[nodiscard]] bool meritum() const { return machine == Machine::MeritumI || meritum_ii(); }
  [[nodiscard]] bool meritum_ii() const { return machine == Machine::MeritumII; }
  [[nodiscard]] bool takes_expansion() const { return machine == Machine::LevelII || genie(); }
  [[nodiscard]] bool seven_bit() const { return machine == Machine::LevelII || genie(); }
  // The Video Genie of 1980 has seven video RAMs: bit 6 is not stored, and there is no lower case.
  [[nodiscard]] bool capitals_only() const { return machine == Machine::VideoGenie; }
  [[nodiscard]] Rational refresh_rate() const {
    return model_iii() ? Rational{60, 1}
           : lnw80()   ? Rational{kLnw80Hz, kLnw80FrameTicks}
           : aster()   ? Rational{kAsterFastHz, kAsterFrameTicks}
           : meritum() ? Rational{kMeritumDots, kMeritumFrameDots}
           : pal       ? Rational{10'480'000, 209'664}
                       : Rational{10'644'500, 177'408};
  }
};

std::vector<std::uint8_t> require_firmware(const CoreCreateParams& params, const char* id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error(std::string("The TRS-80 needs its firmware ") + id +
                             " (see the firmware manager): " + std::to_string(bytes) + " bytes expected.");
  }
  return std::move(*data);
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.machine = machine_of(sync.get_string("model"));
  s.expansion = s.takes_expansion() && sync.get_bool("expansion_interface");
  s.rom.assign(0x3800, 0xFF);
  if (s.machine == Machine::LevelI) {
    const auto rom = require_firmware(params, "trs80.level1", 0x1000);
    std::copy(rom.begin(), rom.end(), s.rom.begin());
    s.chargen = require_firmware(params, "trs80.chargen", 0x400);
    s.ram_kb = 4;
  } else if (s.lnw80()) {
    constexpr std::size_t kRomBytes = 0x800;
    std::size_t at = 0;
    for (const char* id : {"trs80.lnw_a", "trs80.lnw_a1", "trs80.lnw_b", "trs80.lnw_b1", "trs80.lnw_c", "trs80.lnw_c1"}) {
      const auto part = require_firmware(params, id, kRomBytes);
      std::copy(part.begin(), part.end(), s.rom.begin() + static_cast<std::ptrdiff_t>(at));
      at += kRomBytes;
    }
    s.chargen = require_firmware(params, "trs80.lnw_chargen", kRomBytes);
    s.ram_kb = 48;
    s.expansion = true;  // its interface is on the board
    s.cpu_hz = kLnw80Hz;
    s.cpu_hz_exact = kLnw80Hz;
    s.frame_cycles = kLnw80FrameTicks;
  } else if (s.aster()) {
    s.rom = require_firmware(params, "trs80.aster", 0x3800);
    s.chargen = require_firmware(params, "trs80.aster_chargen", trs80::AsterVideo::kCharacterRomBytes);
    s.ram_kb = 64;
    s.expansion = true;  // its disk board
    s.cpu_hz = kAsterFastHz;
    s.cpu_hz_exact = kAsterFastHz;
    s.frame_cycles = kAsterFrameTicks;
  } else if (s.genie()) {
    const auto a = require_firmware(params, "trs80.genie_a", 0x1000);
    const auto b = require_firmware(params, "trs80.genie_b", 0x1000);
    const auto c = require_firmware(params, "trs80.l2c", 0x1000);
    std::copy(a.begin(), a.end(), s.rom.begin());
    std::copy(b.begin(), b.end(), s.rom.begin() + 0x1000);
    std::copy(c.begin(), c.end(), s.rom.begin() + 0x2000);
    if (s.machine != Machine::VideoGenie) {
      const char* id = s.machine == Machine::HT1080Z2 ? "trs80.ht1080z2_ext" : "trs80.genie_ext";
      const auto extension = require_firmware(params, id, 0x800);
      std::copy(extension.begin(), extension.end(), s.rom.begin() + 0x3000);
    }
    s.chargen = s.machine == Machine::HT1080Z    ? require_firmware(params, "trs80.ht1080z_chargen", 0x800)
                : s.machine == Machine::HT1080Z2 ? require_firmware(params, "trs80.ht1080z2_chargen", 0x800)
                                                 : require_firmware(params, "trs80.chargen", 0x400);
    s.ram_kb = s.expansion ? 48 : 16;
    s.pal = s.hungarian() || sync.get_string("television") == "50";
    if (s.pal) {
      s.cpu_hz = kGeniePalCpuHz;
      s.cpu_hz_exact = kGeniePalCpuHzExact;
      s.frame_cycles = kGeniePalFrameCycles;
    }
  } else if (s.machine == Machine::LevelII) {
    auto a = require_firmware(params, "trs80.l2a", 0x1000);
    auto b = require_firmware(params, "trs80.l2b", 0x1000);
    auto c = require_firmware(params, "trs80.l2c", 0x1000);
    std::copy(a.begin(), a.end(), s.rom.begin());
    std::copy(b.begin(), b.end(), s.rom.begin() + 0x1000);
    std::copy(c.begin(), c.end(), s.rom.begin() + 0x2000);
    s.chargen = require_firmware(params, "trs80.chargen", 0x400);
    s.ram_kb = s.expansion ? 48 : 16;
  } else if (s.model_4()) {
    if (s.model_4p()) {
      const auto boot = require_firmware(params, "trs80.m4pboot", 0x1000);
      std::copy(boot.begin(), boot.end(), s.rom.begin());
      s.chargen = require_firmware(params, "trs80.m4pchargen", 0x800);
    } else {
      s.rom = require_firmware(params, "trs80.m4", 0x3800);
      s.chargen = require_firmware(params, "trs80.m3chargen", 0x800);
    }
    s.cpu_hz = kModel4FastHz;
    s.cpu_hz_exact = kModel4FastHz;
    s.frame_cycles = kModel4FrameTicks;
    s.ram_kb = sync.get_string("model4_memory") == "128" ? 128 : 64;
    s.graphics_board = sync.get_bool("graphics_board");
  } else if (s.meritum()) {
    constexpr std::size_t kRomBytes = 0x800;
    static constexpr const char* kMeritumI[] = {"trs80.meritum_0", "trs80.meritum_1", "trs80.meritum_2",
                                                "trs80.meritum_3", "trs80.meritum_4", "trs80.meritum_5",
                                                "trs80.meritum_6"};
    static constexpr const char* kMeritumII[] = {"trs80.meritum2_0", "trs80.meritum_1",  "trs80.meritum_2",
                                                 "trs80.meritum2_3", "trs80.meritum2_4", "trs80.meritum_5",
                                                 "trs80.meritum2_6"};
    std::size_t at = 0;
    for (const char* id : s.meritum_ii() ? kMeritumII : kMeritumI) {
      const auto part = require_firmware(params, id, kRomBytes);
      std::copy(part.begin(), part.end(), s.rom.begin() + static_cast<std::ptrdiff_t>(at));
      at += kRomBytes;
    }
    s.chargen = s.meritum_ii() ? require_firmware(params, "trs80.meritum2_chargen", 0x1000)
                               : require_firmware(params, "trs80.meritum_chargen", 0x800);
    s.meritum_dots = sync.get_string("meritum_clock") == "2.5" ? 4 : 6;
    s.cpu_hz = kMeritumDots / s.meritum_dots;
    s.cpu_hz_exact = static_cast<double>(kMeritumDots) / s.meritum_dots;
    s.frame_cycles = kMeritumFrameDots / s.meritum_dots;
    s.ram_kb = s.meritum_ii() ? 48 : 16;
  } else if (s.cp500()) {
    s.rom = require_firmware(params, "trs80.cp500", 0x4000);
    s.chargen = require_firmware(params, "trs80.cp500_chargen", 0x800);
    s.cpu_hz = kModelIIICpuHz;
    s.cpu_hz_exact = kModelIIICpuHz;
    s.frame_cycles = kModelIIIFrameCycles;
    s.ram_kb = 48;
  } else {
    auto a = require_firmware(params, "trs80.m3a", 0x2000);
    auto b = require_firmware(params, "trs80.m3b", 0x1000);
    auto c = require_firmware(params, "trs80.m3c", 0x800);
    std::copy(a.begin(), a.end(), s.rom.begin());
    std::copy(b.begin(), b.end(), s.rom.begin() + 0x2000);
    std::copy(c.begin(), c.end(), s.rom.begin() + 0x3000);
    s.chargen = require_firmware(params, "trs80.m3chargen", 0x800);
    s.cpu_hz = kModelIIICpuHz;
    s.cpu_hz_exact = kModelIIICpuHz;
    s.frame_cycles = kModelIIIFrameCycles;
    s.ram_kb = 48;
  }
  const auto& drives = sync.get_string("disk_drives");
  s.drive_count = drives == "None" ? 0 : drives == "1" ? 1 : 2;
  if (s.machine == Machine::LevelI || s.machine == Machine::MeritumI || (s.takes_expansion() && !s.expansion)) {
    s.drive_count = 0;
  }
  return s;
}

class Trs80;

struct Link {
  Trs80* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }  // IM 1 (and the pull-ups in IM 0)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Trs80 final : public Core,
                    private MemoryDomains,
                    private MediaBay,
                    private OnScreenKeyboard,
                    private DriveLight,
                    private TapeDeckStatus,
                    private Debuggable,
                    private Disassembler,
                    private Tracer,
                    private ExecHooks,
                    private emu::Printer,
                    private DriveActivity,
                    private DiskInfo {
  friend struct Link;

public:
  explicit Trs80(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        video_(setup_.model_iii() ? Video::Machine::ModelIII
               : setup_.meritum() ? Video::Machine::Meritum
                                  : Video::Machine::ModelI,
               setup_.chargen),
        lnw80_video_(setup_.chargen), aster_video_(setup_.chargen), controller_def_("TRS-80 Controller"), synth_(4096) {
    const auto& sync = params.sync_settings;
    ram_.assign(static_cast<std::size_t>(setup_.ram_kb) * 1024, 0);
    accelerate_ = sync.get_bool("accelerate_loaders");
    auto_tape_ = sync.get_bool("auto_tape");
    printer_fitted_ = sync.get_bool("printer");
    printed_.reserve(kPrintedRoom);
    // (the Model 4's is the frame's: every one at 4 MHz, every other at 2 MHz)
    rtc_interval_ = setup_.model_4() ? kModel4FrameTicks
                                     : setup_.cpu_hz / (setup_.model_iii() ? kModelIIIRtcHz : kModelIRtcHz);

    for (const auto& k : setup_.genie()   ? trs80::genie_keys(setup_.machine == Machine::GenieII)
                         : setup_.lnw80() ? trs80::lnw80_keys()
                         : setup_.aster() ? trs80::aster_keys()
                         : setup_.meritum() ? trs80::meritum_keys()
                                            : trs80::keys()) {
      Contact c;
      c.index = controller_def_.add_button(k.control, "Keyboard");
      c.row = k.row;
      c.bit = k.bit;
      c.row2 = k.row2;
      c.bit2 = k.bit2;
      contacts_.push_back(c);
    }
    if (setup_.model_4()) {
      for (const auto& k : trs80::model4_keys()) {
        Contact c;
        c.index = controller_def_.add_button(k.control, "Keyboard");
        c.row = k.row;
        c.bit = k.bit;
        contacts_.push_back(c);
      }
    }
    if (!setup_.model_4p()) {
      for (const char* t :
           {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
        tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
      }
    }
    if (setup_.second_cassette()) {
      for (const char* t : {"Play Tape 2", "Stop Tape 2", "RTZ Tape 2", "Record Tape 2"}) {
        tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
      }
    }
    if (setup_.genie()) {
      btn_page_ = controller_def_.add_button("Key Page", "Keyboard");
      btn_video_cut_ = controller_def_.add_button("Video Cut", "Switches");
    }
    if (setup_.lnw80()) {
      btn_speed_ = controller_def_.add_button("Key High Low", "Keyboard");
      high_speed_ = sync.get_string("lnw80_speed") == "high";
      graphics_ram_.assign(trs80::Lnw80Video::kGraphicsBytes, 0);
    }
    if (setup_.aster()) {
      btn_alpha_lock_ = controller_def_.add_button("Key Shift Lock", "Keyboard");
      if (sync.get_bool("ct80_ram_disk")) {
        ram_disk_.assign(kAsterRamDiskBytes, 0);
      }
    }
    if (setup_.meritum()) {
      btn_nmi_ = controller_def_.add_button("Key NMI", "Keyboard");
      fit_meritum_boards();
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    if (setup_.model_4p()) {
      tape_slot_ = kNoSlot;
    } else {
      media_slots_.push_back({"tape", "Tape", {"cas", "wav", "csw"}});
      tape_slot_ = 0;
    }
    if (setup_.second_cassette()) {
      tape2_slot_ = media_slots_.size();
      media_slots_.push_back({"tape2", "Tape 2", {"cas", "wav", "csw"}});
    }
    program_slot_ = media_slots_.size();
    media_slots_.push_back({"program", "Program", {"cmd"}, false});
    if (setup_.drive_count > 0) {
      disk_ = std::make_unique<Disk>(
          setup_.model_4()     ? Disk::Machine::Model4
          : setup_.model_iii() ? Disk::Machine::ModelIII
          : setup_.lnw80()     ? Disk::Machine::Lnw80
          : setup_.aster()     ? Disk::Machine::Aster
          : setup_.genie()     ? Disk::Machine::Genie
                               : Disk::Machine::ModelI,
          setup_.cpu_hz);
      disk_->set_drive_count(setup_.drive_count);
      disk_->interrupt = [this](bool on) { disk_interrupt(on); };
      disk_->data_request = [this](bool on) { disk_data_request(on); };
      disk_slot_ = media_slots_.size();
      media_slots_.push_back({"disk", "Drive A", devices::with_flux_extensions({"dsk", "dmk", "jv1", "jv3"})});
      if (setup_.drive_count > 1) {
        media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"dsk", "dmk", "jv1", "jv3"})});
      }
    }
    find_tape_loops();
    synth_.set_rates(setup_.cpu_hz_exact, kAudioSampleRate);
    if (setup_.hungarian()) {
      ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
      ay_.set_pan(devices::Ay3891x::Pan::Mono);
      // No source found gives the chip's clock. The CPU's is the one on the board within the chip's 1 to 2 MHz.
      ay_.init(setup_.cpu_hz, setup_.cpu_hz, setup_.frame_cycles);
    }
    if (setup_.lnw80()) {
      screen_.assign(static_cast<std::size_t>(trs80::Lnw80Video::kWidth) * trs80::Lnw80Video::kHeight, 0);
      picture_.assign(static_cast<std::size_t>(kLnw80FramedWidth) * kFramedHeight, 0xFF000000u);
    } else if (setup_.aster()) {
      picture_.assign(static_cast<std::size_t>(trs80::AsterVideo::kMaxWidth) * trs80::AsterVideo::kHeight, 0xFF000000u);
    } else if (setup_.model_4()) {
      screen_.assign(static_cast<std::size_t>(Video::kModel4Width) * Video::kModel4Height, 0);
      picture_.assign(static_cast<std::size_t>(Video::kModel4Width * 5 / 4) * kModel4FramedHeight, 0xFF000000u);
    } else {
      screen_.assign(static_cast<std::size_t>(video_.width(false)) * Video::kHeight, 0);
      picture_.assign(static_cast<std::size_t>(framed_width(false)) * kFramedHeight, 0xFF000000u);
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  [[nodiscard]] Rational refresh_rate() const override { return setup_.refresh_rate(); }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  [[nodiscard]] VideoView video() const override {
    if (setup_.model_4()) {
      // Both of the Model 4's screens are as wide as each other (512 dots of 10.1376 MHz, 640 of 12.672 MHz) on the
      // same 264 lines; 80 x 24, 240 lines, fills the tube 4:3, and 64 x 16 has 192 of them.
      const auto shape = model4_shape();
      return {picture_.data(), shape.width * 5 / 4, kModel4FramedHeight, shape.width * 5 / 4, 800, 576, 1};
    }
    if (setup_.lnw80()) {
      // the frame is 56 of the line's 63.5 us and 240 of its 264 lines: a tube's 4:3
      return {picture_.data(), kLnw80FramedWidth, kFramedHeight, kLnw80FramedWidth, kLnw80FramedWidth,
              kLnw80FramedWidth * 3 / 4, 1};
    }
    if (setup_.aster()) {
      // 48 of the line's 64 us and 312 of its 314 lines: a tube's 4:3
      const int width = aster_width_;
      return {picture_.data(), width, trs80::AsterVideo::kHeight, width, 800, 600, 1};
    }
    if (setup_.meritum()) {
      // the screen is 38.4 of the line's 52 us that show, and 192 of 288 lines: a tube's 4:3
      return {picture_.data(), framed_width(wide_), kFramedHeight, framed_width(wide_), framed_width(false),
              kMeritumScreenHeight * kFramedHeight / Video::kHeight, 1};
    }
    // the screen in its black border, the aspect as the screen alone had it (366 or 436 virtual lines for its
    // 192), scaled to the framed picture
    const int width = framed_width(wide_);
    const int normal = framed_width(false);
    const int virtual_height = (setup_.model_iii() ? 436 : 366) * kFramedHeight / Video::kHeight;
    return {picture_.data(), width, kFramedHeight, width, normal, virtual_height, 1};
  }

  // The picture is the 64 x 16 screen inside the black border a monitor shows round it: an eighth of the screen's
  // width either side and 24 lines above and below (the TRS-80 draws no border colour; its tube is black there).
  static constexpr int kBorderLines = 24;
  static constexpr int kMeritumScreenHeight = 260;  // what its 384 dots' width makes of the 192 lines
  static constexpr int kFramedHeight = Video::kHeight + 2 * kBorderLines;
  static constexpr int kLnw80Border = trs80::Lnw80Video::kWidth / 8;
  static constexpr int kLnw80FramedWidth = trs80::Lnw80Video::kWidth + 2 * kLnw80Border;
  void frame_lnw80_screen() {
    // (all of the frame but the screen stays black)
    constexpr int kWidth = trs80::Lnw80Video::kWidth;
    for (int y = 0; y < trs80::Lnw80Video::kHeight; ++y) {
      std::copy_n(screen_.data() + static_cast<std::size_t>(y) * kWidth, kWidth,
                  picture_.data() + static_cast<std::size_t>(y + kBorderLines) * kLnw80FramedWidth + kLnw80Border);
    }
  }
  [[nodiscard]] int border_dots(bool wide) const { return video_.width(wide) / 8; }
  [[nodiscard]] int framed_width(bool wide) const { return video_.width(wide) + 2 * border_dots(wide); }
  static constexpr int kModel4FramedHeight = Video::kModel4Height + 2 * kBorderLines;
  [[nodiscard]] Video::Shape model4_shape() const {
    return Video::model4_shape({shown_.eighty, shown_.wide, false, false, 0});
  }
  void frame_model4_screen() {
    const auto shape = model4_shape();
    const int border = shape.width / 8;
    const int framed = shape.width + 2 * border;
    const int top = (kModel4FramedHeight - shape.height) / 2;
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    for (int y = 0; y < shape.height; ++y) {
      std::copy_n(screen_.data() + static_cast<std::size_t>(y) * shape.width, shape.width,
                  picture_.data() + static_cast<std::size_t>(y + top) * framed + border);
    }
  }
  void frame_screen() {
    const int width = video_.width(wide_);
    const int framed = framed_width(wide_);
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    for (int y = 0; y < Video::kHeight; ++y) {
      std::copy_n(screen_.data() + static_cast<std::size_t>(y) * width, width,
                  picture_.data() + static_cast<std::size_t>(y + kBorderLines) * framed + border_dots(wide_));
    }
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume")) * 60;
    ay_.set_volume(static_cast<int>(s.get_int("volume")));
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (setup_.genie() || setup_.lnw80()) {
      if (reset && !reset_held_) {
        reset_key();
      }
    } else if (!reset && reset_held_) {
      reset_machine();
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
    if (setup_.genie()) {
      const bool cut = input.pressed(btn_video_cut_);
      if (cut && !video_cut_held_) {
        video_cut_ = !video_cut_;
      }
      video_cut_held_ = cut;
      page_ = input.pressed(btn_page_);
    }
    if (setup_.lnw80()) {
      const bool speed = input.pressed(btn_speed_);
      if (speed && !speed_held_) {
        high_speed_ = !high_speed_;
        update_lnw80_clock();
      }
      speed_held_ = speed;
    }
    if (setup_.aster()) {
      const bool lock = input.pressed(btn_alpha_lock_);
      if (lock && !alpha_lock_held_) {
        alpha_lock_ = !alpha_lock_;
      }
      alpha_lock_held_ = lock;
    }
    if (meritum_) {
      meritum_->nmi_key(input.pressed(btn_nmi_));
    }
    read_controls(input);
    polled_ = false;
    update_irq();

    const auto frame_end = setup_.frame_cycles;
    while (frame_time() < frame_end) {
      const auto t = now();
      if (rtc_next_ <= t) {
        fire_rtc();
      }
      if (tape_next_ != kNever && tape_next_ <= t) {
        service_tape(t);
      }
      if (auto_low_ && t >= auto_low_until_) {
        auto_low_ = false;
        update_lnw80_clock();
      }
      if (reset_held_ && !setup_.genie() && !setup_.lnw80()) {
        set_frame_time(frame_end);  // the reset button holds the CPU; the rest of the machine runs
        break;
      }
      const auto before = cpu_.TotalExecutedCycles;
      cpu_.ExecuteOne();
      if (meritum_) {
        meritum_->run(static_cast<int>(cpu_.TotalExecutedCycles - before));
      }
      if (cpu_.FlagW && disk_) {
        disk_->catch_up(now());  // the disk runs while /WAIT holds the CPU
        if (setup_.model_4() && wait_on_ && now() >= wait_until_) {
          release_wait();
        }
      }
    }
    service_tape(now());
    if (setup_.variable_clock()) {
      set_frame_time(frame_time() - frame_end);
    } else {
      cpu_.TotalExecutedCycles -= frame_end;
    }
    frame_base_ += frame_end;
    if (disk_) {
      disk_->catch_up(now());
    }
    if (setup_.aster()) {
      if (flags.render_video) {
        aster_width_ = aster_video_.width();
        aster_video_.render(video_ram_, wide_, picture_.data());
      }
      aster_video_.end_frame();
    } else if (flags.render_video && setup_.model_4()) {
      const bool graphics = graphics_.shown();
      shown_ = {(options_ & kOptionEighty) != 0, wide_};
      if (!graphics || graphics_.mixed()) {
        // the graphics board, while it is shown, turns reverse video off (ENGRAF)
        video_.render_model4(video_ram_.data(),
                             {shown_.eighty, shown_.wide, (options_ & kOptionInverse) != 0 && !graphics,
                              (port_ec_ & 0x08) != 0, crtc_start_},
                             screen_.data());
      }
      if (graphics) {
        shown_ = {shown_.eighty || !graphics_.mixed(), false};
        const auto shape = model4_shape();
        graphics_.render(shape.width / 8, shape.height, wide_, screen_.data());
      }
      frame_model4_screen();
    } else if (flags.render_video && setup_.lnw80()) {
      lnw80_video_.render(std::span(video_ram_).first(0x400), graphics_ram_, port_fe_, wide_, screen_.data());
      frame_lnw80_screen();
    } else if (flags.render_video && setup_.genie()) {
      wide_ = video_cut_;
      video_.render_genie(video_ram_.data(), {video_cut_, page_, setup_.capitals_only()}, screen_.data());
      frame_screen();
    } else if (flags.render_video && setup_.meritum()) {
      video_.render_meritum(video_ram_.data(), wide_, screen_.data());
      frame_screen();
    } else if (flags.render_video) {
      video_.render(video_ram_.data(), wide_, setup_.seven_bit(), screen_.data());
      frame_screen();
    }
    if (setup_.hungarian()) {
      ay_.end_frame(synth_);
    }
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  // ---- the bus ----

  // The Model 4's options register, port &84 (Model 4 Technical Reference Manual, 3.1.4): bits 0-1 the memory map,
  // bit 2 80 x 24, bit 3 reverse video for the characters with bit 7 set, bits 4-6 the 128K machine's banks, bit 7 the
  // half of the video RAM at &3C00.
  static constexpr std::uint8_t kOptionMap = 0x03, kOptionEighty = 0x04, kOptionInverse = 0x08,
                                kOptionSourceBank = 0x10, kOptionBankOn = 0x20, kOptionLowHalf = 0x40,
                                kOptionVideoPage = 0x80;

  // What the Model 4 has at an address, for each of its four memory maps: I the Model III's (ROM, or the 4P's boot ROM
  // and write-protected RAM under it), II RAM for ROM, III RAM with the keyboard and all 2K of video RAM at the top,
  // IV RAM throughout.
  enum class Region { Rom, Ram, Keyboard, Video, PrinterStatus, Interface };
  struct Place {
    Region region = Region::Ram;
    std::size_t offset = 0;
    bool writable = true;
  };
  [[nodiscard]] Place model4_place(std::uint16_t a) const {
    const int map = options_ & kOptionMap;
    const std::size_t page = (options_ & kOptionVideoPage) != 0 ? 0x400 : 0;
    if (map < 2 && a < 0x4000) {
      if (a >= 0x3C00) {
        return {Region::Video, page + a - 0x3C00, true};
      }
      if (a >= 0x3800) {
        return {Region::Keyboard, a, false};
      }
      if (map == 0 && (a == 0x37E8 || a == 0x37E9)) {
        return {Region::PrinterStatus, a, true};
      }
      if (setup_.model_4p()) {
        // The boot ROM covers the first 4K's reads while port &9C has it on; RAM is under it. In map I that RAM, which
        // holds the Model III ROMs once they have been loaded from disk, cannot be written.
        if (boot_rom_on_ && a < 0x1000) {
          return {Region::Rom, a, map != 0};
        }
        return {Region::Ram, ram_offset(a), map != 0};
      }
      if (map == 0) {
        return {Region::Rom, a, false};
      }
    }
    if (map == 2 && a >= 0xF400) {
      return a >= 0xF800 ? Place{Region::Video, static_cast<std::size_t>(a - 0xF800), true}
                         : Place{Region::Keyboard, a, false};
    }
    return {Region::Ram, ram_offset(a), true};
  }
  // The Aster CT-80's port &FE: bit 0 the fast clock, bit 1 the boot ROM below &3000, bit 2 RAM there in place of
  // BASIC, bit 3 the CP/M map, bit 4 HALT left to stop the processor (0: it makes an NMI), bit 5 RAM throughout.
  static constexpr std::uint8_t kAsterFast = 0x01, kAsterBootLow = 0x02, kAsterRamLow = 0x04, kAsterCpm = 0x08,
                                kAsterHalt = 0x10, kAsterAllRam = 0x20;
  static constexpr std::size_t kAsterRamDiskBytes = 0x80000;
  static constexpr std::size_t kAsterBootRom = 0x3000;
  // Its two maps (Fred Jan Kraan's portFEandMemoryMap.txt). The Model I's has the devices from &3000 up; CP/M's
  // has them &BC00 higher, out of its programs' way, with all 2K of the video RAM. RAM is under both, and a write to a
  // ROM's address goes to it.
  [[nodiscard]] Place aster_place(std::uint16_t a) const {
    if ((port_fe_ & kAsterAllRam) != 0) {
      return {Region::Ram, a, true};
    }
    if (a < 0x3000) {
      if ((port_fe_ & kAsterBootLow) != 0) {
        return {Region::Rom, kAsterBootRom + (a & 0x7FFu), true};
      }
      return {(port_fe_ & kAsterRamLow) != 0 ? Region::Ram : Region::Rom, a, true};
    }
    constexpr int kCpmOffset = 0xBC00;
    const int base = (port_fe_ & kAsterCpm) != 0 ? a - kCpmOffset : a;
    if (base < 0x3000 || base >= 0x4400) {
      return {Region::Ram, a, true};
    }
    if (base >= 0x3C00) {
      // the Model I's 1K is the second half of the video RAM
      if ((port_fe_ & kAsterCpm) != 0) {
        return {Region::Video, static_cast<std::size_t>(base - 0x3C00), true};
      }
      return base < 0x4000 ? Place{Region::Video, static_cast<std::size_t>(base - 0x3800), true}
                           : Place{Region::Ram, a, true};
    }
    if (base >= 0x3800) {
      return {Region::Keyboard, a, true};
    }
    if (base >= 0x37E0 && base <= 0x37EF) {
      return {Region::Interface, static_cast<std::size_t>(base), true};
    }
    return {Region::Rom, static_cast<std::size_t>(base), true};
  }
  void wait_for_aster_video() { clock_base_ += aster_video_.wait(frame_time(), setup_.frame_cycles); }
  [[nodiscard]] std::uint8_t read_aster(std::uint16_t a) {
    const auto place = aster_place(a);
    switch (place.region) {
    case Region::Rom:
      return setup_.rom[place.offset];
    case Region::Keyboard:
      return keyboard_read(static_cast<std::uint8_t>(a));
    case Region::Video:
      wait_for_aster_video();
      return video_ram_[place.offset];
    case Region::Interface:
      return interface_read(static_cast<std::uint16_t>(place.offset));
    case Region::PrinterStatus:
    case Region::Ram:
      break;
    }
    return ram_[a];
  }
  [[nodiscard]] std::uint8_t peek_aster(std::uint16_t a) const {
    const auto place = aster_place(a);
    switch (place.region) {
    case Region::Rom:
      return setup_.rom[place.offset];
    case Region::Keyboard:
      return keyboard_peek(a);
    case Region::Video:
      return video_ram_[place.offset];
    case Region::Interface:
      return interface_peek(static_cast<std::uint16_t>(place.offset));
    case Region::PrinterStatus:
    case Region::Ram:
      break;
    }
    return ram_[a];
  }
  void write_aster(std::uint16_t a, std::uint8_t v) {
    const auto place = aster_place(a);
    if (place.region == Region::Video) {
      wait_for_aster_video();
      video_ram_[place.offset] = v;
    } else if (place.region == Region::Interface) {
      interface_write(static_cast<std::uint16_t>(place.offset), v);
    } else if (place.region != Region::Keyboard) {  // (there, the interrupt vector of a board few machines had)
      ram_[a] = v;
    }
  }
  void set_aster_map(std::uint8_t v) {
    if (((port_fe_ ^ v) & kAsterFast) != 0) {
      set_fast_clock((v & kAsterFast) != 0);
    }
    port_fe_ = v;
  }
  // A program that halts goes to &0066 while port &FE bit 4 is clear, as the Model I's reset button would send it.
  void aster_opcode(std::uint16_t a) {
    constexpr std::uint8_t kHaltOpcode = 0x76;
    if ((port_fe_ & kAsterHalt) == 0 && peek_aster(a) == kHaltOpcode) {
      cpu_.SetNonMaskableInterrupt(false);
      cpu_.SetNonMaskableInterrupt(true);
    }
  }
  // The RAM disk board: ports &D2 to &D7 the address, two for each byte, &D0 the byte there and &D1 the same and on to
  // the next.
  [[nodiscard]] std::uint8_t ram_disk_read(int port) {
    if (port >= 2) {
      return static_cast<std::uint8_t>(ram_disk_address_ >> ((port / 2 - 1) * 8));
    }
    const auto v = ram_disk_address_ < ram_disk_.size() ? ram_disk_[ram_disk_address_] : std::uint8_t{0xFF};
    advance_ram_disk(port);
    return v;
  }
  void ram_disk_write(int port, std::uint8_t v) {
    if (port >= 2) {
      const int shift = (port / 2 - 1) * 8;
      ram_disk_address_ = (ram_disk_address_ & ~(0xFFu << shift)) | static_cast<std::uint32_t>(v) << shift;
      return;
    }
    if (ram_disk_address_ < ram_disk_.size()) {
      ram_disk_[ram_disk_address_] = v;
    }
    advance_ram_disk(port);
  }
  void advance_ram_disk(int port) {
    if (port == 1) {
      ram_disk_address_ = (ram_disk_address_ + 1) & 0xFFFFFF;
    }
  }

  // With 128K fitted, either half of the CPU's memory can be either half of the second 64K.
  [[nodiscard]] std::size_t ram_offset(std::uint16_t a) const {
    std::size_t bank = a >> 15;
    if (setup_.ram_kb == 128 && (options_ & kOptionBankOn) != 0 && (bank == 0) == ((options_ & kOptionLowHalf) != 0)) {
      bank = (options_ & kOptionSourceBank) != 0 ? 3 : 2;
    }
    return bank * 0x8000 + (a & 0x7FFF);
  }
  [[nodiscard]] std::uint8_t read_model4(std::uint16_t a) {
    const auto place = model4_place(a);
    switch (place.region) {
    case Region::Rom:
      return setup_.rom[place.offset];
    case Region::Keyboard:
      return keyboard_read(static_cast<std::uint8_t>(a));
    case Region::Video:
      wait_for_video();
      return video_ram_[place.offset];
    case Region::PrinterStatus:
      return printer_status();
    case Region::Interface:
    case Region::Ram:
      break;
    }
    return ram_[place.offset];
  }
  void write_model4(std::uint16_t a, std::uint8_t v) {
    const auto place = model4_place(a);
    if (!place.writable) {
      return;
    }
    switch (place.region) {
    case Region::Rom:
      ram_[ram_offset(a)] = v;  // (the RAM under the 4P's boot ROM)
      return;
    case Region::Video:
      wait_for_video();
      video_ram_[place.offset] = v;
      return;
    case Region::PrinterStatus:
      printer_write(v);
      return;
    case Region::Ram:
      ram_[place.offset] = v;
      return;
    case Region::Interface:
    case Region::Keyboard:
      return;
    }
  }
  [[nodiscard]] std::uint8_t keyboard_peek(std::uint16_t a) const {
    std::uint8_t v = 0;
    for (std::size_t row = 0; row < 8; ++row) {
      if ((static_cast<std::uint8_t>(a) & (1u << row)) != 0) {
        v = static_cast<std::uint8_t>(v | matrix_[row]);
      }
    }
    return v;
  }
  [[nodiscard]] std::uint8_t peek_model4(std::uint16_t a) const {
    const auto place = model4_place(a);
    switch (place.region) {
    case Region::Rom:
      return setup_.rom[place.offset];
    case Region::Keyboard:
      return keyboard_peek(a);
    case Region::Video:
      return video_ram_[place.offset];
    case Region::PrinterStatus:
      return printer_status();
    case Region::Interface:
    case Region::Ram:
      break;
    }
    return ram_[place.offset];
  }

  // The Model 4's clock. The manual's figure 3-3 has the 4 MHz clock slowed for each opcode fetch, two of its four
  // T-states twice as long (a Model 4; the 4P's gate array version is taken not to), and figure 3-5 has one wait state
  // in each access to the video RAM while port &EC bit 5 has video waits on.
  void on_opcode_fetch() {
    if (setup_.machine == Machine::Model4 && ticks_per_cycle_ == 1) {
      clock_base_ += 2;
    }
  }
  void wait_for_video() {
    if ((port_ec_ & 0x20) != 0) {
      clock_base_ += ticks_per_cycle_;
    }
  }

  // The Video Genie of 1980 makes bit 6 from the two beside it, as the Model I did: set for the codes &00-&1F.
  [[nodiscard]] std::uint8_t video_read(std::uint16_t a) const {
    const auto v = video_ram_[a - 0x3C00];
    if (!setup_.capitals_only()) {
      return v;
    }
    return static_cast<std::uint8_t>((v & 0xBF) | ((v & 0xA0) == 0 ? 0x40 : 0));
  }
  // The LNW80's graphics RAM, six bits wide, in place of everything below &4000 (port &FE bit 3).
  [[nodiscard]] bool graphics_ram_at(std::uint16_t a) const {
    return setup_.lnw80() && a < 0x4000 && (port_fe_ & trs80::Lnw80Video::kGraphicsRamIn) != 0;
  }
  static constexpr std::uint8_t kGraphicsBits = 0x3F;
  // Its waits at 4 MHz (technical manual, "Z80A CPU"): one state for a read of the ROM, and one or two, by where the
  // access falls in the video's own, for the video memories. One is taken.
  void wait_lnw80(int reads) {
    if (ticks_per_cycle_ == kLnw80HighTicks) {
      clock_base_ += static_cast<std::int64_t>(reads) * kLnw80HighTicks;
    }
  }
  [[nodiscard]] std::int64_t loop_ticks(int cycles, int rom_reads) const {
    const bool waits = setup_.lnw80() && ticks_per_cycle_ == kLnw80HighTicks;
    return static_cast<std::int64_t>(cycles + (waits ? rom_reads : 0)) * ticks_per_cycle_;
  }
  void update_lnw80_clock() {
    const auto at = frame_time();
    ticks_per_cycle_ = high_speed_ && !auto_low_ ? kLnw80HighTicks : kLnw80LowTicks;
    set_frame_time(at);
  }
  void disk_accessed() {
    if (setup_.lnw80() && high_speed_) {
      auto_low_until_ = now() + kLnw80AutoLowTicks;
      if (!auto_low_) {
        auto_low_ = true;
        update_lnw80_clock();
      }
    }
  }

  // The CP-500 reads the second half of each 4K of its ROM while a flip-flop holds address line 11 up: how the monitor
  // beneath the keyboard and the screen is copied into RAM.
  [[nodiscard]] std::uint8_t model3_rom(std::uint16_t a) const {
    return setup_.rom[a | (rom_shifted_ ? 0x800u : 0u)];
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t a) {
    if (setup_.model_4()) {
      return read_model4(a);
    }
    if (setup_.aster()) {
      return read_aster(a);
    }
    if (setup_.lnw80() && a < 0x4000) {
      if (a < 0x3000 || a >= 0x3C00 || graphics_ram_at(a)) {
        wait_lnw80(1);
      }
      if (graphics_ram_at(a)) {
        return graphics_ram_[a];
      }
    }
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      return offset < ram_.size() ? ram_[offset] : 0xFF;
    }
    if (a >= 0x3C00) {
      return video_read(a);
    }
    if (a >= 0x3800) {
      return keyboard_read(static_cast<std::uint8_t>(a));
    }
    if (setup_.model_iii()) {
      return a == 0x37E8 || a == 0x37E9 ? printer_status() : model3_rom(a);
    }
    if (setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      return interface_read(a);
    }
    return setup_.rom[a];
  }
  // The Expansion Interface's registers, &37E0 to &37EF.
  [[nodiscard]] std::uint8_t interface_read(std::uint16_t a) {
    if (a <= 0x37E3) {
      return irq_status();
    }
    if (a == 0x37E8 || a == 0x37E9) {
      return printer_status();
    }
    if (a >= 0x37EC) {
      if (!disk_) {
        return 0xFF;
      }
      disk_accessed();
      return disk_->read(now(), a - 0x37EC);
    }
    return setup_.rom[a];
  }
  [[nodiscard]] std::uint8_t interface_peek(std::uint16_t a) const {
    if (a <= 0x37E3) {
      return irq_latch_;
    }
    if (a == 0x37E8 || a == 0x37E9) {
      return printer_status();
    }
    if (a >= 0x37EC) {
      return disk_ ? disk_->peek(a - 0x37EC) : 0xFF;
    }
    return setup_.rom[a];
  }

  // The same without side effects (the debugger's and disassembler's view).
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const {
    if (setup_.model_4()) {
      return peek_model4(a);
    }
    if (setup_.aster()) {
      return peek_aster(a);
    }
    if (graphics_ram_at(a)) {
      return graphics_ram_[a];
    }
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      return offset < ram_.size() ? ram_[offset] : 0xFF;
    }
    if (a >= 0x3C00) {
      return video_read(a);
    }
    if (a >= 0x3800) {
      return keyboard_peek(a);
    }
    if (setup_.model_iii()) {
      return a == 0x37E8 || a == 0x37E9 ? printer_status() : model3_rom(a);
    }
    if (setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      return interface_peek(a);
    }
    return setup_.rom[a];
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (setup_.model_4()) {
      write_model4(a, v);
      return;
    }
    if (setup_.aster()) {
      write_aster(a, v);
      return;
    }
    if (setup_.lnw80() && a < 0x4000) {
      if (a >= 0x3C00 || graphics_ram_at(a)) {
        wait_lnw80(1);
      }
      if (graphics_ram_at(a)) {
        graphics_ram_[a] = v & kGraphicsBits;
        return;
      }
    }
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      if (offset < ram_.size()) {
        ram_[offset] = v;
      }
      return;
    }
    if (a >= 0x3C00) {
      video_ram_[a - 0x3C00] = v;
      return;
    }
    if (a >= 0x3800) {
      return;  // the keyboard is read only
    }
    if (!setup_.model_iii() && setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      interface_write(a, v);
    } else if (setup_.model_iii() && (a == 0x37E8 || a == 0x37E9)) {
      printer_write(v);
    }
  }

  void interface_write(std::uint16_t a, std::uint8_t v) {
    if (a <= 0x37E3) {
      if (disk_) {
        disk_->select_model1(now(), v);
      }
    } else if (a <= 0x37EB) {
      // (the LNW80's &37E4 is the cassette's relay latch, and the CT-80's switches to a second cassette)
      if (!(setup_.lnw80() || setup_.aster()) || a >= 0x37E8) {
        printer_write(v);
      }
    } else if (disk_) {
      disk_accessed();
      disk_->write(now(), a - 0x37EC, v);
    }
  }

  [[nodiscard]] std::uint8_t in(std::uint16_t port) {
    auto p = static_cast<std::uint8_t>(port);
    if (setup_.model_4()) {
      if (p >= 0x80 && p <= 0x83 && setup_.graphics_board) {
        return graphics_.read_port(p & 0x0F);
      }
      if (p < 0xE0) {
        return 0xFF;  // the hard disk is not fitted; the Model 4's own registers are write only
      }
      if (p < 0xE8) {
        p = static_cast<std::uint8_t>(p & 0xFC);  // (four addresses each)
      }
    }
    if (meritum_ && p != 0xFF) {
      return meritum_->read(p);
    }
    if (!setup_.model_iii()) {
      if (setup_.lnw80() && p == 0xFE) {
        return port_fe_;
      }
      if (setup_.aster()) {
        if (p == 0xFD) {
          return aster_video_.read();
        }
        if (p >= 0xD0 && p <= 0xD7 && !ram_disk_.empty()) {
          return ram_disk_read(p & 7);
        }
      }
      return p == 0xFF ? port_ff_read_model1() : setup_.genie() ? in_genie(p) : 0xFF;
    }
    switch (p) {
    case 0xE0:
      return irq_status_model3();
    case 0xE4:
      return nmi_status();
    case 0xE8:
      return 0x00;  // the UART's modem status: nothing wired
    case 0xEA:
      return 0x7F;  // the UART's status: transmitter empty, no character
    case 0xEB:
      return 0x00;
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x04);
      update_irq();
      return 0x00;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return disk_ ? disk_->read(now(), p - 0xF0) : 0xFF;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      rom_shifted_ = setup_.cp500() && !rom_shifted_;
      return 0xFF;
    case 0xF8:
    case 0xF9:
    case 0xFA:
    case 0xFB:
      return printer_status();
    default:
      return port_ff_read_model3();
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    const auto p = static_cast<std::uint8_t>(port);
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    if (setup_.model_4() && p < 0xE0) {
      out_model4(p, v);
      return;
    }
    if (!setup_.model_iii()) {
      if (p == 0xFF) {
        port_ff_write_model1(v);
      } else if (meritum_) {
        meritum_->write(p, v);
      } else if (setup_.genie()) {
        out_genie(p, v);
      } else if (setup_.lnw80() && p == 0xFE) {
        port_fe_ = v;
      } else if (setup_.aster()) {
        out_aster(p, v);
      }
      return;
    }
    switch (p) {
    case 0xE0:
      irq_mask_ = v;
      update_irq();
      break;
    case 0xE4:
      nmi_mask_ = v;
      cpu_.SetNonMaskableInterrupt(false);
      break;
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB:
      break;  // the UART: nothing wired
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      port_ec_write(v);
      break;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      if (disk_) {
        disk_->write(now(), p - 0xF0, v);
      }
      break;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      if (disk_) {
        disk_->select_model3(now(), v);
        wait_enabled_ = (v & 0x40) != 0;
        update_wait();
      }
      break;
    default:
      if (p == 0xFC || p == 0xFD || p == 0xFE || p == 0xFF) {
        port_ff_write_model3(v);
      } else if (p >= 0xF8 && p <= 0xFB) {
        printer_write(v);
      }
      break;
    }
  }

  void out_aster(std::uint8_t p, std::uint8_t v) {
    if (p == 0xFC) {
      aster_video_.select(v);
    } else if (p == 0xFD) {
      aster_video_.write(v);
    } else if (p == 0xFE) {
      set_aster_map(v);
    } else if (p >= 0xD0 && p <= 0xD7 && !ram_disk_.empty()) {
      ram_disk_write(p & 7, v);
    }
  }

  // The Video Genie's own ports: FD the printer, FE bit 4 the cassette (0 the built-in deck, 1 the socket for a
  // second), and on the HT-1080Z 1F the AY-3-8910's register number and 1E its data. F8 and F9, the RS-232 board's,
  // have nothing on them.
  [[nodiscard]] std::uint8_t in_genie(std::uint8_t p) const {
    if (p == 0xFD) {
      return printer_status();
    }
    if (p == 0x1E && setup_.hungarian()) {
      return static_cast<std::uint8_t>(ay_.read());
    }
    return 0xFF;
  }
  void out_genie(std::uint8_t p, std::uint8_t v) {
    if (p == 0xFD) {
      printer_write(v);
    } else if (p == 0xFE) {
      select_cassette((v & 0x10) != 0);
    } else if (p == 0x1F && setup_.hungarian()) {
      ay_.select_register(v & 0x0F);
    } else if (p == 0x1E && setup_.hungarian()) {
      ay_.update(synth_, static_cast<int>(std::clamp<std::int64_t>(frame_time(), 0, setup_.frame_cycles)));
      ay_.write(v);
    }
  }
  // The reset key is an NMI on the Genie and the LNW80: the ROM's own routine at &0066 starts BASIC again, or the disk.
  void reset_key() {
    if (disk_) {
      disk_->reset(now());
    }
    port_fe_ = 0;
    cpu_.SetNonMaskableInterrupt(false);
    cpu_.SetNonMaskableInterrupt(true);
  }

  void out_model4(std::uint8_t p, std::uint8_t v) {
    if ((p >= 0x80 && p <= 0x83) || (p >= 0x8C && p <= 0x8F)) {
      if (setup_.graphics_board) {
        graphics_.write_port(p & 0x0F, v);
      }
    } else if (p >= 0x84 && p <= 0x87) {
      options_ = v;
    } else if (p >= 0x88 && p <= 0x8B) {
      // The 68045 CRTC is mask programmed for the two screens; its start address (R12 and R13) can be written.
      if ((p & 1) == 0) {
        crtc_register_ = v & 0x1F;
      } else if (crtc_register_ == 12) {
        crtc_start_ = static_cast<std::uint16_t>((crtc_start_ & 0x00FF) | ((v & 0x3F) << 8));
      } else if (crtc_register_ == 13) {
        crtc_start_ = static_cast<std::uint16_t>((crtc_start_ & 0xFF00) | v);
      }
    } else if (p >= 0x90 && p <= 0x93) {
      sound_bit_ = (v & 1) != 0;
      update_sound_bit();
    } else if (p >= 0x9C && p <= 0x9F && setup_.model_4p()) {
      boot_rom_on_ = (v & 1) != 0;
    }
  }
  // The sound board's transducer, driven by a bit of its own.
  void update_sound_bit() {
    const int level = sound_bit_ ? volume_ : 0;
    if (level != sound_level_) {
      const auto t = static_cast<std::uint32_t>(std::max<std::int64_t>(frame_time(), 0));
      synth_.add_delta(t, level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  // ---- timers, interrupts and the cassette ----

  // The time in the frame: the CPU's cycles, which on the Model 4 last one tick of the fast clock or two.
  [[nodiscard]] std::int64_t frame_time() const { return clock_base_ + cpu_.TotalExecutedCycles * ticks_per_cycle_; }
  void set_frame_time(std::int64_t ticks) {
    if (setup_.variable_clock()) {
      clock_base_ += ticks - frame_time();
    } else {
      cpu_.TotalExecutedCycles = static_cast<decltype(cpu_.TotalExecutedCycles)>(ticks);
    }
  }
  void set_fast_clock(bool fast) {
    const auto at = frame_time();
    ticks_per_cycle_ = fast ? 1 : 2;
    set_frame_time(at);
  }
  [[nodiscard]] std::int64_t now() const { return frame_base_ + frame_time(); }

  void update_irq() {
    if (setup_.model_iii()) {
      cpu_.FlagI = irq_line_ && (irq_mask_ & irq_latch_) != 0;
    } else {
      cpu_.FlagI = irq_latch_ != 0;
    }
  }
  void raise_irq(std::uint8_t bit) {
    irq_latch_ = static_cast<std::uint8_t>(irq_latch_ | bit);
    irq_line_ = true;
    update_irq();
  }
  void fire_rtc() {
    rtc_next_ += rtc_interval_;
    if (setup_.model_4() && ticks_per_cycle_ == 2) {
      rtc_half_ = !rtc_half_;
      if (rtc_half_) {
        return;  // at 2 MHz every other frame, 30 Hz
      }
    }
    if (setup_.model_iii()) {
      raise_irq(0x04);
    } else {
      raise_irq(0x80);
    }
  }
  std::uint8_t irq_status() {
    const auto v = irq_latch_;
    irq_latch_ = 0;
    update_irq();
    return v;
  }
  std::uint8_t irq_status_model3() {
    const auto v = static_cast<std::uint8_t>(~(irq_mask_ & irq_latch_));
    irq_line_ = false;
    update_irq();
    return v;
  }
  std::uint8_t nmi_status() {
    const auto v = static_cast<std::uint8_t>(~(nmi_mask_ & nmi_data_));
    nmi_data_ = 0;
    cpu_.SetNonMaskableInterrupt(false);
    return v;
  }
  // The Model III's &F4 bit 6 holds the CPU (/WAIT) until the controller wants it: the boot ROM
  // writes it after every byte, so it reads one byte a 32 us MFM period (MAME's trs80m3 driver).
  void update_wait() {
    const bool hold = wait_enabled_ && !disk_drq_ && !disk_intrq_;
    cpu_.FlagW = hold;
    wait_on_ = hold;
    wait_until_ = now() + kModel4WaitTicks;
  }
  void release_wait() {
    if (wait_on_) {
      cpu_.FlagW = false;
      wait_on_ = false;
    }
  }
  void disk_data_request(bool on) {
    disk_drq_ = on;
    if (on) {
      release_wait();
    }
  }
  void disk_interrupt(bool on) {
    disk_intrq_ = on;
    if (on) {
      release_wait();
    }
    if (setup_.model_iii()) {
      if (on && (nmi_mask_ & 0x80) != 0) {
        nmi_data_ = static_cast<std::uint8_t>(nmi_data_ | 0x80);
        cpu_.SetNonMaskableInterrupt(true);
      }
      return;
    }
    if (on) {
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ | 0x40);
    } else {
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x40);
    }
    update_irq();
  }

  void service_tape(std::int64_t t) {
    while (tape_next_ != kNever && tape_next_ <= t) {
      const auto at = tape_next_;
      const bool level = deck().ear_bit(at);
      tape_edge(level);
      if (!deck().playing()) {
        tape_next_ = kNever;
        return;
      }
      const auto next = deck().cycles_to_next_edge(at);
      tape_next_ = next < 0 ? kNever : at + std::max<std::int64_t>(1, next);
    }
  }
  void schedule_tape() {
    if (!deck().playing()) {
      tape_next_ = kNever;
      return;
    }
    const auto next = deck().cycles_to_next_edge(now());
    tape_next_ = next < 0 ? kNever : now() + std::max<std::int64_t>(1, next);
  }
  static constexpr std::int64_t kLongestPulse = 3'500'000 / 2000; // half a millisecond of the tape's T-states
  void tape_edge(bool level) {
    if (level == tape_level_) {
      return;
    }
    if (!level) {
      // A falling edge: the Model I's input latch (bit 7 of port &FF) sets; the Model III's fast
      // cassette raises its falling-edge interrupt and clears its data bit. The input detector holds the
      // SR latch's set input active for the audio pulse (Technical Reference Handbook, Figure 12), so the
      // ROM's short OUTSIG* reset cannot clear it until that pulse has ended. A CASSOUT pulse is the two
      // equal phases of 01D9's high and low run, and the recorded signal keeps the high one. The pulse is
      // measured in tape T-states, so accelerated loading sees the same hold.
      tape_latch_ = true;
      const auto at = deck().elapsed_tstates();
      auto width = tape_pulse_start_ > 0 && at > tape_pulse_start_ ? at - tape_pulse_start_ : 0;
      if (width > kLongestPulse) { // a recording upside down: the time since the last pulse, and this one is to come
        width = kLongestPulse / 4;
      }
      tape_latch_until_ = at + 2 * width;
      if (setup_.model_iii()) {
        cass_data_ = 0;
        raise_irq(0x02);
      }
    } else {
      tape_pulse_start_ = deck().elapsed_tstates();
      if (setup_.model_iii()) {
        cass_data_ = 0x01;
        raise_irq(0x01);
      }
    }
    tape_level_ = level;
  }
  void tape_motor(bool on) {
    if (on == motor_) {
      return;
    }
    motor_ = on;
    if (auto_tape_ && deck().loaded()) {
      if (on && !deck().playing() && !deck().recording()) {
        deck().play();
      } else if (!on && deck().playing()) {
        deck().stop(false);
      }
    }
    schedule_tape();
  }

  // ---- the cassette port ----

  std::uint8_t port_ff_read_model1() {
    service_tape(now());
    std::uint8_t v = 0x3F;
    if ((port_ff_ & 0x08) == 0) {
      v = static_cast<std::uint8_t>(v | 0x40);
    }
    if (tape_latch_) {
      v = static_cast<std::uint8_t>(v | 0x80);
    }
    return v;
  }
  void port_ff_write_model1(std::uint8_t v) {
    port_ff_ = v;
    // While the detector's pulse is still on the input its set holds the latch (see tape_edge).
    if (!deck().playing() || deck().elapsed_tstates() >= tape_latch_until_) {
      tape_latch_ = false;
    }
    tape_motor((v & 0x04) != 0);
    if (!setup_.genie()) {
      wide_ = (v & 0x08) != 0;  // (a Genie's 32 columns are its Video Cut switch's)
    }
    if (!motor_) {
      set_speaker(static_cast<int>(v & 0x03));
    }
    if (deck().recording()) {
      deck().record_level((v & 0x03) == 0x01, now());
    }
  }
  std::uint8_t port_ff_read_model3() {
    service_tape(now());
    irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x03);
    update_irq();
    return static_cast<std::uint8_t>(port_ec_ | (cass_data_ & 0x81));
  }
  void port_ff_write_model3(std::uint8_t v) {
    port_ff_ = v;
    cass_data_ = static_cast<std::uint8_t>(cass_data_ & ~0x80);
    if (!motor_) {
      set_speaker(static_cast<int>(v & 0x03));
    }
    if (deck().recording()) {
      deck().record_level((v & 0x03) == 0x01, now());
    }
  }
  void port_ec_write(std::uint8_t v) {
    port_ec_ = static_cast<std::uint8_t>(v & 0x7E);
    if (setup_.model_4()) {
      set_fast_clock((v & 0x40) != 0);
    }
    wide_ = (v & 0x04) != 0;
    tape_motor((v & 0x02) != 0);
    if (!motor_) {
      set_speaker(static_cast<int>(port_ff_ & 0x03));
    }
  }
  void set_speaker(int value) {
    const int level = value == 1 ? volume_ : value == 2 ? -volume_ : 0;
    if (level != speaker_level_) {
      const auto t = static_cast<std::uint32_t>(std::max<std::int64_t>(frame_time(), 0));
      synth_.add_delta(t, level - speaker_level_, level - speaker_level_);
      speaker_level_ = level;
    }
  }

  // ---- the Meritum's boards ----

  void fit_meritum_boards() {
    trs80::Meritum::Events events;
    events.non_maskable = [this](bool on) { cpu_.SetNonMaskableInterrupt(on); };
    events.interrupt = [this](bool on) {
      irq_latch_ = static_cast<std::uint8_t>(on ? 1 : 0);
      update_irq();
    };
    events.print = [this](std::uint8_t v) { printer_write(v); };
    meritum_ = std::make_unique<trs80::Meritum>(setup_.meritum_dots, std::move(events));
    meritum_->set_printer(printer_fitted_);
    if (setup_.drive_count > 0) {
      // (its drives are held where the other machines' are)
      meritum_->connect(std::make_unique<trs80::MeritumDiskUnit>(setup_.cpu_hz, [this](int unit) {
        return disk_ && unit < disk_->drive_count() ? &disk_->drive(unit) : nullptr;
      }));
    }
  }

  // ---- the printer ----

  // Bit 7 busy, 6 out of paper, 5 selected, 4 no fault: every Level II ROM prints when it finds &3x (&05D1).
  std::uint8_t printer_status() const { return printer_fitted_ ? 0x3F : 0xFF; }
  void printer_write(std::uint8_t v) {
    printer_data_ = v;
    if (printer_fitted_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(v);
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- loader acceleration ----
  //
  // The ROM's polling loops are recognised by their bytes (the Level I, Level II and Model III ROMs
  // all have them; another ROM's copy is found where it is):
  //   slow: IN A,(&FF) : RLA : JR NC,back                                  (27 T-states a pass)
  //   M3:   IN A,(&FF) : RLA : JR C,on : CALL BREAK-check : JR Z,back      (81 T-states a pass)
  // The passes before the next edge are made at once: R steps as it would, the tape moves on, and the
  // loop meets the edge itself, so every bit is still read from the signal with its own timing.
  static constexpr int kSlowPass = 27, kFastPass = 81, kSlowMargin = 2, kFastMargin = 1;

  void find_tape_loops() {
    const auto& b = setup_.rom;
    for (std::size_t i = 0; i + 4 < b.size(); ++i) {
      if (b[i] == 0xDB && b[i + 1] == 0xFF && b[i + 2] == 0x17 && b[i + 3] == 0x30 && b[i + 4] == 0xFB) {
        slow_loop_ = static_cast<int>(i);
      }
      if (b[i] == 0xDB && b[i + 1] == 0xFF && b[i + 2] == 0x17 && b[i + 3] == 0x38 && b[i + 4] == 0x08) {
        fast_loop_ = static_cast<int>(i);
      }
    }
    // The read routine's two fixed delays (LD B,n : DJNZ here): they time the sample after the
    // signal edge, so the tape is moved through them and the loop's passes accounted for.
    for (const int centre : {slow_loop_, fast_loop_}) {
      if (centre < 0) {
        continue;
      }
      for (int i = std::max(0, centre - 0x20); i + 1 < std::min<int>(static_cast<int>(b.size()), centre + 0x40); ++i) {
        if (b[static_cast<std::size_t>(i)] == 0x10 && b[static_cast<std::size_t>(i) + 1] == 0xFE) {
          delay_loops_.push_back(i);
        }
      }
    }
  }
  // The tape moved on `cycles` at once, each edge in that time taken as it would be.
  void warp_tape(std::int64_t cycles) {
    const auto t = now();
    while (cycles > 0) {
      const auto to_edge = deck().cycles_to_next_edge(t);
      if (to_edge < 0) {
        deck().advance(t, cycles);
        return;
      }
      if (to_edge > cycles) {
        deck().advance(t, cycles);
        return;
      }
      deck().advance(t, to_edge);
      const bool level = deck().ear_bit(t);
      tape_edge(level);
      cycles -= to_edge;
    }
  }
  void accelerate_delay(std::uint16_t a) {
    if (!accelerate_ || !deck().playing()) {
      return;
    }
    if (std::find(delay_loops_.begin(), delay_loops_.end(), static_cast<int>(a)) == delay_loops_.end()) {
      return;
    }
    int b = cpu_.Regs[Cpu::B];
    if (b == 0) {
      b = 256;
    }
    if (b <= 1) {
      return;
    }
    const int passes = b - 1;
    warp_tape(passes * loop_ticks(13, 2));
    step_r(passes);
    cpu_.Regs[Cpu::B] = 1;
    schedule_tape();
  }
  void step_r(int m1s) {
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + m1s) & 0x7F));
  }
  void accelerate(std::uint16_t a) {
    if (!accelerate_ || !deck().playing()) {
      return;
    }
    service_tape(now());
    const auto t = now();
    const auto to_edge = deck().cycles_to_next_edge(t);
    if (to_edge < 0) {
      return;
    }
    if (a == slow_loop_) {
      if (tape_latch_) {
        return;  // the loop's next read sees the edge and leaves
      }
      const auto pass = loop_ticks(kSlowPass, 5);
      auto passes = to_edge / pass - kSlowMargin;
      passes = std::min<std::int64_t>(passes, 200'000);
      if (passes <= 0) {
        return;
      }
      step_r(static_cast<int>(passes) * 3);
      deck().advance(t, passes * pass);
      ++accelerated_;
    } else if (a == fast_loop_ && setup_.model_iii()) {
      if ((cass_data_ & 0x80) != 0) {
        return;
      }
      const int pass = kFastPass * ticks_per_cycle_;
      auto passes = to_edge / pass - kFastMargin;
      passes = std::min<std::int64_t>(passes, 200'000);
      if (passes <= 0) {
        return;
      }
      step_r(static_cast<int>(passes) * 7);
      deck().advance(t, passes * pass);
      ++accelerated_;
    } else {
      return;
    }
    schedule_tape();
  }
  void on_exec_fetch(std::uint16_t a) {
    if (setup_.aster()) {
      aster_opcode(a);
      if (a >= 0x3000 || aster_place(a).region != Region::Rom || aster_place(a).offset != a) {
        return;
      }
    }
    if (!accelerate_ || (options_ & kOptionMap) != 0 || graphics_ram_at(a)) {
      return;  // (in the Model 4's other maps, or under the LNW80's graphics RAM, the ROM is not there)
    }
    if (a == slow_loop_ || (setup_.model_iii() && a == fast_loop_)) {
      accelerate(a);
    } else {
      accelerate_delay(a);
    }
  }

  // ---- the keyboard ----

  struct Contact {
    std::size_t index = 0;
    std::uint8_t row = 0, bit = 0, row2 = 0xFF, bit2 = 0;
  };
  void read_controls(const InputFrame& input) {
    matrix_.fill(0);
    for (const auto& c : contacts_) {
      if (input.pressed(c.index)) {
        matrix_[c.row] = static_cast<std::uint8_t>(matrix_[c.row] | (1u << c.bit));
        if (c.row2 != 0xFF) {
          matrix_[c.row2] = static_cast<std::uint8_t>(matrix_[c.row2] | (1u << c.bit2));
        }
      }
    }
    if (alpha_lock_) {
      // the CT-80's keyboard presses SHIFT itself with a letter
      const bool letter =
          (matrix_[0] & 0xFE) != 0 || matrix_[1] != 0 || matrix_[2] != 0 || (matrix_[3] & 0x07) != 0;
      if (letter) {
        matrix_[7] = static_cast<std::uint8_t>(matrix_[7] | 0x01);
      }
    }
  }
  std::uint8_t keyboard_read(std::uint8_t address) {
    polled_ = true;
    std::uint8_t v = 0;
    for (std::size_t row = 0; row < 8; ++row) {
      if ((address & (1u << row)) != 0) {
        v = static_cast<std::uint8_t>(v | matrix_[row]);
      }
    }
    return v;
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    video_ram_.fill(0);
    graphics_.power_on();
    std::fill(graphics_ram_.begin(), graphics_ram_.end(), std::uint8_t{0});
    std::fill(ram_disk_.begin(), ram_disk_.end(), std::uint8_t{0});
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }
  void reset_machine() {
    cpu_.ResetLine();
    irq_latch_ = 0;
    irq_mask_ = 0;
    irq_line_ = false;
    nmi_mask_ = 0;
    nmi_data_ = 0;
    port_ec_ = 0;
    port_ff_ = 0;
    tape_latch_ = false;
    tape_pulse_start_ = 0;
    tape_latch_until_ = 0;
    cass_data_ = 0;
    tape_level_ = false;
    motor_ = false;
    wait_enabled_ = wait_on_ = disk_drq_ = disk_intrq_ = false;
    cpu_.FlagW = false;
    speaker_level_ = 0;
    wide_ = false;
    options_ = 0;
    crtc_register_ = 0;
    crtc_start_ = 0;
    boot_rom_on_ = true;
    sound_bit_ = false;
    sound_level_ = 0;
    rtc_half_ = false;
    graphics_.reset();
    second_selected_ = false;
    ay_.reset();
    if (setup_.model_4()) {
      set_fast_clock(false);
    }
    port_fe_ = 0;
    auto_low_ = false;
    if (setup_.lnw80()) {
      update_lnw80_clock();
    }
    if (setup_.aster()) {
      // the processor starts in the boot ROM, at the Model I's speed
      set_fast_clock(false);
      port_fe_ = kAsterBootLow;
      ram_disk_address_ = 0;
      aster_video_.reset();
    }
    rom_shifted_ = false;
    // (a Model I's timer is in its Expansion Interface, and a Meritum's interrupts come from its counters)
    rtc_next_ = setup_.model_iii() || setup_.expansion ? now() + rtc_interval_ : kNever;
    if (disk_) {
      disk_->reset(now());
    }
    if (meritum_) {
      meritum_->reset();
    }
    deck_.stop(false);
    deck2_.stop(false);
    tape_next_ = kNever;
    update_irq();
  }

  // ---- media: the tape deck ----

  // (before the deck, whose clock is the machine's)
  Setup setup_;
  struct TapeLink final : devices::TapeHost {
    Trs80* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, setup_.cpu_hz_exact / 3'500'000.0};
  devices::TapeDeck deck2_{tape_link_, setup_.cpu_hz_exact / 3'500'000.0};  // the Video Genie's second cassette
  bool second_selected_ = false;
  // The deck the cassette port is switched to: its motor line, its signal and its recording.
  [[nodiscard]] devices::TapeDeck& deck() { return second_selected_ ? deck2_ : deck_; }

  void select_cassette(bool second) {
    if (second == second_selected_ || !setup_.second_cassette()) {
      return;
    }
    service_tape(now());
    if (auto_tape_ && deck().playing()) {
      deck().stop(false);
    }
    second_selected_ = second;
    if (auto_tape_ && motor_ && deck().loaded()) {
      deck().play();
    }
    tape_level_ = deck().ear_bit(now());
    tape_pulse_start_ = 0;
    tape_latch_until_ = 0;
    schedule_tape();
  }

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop(false);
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
    case 6:
      deck2_.play();
      break;
    case 7:
      deck2_.stop(false);
      break;
    case 8:
      deck2_.rewind();
      break;
    case 9:
      deck2_.record();
      break;
    default:
      break;
    }
    schedule_tape();
  }
  // The ROM's timing loops are the Model I's, so a Meritum set to 2.5 MHz reads and writes faster tapes.
  [[nodiscard]] double cassette_speed() const {
    return setup_.meritum() && setup_.meritum_dots == 4 ? setup_.cpu_hz_exact / kModelICpuHzExact : 1.0;
  }
  void load_tape(std::size_t d) {
    in_deck_[d] = tapes_[d].current();
    const auto* e = tapes_[d].current_entry();
    auto& into = d == 0 ? deck_ : deck2_;
    into.eject();
    if (e != nullptr) {
      into.load(e->value);
    }
    if (&into != &deck()) {
      return;
    }
    if (motor_ && auto_tape_ && into.loaded()) {
      into.play();
    }
    tape_level_ = into.ear_bit(now());
    schedule_tape();
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_ && slot >= disk_slot_ && slot < media_slots_.size();
  }
  [[nodiscard]] bool cassette_slot(std::size_t slot) const {
    return slot != kNoSlot && (slot == tape_slot_ || slot == tape2_slot_);
  }
  [[nodiscard]] std::size_t cassette_of(std::size_t slot) const { return slot == tape2_slot_ ? 1 : 0; }
  void load_drive(int d) {
    in_drive_[static_cast<std::size_t>(d)] = disks_[static_cast<std::size_t>(d)].current();
    const auto* e = disks_[static_cast<std::size_t>(d)].current_entry();
    disk_->drive(d).disk = e != nullptr ? e->value : nullptr;
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = devices::load_trs80_disk(image, name, !setup_.model_iii());
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - disk_slot_;
      const auto index =
          disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == program_slot_) {
      if (!devices::read_trs80_cmd(image)) {
        throw std::runtime_error(name + " is not a TRS-80 /CMD program");
      }
      const auto index = programs_.add(std::move(name), hash, std::move(image));
      if (!programs_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (!cassette_slot(slot)) {
      throw std::out_of_range("no such slot on this TRS-80");
    }
    std::vector<devices::TapeBlock> blocks;
    bool fast = false;
    try {
      const bool cas =
          name.size() >= 4 && (name.ends_with(".cas") || name.ends_with(".CAS")) && trs80::is_trs80_cas(image, fast);
      blocks = cas ? trs80::read_trs80_cas(image, cassette_speed()) : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    auto& tapes = tapes_[cassette_of(slot)];
    const auto index = tapes.add(std::move(name), hash, std::move(blocks));
    if (!tapes.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      disk_->catch_up(now());
      const auto d = slot - disk_slot_;
      disks_[d].set_current(index);
      load_drive(static_cast<int>(d));
      return;
    }
    if (slot == program_slot_) {
      programs_.set_current(index);
      load_program();
      return;
    }
    if (cassette_slot(slot)) {
      const auto d = cassette_of(slot);
      tapes_[d].set_current(index);
      load_tape(d);
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - disk_slot_];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - disk_slot_] = q.current();
      return;
    }
    if (slot == program_slot_) {
      if (programs_.current() == index) {
        select(slot, std::nullopt);
      }
      programs_.remove(index);
      return;
    }
    if (cassette_slot(slot)) {
      const auto d = cassette_of(slot);
      if (tapes_[d].current() == index) {
        select(slot, std::nullopt);
      }
      tapes_[d].remove(index);
      in_deck_[d] = tapes_[d].current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].names();
    }
    if (slot == program_slot_) {
      return programs_.names();
    }
    return cassette_slot(slot) ? tapes_[cassette_of(slot)].names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].current();
    }
    if (slot == program_slot_) {
      return programs_.current();
    }
    return cassette_slot(slot) ? tapes_[cassette_of(slot)].current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (!cassette_slot(slot)) {
      return false;
    }
    auto& moved = cassette_of(slot) == 0 ? deck_ : deck2_;
    if (position >= moved.blocks().size()) {
      return false;
    }
    moved.set_current_block(static_cast<int>(position));
    if (&moved == &deck()) {
      tape_level_ = moved.ear_bit(now());
      schedule_tape();
    }
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    if (!cassette_slot(slot)) {
      return std::nullopt;
    }
    const auto& in_slot = cassette_of(slot) == 0 ? deck_ : deck2_;
    return in_slot.loaded() ? std::optional<std::size_t>(static_cast<std::size_t>(in_slot.current_block()))
                            : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry() : nullptr;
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
      const auto& q = disks_[slot - disk_slot_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      if (auto captured = devices::written_capture(*q.entries()[index].value, q.entries()[index].name)) {
        return captured;
      }
      auto out = devices::trs80_disk_from_flux(*q.entries()[index].value, q.entries()[index].name);
      if (out.image.empty()) {
        return std::nullopt;
      }
      return Written{std::move(out.image), std::move(out.extension)};
    }
    if (!cassette_slot(slot)) {
      return std::nullopt;
    }
    const auto d = cassette_of(slot);
    const auto& recorded = d == 0 ? deck_ : deck2_;
    if (tapes_[d].current() != index || !recorded.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(recorded.blocks()), "csw"};
  }

  // ---- the /CMD quickload ----

  bool apply_cmd(std::span<const std::uint8_t> data) {
    const auto program = devices::read_trs80_cmd(data);
    if (!program) {
      return false;
    }
    for (const auto& block : program->blocks) {
      const int address = block.address;
      if (setup_.model_4()) {
        // through the map the machine has: TRSDOS 6 programs load from &3000, where it has RAM
        if ((options_ & kOptionMap) == 0 && address < 0x4000) {
          return false;
        }
        for (std::size_t i = 0; i < block.data.size(); ++i) {
          const auto place = model4_place(static_cast<std::uint16_t>(block.address + i));
          if (place.region == Region::Ram) {
            ram_[place.offset] = block.data[i];
          } else if (place.region == Region::Video) {
            video_ram_[place.offset] = block.data[i];
          }
        }
        continue;
      }
      if (setup_.aster()) {
        if (address < 0x3C00 || static_cast<std::size_t>(address) + block.data.size() > 0x10000) {
          return false;
        }
        for (std::size_t i = 0; i < block.data.size(); ++i) {
          const auto place = aster_place(static_cast<std::uint16_t>(block.address + i));
          if (place.region == Region::Video) {
            video_ram_[place.offset] = block.data[i];
          } else {
            ram_[static_cast<std::size_t>(address) + i] = block.data[i];
          }
        }
        continue;
      }
      if (address < 0x4000 || static_cast<std::size_t>(address - 0x4000) + block.data.size() > ram_.size()) {
        return false;
      }
      std::ranges::copy(block.data, ram_.begin() + (address - 0x4000));
    }
    if (program->start) {
      start_program(*program->start);
    }
    return true;
  }
  // A program is put in between two frames, where the processor may be part way through an instruction, which would
  // go on to move the program counter. It is abandoned; the interrupt state is kept.
  void start_program(std::uint16_t address) {
    const bool iff1 = cpu_.IFF1();
    const bool iff2 = cpu_.IFF2();
    const int interrupt_mode = cpu_.InterruptMode();
    const auto interrupt_page = cpu_.Regs[Cpu::I];
    const auto refresh = cpu_.Regs[Cpu::R];
    cpu_.ResetLine();
    cpu_.SetIFF1(iff1);
    cpu_.SetIFF2(iff2);
    cpu_.SetInterruptMode(interrupt_mode);
    cpu_.Regs[Cpu::I] = interrupt_page;
    cpu_.Regs[Cpu::R] = refresh;
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, address);
    update_irq();
  }
  void load_program() {
    if (const auto* e = programs_.current_entry()) {
      if (!apply_cmd(e->value)) {
        throw std::runtime_error(e->name + " is not a /CMD this machine can load");
      }
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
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
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight, DriveActivity, DiskInfo ----

  [[nodiscard]] bool disk_busy() const { return (disk_ && disk_->busy()) || (meritum_ && meritum_->disk_busy()); }
  [[nodiscard]] bool light_on() const override { return deck_.playing() || deck2_.playing() || disk_busy(); }
  [[nodiscard]] std::string light_label() const override { return disk_busy() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!disk_) {
      return out;
    }
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 12;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_ ? disk_->drive_count() : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (!disk_) {
      return {};
    }
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!disk_) {
      return std::nullopt;
    }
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
    if (setup_.genie()) {
      return trs80::genie_keyboard_rows(setup_.machine == Machine::VideoGenie ? trs80::GenieKeyboard::VideoGenie
                                        : setup_.machine == Machine::GenieII  ? trs80::GenieKeyboard::GenieII
                                                                              : trs80::GenieKeyboard::GenieI);
    }
    if (setup_.lnw80()) {
      return trs80::lnw80_keyboard_rows();
    }
    if (setup_.aster()) {
      return trs80::aster_keyboard_rows();
    }
    if (setup_.meritum()) {
      return trs80::meritum_keyboard_rows();
    }
    return setup_.model_4() ? trs80::model4_keyboard_rows() : trs80::keyboard_rows(setup_.model_iii());
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"trs80"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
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
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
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
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek_fn());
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
        trace_sink_({devices::z80_trace_disassembly(pc, peek_fn()), devices::z80_trace_registers(cpu_)});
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek_fn() const {
    return [this](std::uint16_t a) { return peek(a); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Trs80* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto address = static_cast<std::uint16_t>(a);
      if (m->setup_.model_4()) {
        const auto place = m->model4_place(address);
        if (place.region == Region::Ram) {
          m->ram_[place.offset] = v;
        } else if (place.region == Region::Video) {
          m->video_ram_[place.offset] = v;
        }
        return;
      }
      if (m->setup_.aster()) {
        const auto place = m->aster_place(address);
        if (place.region == Region::Ram) {
          m->ram_[address] = v;
        } else if (place.region == Region::Video) {
          m->video_ram_[place.offset] = v;
        }
        return;
      }
      if (m->graphics_ram_at(address)) {
        m->graphics_ram_[address] = v & kGraphicsBits;
        return;
      }
      if (address >= 0x4000) {
        const auto offset = static_cast<std::size_t>(address - 0x4000);
        if (offset < m->ram_.size()) {
          m->ram_[offset] = v;
        }
      } else if (address >= 0x3C00 && address < 0x4000) {
        m->video_ram_[address - 0x3C00] = v;
      }
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      video_domain_.rebind(fitted_video_ram());
      rom_domain_.rebind(setup_.rom);
      chargen_domain_.rebind(setup_.chargen);
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &video_domain_, &rom_domain_, &chargen_domain_};
      if (setup_.graphics_board) {
        graphics_domain_.rebind(graphics_.memory());
        domain_ptrs_.push_back(&graphics_domain_);
      }
      if (setup_.lnw80()) {
        graphics_domain_.rebind(graphics_ram_);
        domain_ptrs_.push_back(&graphics_domain_);
      }
      if (!ram_disk_.empty()) {
        ram_disk_domain_.rebind(ram_disk_);
        domain_ptrs_.push_back(&ram_disk_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- state ----

  void sync_state(StateArchive& ar) override {
    ar.section("trs80", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("rtc_next", rtc_next_);
        ar.sync("irq_latch", irq_latch_);
        ar.sync("irq_mask", irq_mask_);
        ar.sync("irq_line", irq_line_);
        ar.sync("nmi_mask", nmi_mask_);
        ar.sync("nmi_data", nmi_data_);
        ar.sync("port_ff", port_ff_);
        ar.sync("port_ec", port_ec_);
        ar.sync("tape_latch", tape_latch_);
        if (ar.section_version() >= 2) {
          ar.sync("tape_pulse_start", tape_pulse_start_);
          ar.sync("tape_latch_until", tape_latch_until_);
        }
        ar.sync("tape_level", tape_level_);
        ar.sync("cass_data", cass_data_);
        ar.sync("tape_next", tape_next_);
        ar.sync("motor", motor_);
        ar.sync("wait_enabled", wait_enabled_);
        ar.sync("disk_drq", disk_drq_);
        ar.sync("disk_intrq", disk_intrq_);
        ar.sync("wide", wide_);
        ar.sync("speaker_level", speaker_level_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_).first(kFirstDeckButtons));
        ar.sync_array("video_ram", fitted_video_ram());
        ar.sync_array("ram", std::span(ram_));
      });
      if (setup_.model_4()) {
        ar.section("model4", 1, [&] {
          ar.sync("clock_base", clock_base_);
          ar.sync("ticks_per_cycle", ticks_per_cycle_);
          ar.sync("options", options_);
          ar.sync("crtc_register", crtc_register_);
          ar.sync("crtc_start", crtc_start_);
          ar.sync("boot_rom_on", boot_rom_on_);
          ar.sync("sound_bit", sound_bit_);
          ar.sync("sound_level", sound_level_);
          ar.sync("rtc_half", rtc_half_);
          ar.sync("wait_on", wait_on_);
          ar.sync("wait_until", wait_until_);
        });
        if (setup_.graphics_board) {
          graphics_.sync_state(ar);
        }
      }
      if (setup_.lnw80()) {
        ar.section("lnw80", 1, [&] {
          ar.sync("clock_base", clock_base_);
          ar.sync("ticks_per_cycle", ticks_per_cycle_);
          ar.sync("high_speed", high_speed_);
          ar.sync("speed_held", speed_held_);
          ar.sync("auto_low", auto_low_);
          ar.sync("auto_low_until", auto_low_until_);
          ar.sync("port_fe", port_fe_);
          ar.sync_array("graphics_ram", std::span(graphics_ram_));
        });
      }
      if (setup_.aster()) {
        ar.section("ct80", 1, [&] {
          ar.sync("clock_base", clock_base_);
          ar.sync("ticks_per_cycle", ticks_per_cycle_);
          ar.sync("port_fe", port_fe_);
          ar.sync("alpha_lock", alpha_lock_);
          ar.sync("alpha_lock_held", alpha_lock_held_);
          aster_video_.sync_state(ar);
          if (!ram_disk_.empty()) {
            ar.sync("ram_disk_address", ram_disk_address_);
            ar.sync_array("ram_disk", std::span(ram_disk_));
          }
        });
      }
      if (setup_.genie()) {
        ar.section("genie", 1, [&] {
          ar.sync("video_cut", video_cut_);
          ar.sync("video_cut_held", video_cut_held_);
          ar.sync("page", page_);
          if (setup_.second_cassette()) {
            ar.sync("second_selected", second_selected_);
            ar.sync_array("tape2_held", std::span(tape_held_).subspan(kFirstDeckButtons));
            tapes_[1].sync_state(ar, "trs80/tape2");
            if (ar.is_reading() && tapes_[1].current() != in_deck_[1]) {
              load_tape(1);
            }
            ar.section("deck2", 1, [&] { deck2_.sync_state(ar); });
          }
          if (setup_.hungarian()) {
            ar.section("ay", 1, [&] { ay_.sync_state(ar); });
          }
        });
      }
      if (setup_.cp500()) {
        ar.section("cp500", 1, [&] { ar.sync("rom_shifted", rom_shifted_); });
      }
      if (meritum_) {
        meritum_->sync_state(ar);
      }
      ar.section("cpu", 1, [&] { cpu_.sync_state(ar); });
      ar.section("tape", 1, [&] {
        tapes_[0].sync_state(ar, "trs80/tape");
        if (ar.is_reading() && tapes_[0].current() != in_deck_[0]) {
          load_tape(0);
        }
        deck_.sync_state(ar);
      });
      ar.section("programs", 1, [&] {
        // (the state's memory and registers already hold the program as far as it had run)
        programs_.sync_state(ar, "trs80/program");
      });
      if (disk_) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "trs80/disk" + std::to_string(d));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(static_cast<int>(d));
            }
            for (auto& e : disks_[d].entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      synth_.sync_state(ar);
    });
    if (ar.is_reading()) {
      schedule_tape();
      update_irq();
    }
  }

  // ---- the machine ----

  Cpu cpu_;
  Video video_;
  trs80::Lnw80Video lnw80_video_;
  trs80::AsterVideo aster_video_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x800> video_ram_{};  // 2K on the Model 4, 1K on the others
  [[nodiscard]] std::span<std::uint8_t> fitted_video_ram() {
    return std::span(video_ram_).first(setup_.model_4() || setup_.aster() ? 0x800 : 0x400);
  }
  std::array<std::uint8_t, 8> matrix_{};
  std::vector<Contact> contacts_;
  ControllerDefinition controller_def_;
  std::vector<std::size_t> tape_buttons_;
  static constexpr std::size_t kFirstDeckButtons = 6;
  std::array<bool, 10> tape_held_{};  // the first deck's buttons, then the second's
  std::size_t btn_reset_ = 0, btn_power_ = 0, btn_page_ = 0, btn_video_cut_ = 0, btn_speed_ = 0,
              btn_alpha_lock_ = 0, btn_nmi_ = 0;

  bool rom_shifted_ = false;  // the CP-500's flip-flop, which every read of its disk's select port turns over
  std::unique_ptr<trs80::Meritum> meritum_;

  // the Aster CT-80
  std::vector<std::uint8_t> ram_disk_;  // empty when the board isn't fitted
  std::uint32_t ram_disk_address_ = 0;
  int aster_width_ = 576;
  bool alpha_lock_ = false;
  bool alpha_lock_held_ = false;

  // the LNW80
  std::vector<std::uint8_t> graphics_ram_;
  std::uint8_t port_fe_ = 0;  // the video mode, and the graphics RAM in the CPU's map (the CT-80's own map too)
  bool high_speed_ = false;   // the HIGH/LOW key
  bool speed_held_ = false;
  bool auto_low_ = false;  // held at LOW since a disk access
  std::int64_t auto_low_until_ = 0;

  // the Video Genie family
  bool video_cut_ = false;  // 32 columns, enlarged: the left half of the screen, or the right while PAGE is down
  bool video_cut_held_ = false;
  bool page_ = false;
  devices::Ay3891x ay_;  // the HT-1080Z's

  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;
  int volume_ = 4200;
  int speaker_level_ = 0;
  std::vector<std::uint32_t> screen_;   // the screen as the video circuit draws it
  std::vector<std::uint32_t> picture_;  // and framed in its border (video())
  bool wide_ = false;

  // the Model 4 (on the others these stay as they are here)
  std::int64_t clock_base_ = 0;       // the frame's time that is not in the CPU's cycle count (the LNW80's too)
  std::int32_t ticks_per_cycle_ = 1;  // 1 or, for the 2 MHz clock, 2 (the LNW80: 4 or 9)
  std::uint8_t options_ = 0;          // port &84
  std::uint8_t crtc_register_ = 0;
  std::uint16_t crtc_start_ = 0;
  bool boot_rom_on_ = true;  // the 4P's port &9C
  bool sound_bit_ = false;   // port &90
  int sound_level_ = 0;
  bool rtc_half_ = false;
  std::int64_t wait_until_ = 0;
  trs80::GraphicsBoard graphics_;
  struct {
    bool eighty = false;
    bool wide = false;
  } shown_;  // the screen in picture_

  std::int64_t frame_base_ = 0;
  std::int64_t rtc_next_ = 0;
  std::int64_t rtc_interval_ = 44'352;
  std::uint8_t irq_latch_ = 0, irq_mask_ = 0;
  bool irq_line_ = false;
  std::uint8_t nmi_mask_ = 0, nmi_data_ = 0;
  std::uint8_t port_ff_ = 0, port_ec_ = 0;
  bool tape_latch_ = false, tape_level_ = false;
  std::int64_t tape_pulse_start_ = 0, tape_latch_until_ = 0;
  std::uint8_t cass_data_ = 0;
  std::int64_t tape_next_ = kNever;
  bool motor_ = false;
  bool wait_enabled_ = false, wait_on_ = false, disk_drq_ = false, disk_intrq_ = false;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  bool accelerate_ = true, auto_tape_ = true;
  int slow_loop_ = -1, fast_loop_ = -1;
  std::vector<int> delay_loops_;
  std::uint64_t accelerated_ = 0;  // not state: for tests
  FrameCounters counters_;

  // media
  static constexpr std::size_t kNoSlot = static_cast<std::size_t>(-1);  // the 4P's tape
  std::size_t tape_slot_ = 0, tape2_slot_ = kNoSlot, program_slot_ = 1, disk_slot_ = 2;
  std::vector<MediaSlot> media_slots_;
  std::array<MediaQueue<std::vector<devices::TapeBlock>>, 2> tapes_;
  MediaQueue<std::vector<std::uint8_t>> programs_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  std::array<std::optional<std::size_t>, 2> in_deck_;
  std::unique_ptr<Disk> disk_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // the printer (output only)
  bool printer_fitted_ = false;
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;

  // debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain graphics_domain_{"Graphics RAM", {}};
  ByteSpanDomain ram_disk_domain_{"RAM Disk", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain chargen_domain_{"Character ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;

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
      return setup_.model_4p() ? nullptr : static_cast<TapeDeckStatus*>(this);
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
    case ServiceId::DriveActivity:
      return disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  m->on_opcode_fetch();
  return m->read(a);
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, true);
  }
  m->write(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) { m->on_exec_fetch(a); }

class Trs80Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "TRS-80 ");
    for (auto& preset : presets) {
      // the compatibles go by their own makers' names
      constexpr std::string_view kMaker = "TRS-80 ";
      const auto name = preset.label.substr(kMaker.size());
      if (name.starts_with("EACA") || name.starts_with("HT-") || name.starts_with("LNW") ||
          name.starts_with("Aster") || name.starts_with("Lobo") || name.starts_with("Prologica") ||
          name.starts_with("Mera-Elzab")) {
        preset.label = name;
      }
    }
    presets.push_back(
        {"model1-ei",
         "TRS-80 Model I with the Expansion Interface",
         "The Level II Model I with the Expansion Interface and its disk drives.",
         {{"model", emu::SettingValue(std::string("LevelII"))}, {"expansion_interface", emu::SettingValue(true)}}});
    presets.push_back({"genie1-expander",
                       "EACA Genie I with the EG3014 Expander",
                       "The Genie I with EACA's expansion box: 48K and disk drives.",
                       {{"model", emu::SettingValue(std::string("GenieI"))},
                        {"expansion_interface", emu::SettingValue(true)}}});
    presets.push_back({"model4-graphics",
                       "TRS-80 Model 4 with 128K and graphics",
                       "The Model 4 with its second 64K and the high-resolution graphics board.",
                       {{"model", emu::SettingValue(std::string("Model4"))},
                        {"model4_memory", emu::SettingValue(std::string("128"))},
                        {"graphics_board", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "trs80",
        "TRS80",
        "TRS-80",
        "TRS-80",
        "Vitrine contributors",
        "The TRS-80 Model I (Level I and Level II, with or without the Expansion Interface), Model III, Model 4 and "
        "Model 4P. Also the compatibles: EACA's Video Genie (sold as the Dick Smith System 80 and the PMC-80), Genie I "
        "and II, Hungary's HT-1080Z, the LNW80, the Aster CT-80 and Lobo MAX-80 (which also run CP/M), Prologica's "
        "CP-500 from Brazil, and the Meritum I and II from Poland.",
        "Tandy",
        1977};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 1.77 MHz", "discrete logic", "", "48K", "cassette, 5.25-inch disk (WD1771)"},
        {"LevelI", "", "", "", "16K", "cassette"},
        {"ModelIII", "Zilog Z80, 2.03 MHz", "", "", "48K", "cassette, 5.25-inch disk (WD1793)"},
        {"Model4|Model4P", "Zilog Z80A, 4 MHz", "Motorola 6845 CRTC", "beeper", "64K or 128K",
         "5.25-inch disk (WD1793)"},
        {"VideoGenie|GenieI|GenieII", "Zilog Z80, 1.75 MHz", "", "", "16K or 48K", ""},
        {"GenieIII", "Zilog Z80A, 4 MHz", "Hitachi HD6845S CRTC", "beeper", "64K", "5.25-inch disk (Fujitsu MB8876)"},
        {"LNW80", "Zilog Z80A, 4 MHz", "", "", "48K", "cassette, 5.25-inch disk (WD1771 and WD1791)"},
        {"CT80", "Zilog Z80A, 3.55 MHz", "Motorola 6845 CRTC", "", "64K, 512K RAM disk",
         "cassette, 5.25-inch disk (WD1771 and WD1791)"},
        {"MAX80", "Zilog Z80B, 5.07 MHz", "Motorola 6845 CRTC", "beeper", "128K",
         "5.25-inch and 8-inch disk (Fujitsu MB8876)"},
        {"HT1080Z|HT1080Z2", "Zilog Z80, 1.75 MHz", "", "AY-3-8910", "16K or 48K", ""},
        {"CP500", "Zilog Z80, 2.03 MHz", "", "", "48K", "cassette, 5.25-inch disk (WD1793)"},
        {"MeritumI", "MME U880, 1.67 or 2.5 MHz", "", "", "16K", "cassette"},
        {"MeritumII", "MME U880, 1.67 or 2.5 MHz", "", "", "48K", "cassette, 5.25-inch disk"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"trs80.level1",
         "TRS-80 Model I Level I BASIC ROM (4K)",
         false,
         {{"20d75478fbf42214381e05b14f57072f3970f765", 4096, "trs80_level1.rom", S::Ideal}}},
        {"trs80.l2a",
         "TRS-80 Model I Level II BASIC ROM A (4K, Z1)",
         false,
         {{"e8f8f6a4460a6f6755873580be6ff70cebe14969", 4096, "trs80l2_rom-a.z1", S::Ideal},
          {"0e63fc11e207bfd5288118be5d263e7428cc128b", 4096, "trs80l2_rom-a_alt.z1 (R/S L2)", S::Acceptable}}},
        {"trs80.l2b",
         "TRS-80 Model I Level II BASIC ROM B (4K, Z2)",
         false,
         {{"43c538ca77623af6417474ca5b95fb94205500c1", 4096, "trs80l2_rom-b.z2", S::Ideal},
          {"2a38e0a248f6619d38f1a108eea7b95761cf2aee", 4096, "trs80l2_rom-b_alt.z2 (R/S L2)", S::Acceptable}}},
        {"trs80.l2c",
         "TRS-80 Model I Level II BASIC ROM C (4K, Z3)",
         false,
         {{"1e1abcfb5b02d4567cf6a81ffc35318723442369", 4096, "trs80l2_rom-c.z3", S::Ideal},
          {"6279f6a68f927ea8628458b278616736f0b3c339", 4096, "trs80l2_rom-c_alt.z3 (R/S L2)", S::Acceptable}}},
        {"trs80.chargen",
         "TRS-80 Model I character generator (1K, MCM6670P Z29)",
         false,
         {{"0d2cd4197d54e2e872b515bbfdaa98efe502eda7", 1024, "trs80l2_mcm6670p.z29", S::Ideal}}},
        {"trs80.m3a",
         "TRS-80 Model III Level II BASIC ROM A (8K, U104)",
         false,
         {{"257cea6b9b46912d4681251019ec2b84f1b95fc8", 8192, "trs80m3_8041364.u104", S::Ideal}}},
        {"trs80.m3b",
         "TRS-80 Model III Level II BASIC ROM B (4K, U105)",
         false,
         {{"ec0a19d4b72f71e51965de63250009c3c4e4cab3", 4096, "trs80m3_8040332.u105", S::Ideal}}},
        {"trs80.m3c",
         "TRS-80 Model III Level II BASIC ROM C (2K, U106)",
         false,
         {{"6f395bba822d39d3cd2b73c8ea25aab4c4c26da7", 2048, "trs80m3_8040316c.u106 (rev C)", S::Ideal},
          {"297dca756a9d3c6fd13e0fa6f93d172ff795b520", 2048, "trs80m3_8040316b.u106 (rev B)", S::Acceptable},
          {"bef621e5ae2a8c1f9e7f6325b7841f5ab8ab7e6a", 2048, "trs80m3_276a.u106 (Network III v2)", S::Acceptable}}},
        {"trs80.m3chargen",
         "TRS-80 Model III character generator (2K, U36)",
         false,
         {{"c52ee41439bd5e57c3b113ebfd61c951e2af4446", 2048, "trs80m3_8044316a.u36", S::Ideal}}},
        {"trs80.m3l1",
         "TRS-80 Model III Level I BASIC ROM (4K, U104)",
         false,
         {{"f823ab6ceb102588d27e5f5c751e31175289291c", 4096, "trs80m3_8040032.u104", S::Ideal}}},
        {"trs80.m4",
         "TRS-80 Model 4 BASIC ROMs (14K, U68, U69 and U70)",
         false,
         {{"752555fdd0ff23abc9f35c6e03d9d9b4c0e9677b", 14336, "trs80m4.rom", S::Acceptable}}},
        {"trs80.m4pboot",
         "TRS-80 Model 4P boot ROM (4K, U69)",
         false,
         {{"6393396eaa10a84b9e9f0cf5930aba73defc5c52", 4096, "trs80m4p_8075332.u69", S::Ideal}}},
        {"trs80.m4pchargen",
         "TRS-80 Model 4P character generator (2K, U103)",
         false,
         {{"c9426ab2b2aa5380dc97a7b9c048ccd1bbde92ca", 2048, "trs80m4p_8049007.u103", S::Ideal}}},
        {"trs80.genie_a",
         "Video Genie BASIC ROM A (4K, Z10)",
         false,
         {{"d8c052be5a2d0ec74433043684791d0554bf203b", 4096, "eg3003 3001.z10", S::Ideal}}},
        {"trs80.genie_b",
         "Video Genie BASIC ROM B (4K, Z11)",
         false,
         {{"a3ca32757f269e09316e1e91ba1502774e2f5155", 4096, "eg3003 3002.z11", S::Ideal}}},
        {"trs80.genie_ext",
         "Genie I and II extension ROM (2K, Z13)",
         false,
         {{"dad21ec60973eb66e499fe0ecbd469118826a715", 2048, "sys80.z13", S::Ideal},
          {"be0c2a5fb9cb01173c4da6dc8c71ca5975f441bb", 2048, "tcs-ext.z13 (TCS, Germany)", S::Acceptable}}},
        {"trs80.genie3",
         "Genie III boot ROM (2K)",
         false,
         {{"5a6ad3e0a80b8c5eee7b235f6ecaba07bfca8267", 2048, "5100-01.bin", S::Ideal}}},
        {"trs80.genie3_chargen",
         "Genie III character generator (2K, German)",
         false,
         {{"60071dea1177202fa727dc12c828fe097f0c7952", 2048, "genie3de_cg.bin", S::Ideal}}},
        {"trs80.ht1080z_chargen",
         "HT-1080Z Series I character generator (2K, Z25)",
         false,
         {{"a15f30a543e53d3e30927a2e5b766fcf80f0ae31", 2048, "ht1080z.z25", S::Ideal}}},
        {"trs80.ht1080z2_ext",
         "HT-1080Z Series II extension ROM (2K, Z13)",
         false,
         {{"b08746b187946e78c4971295c0aefc4e3de97115", 2048, "ht1080z2.z13", S::Ideal}}},
        {"trs80.ht1080z2_chargen",
         "HT-1080Z Series II character generator (2K, Z25)",
         false,
         {{"1ba949f8596f1976546f99a3fdcd3beb7aded2c5", 2048, "ht1080z2.z25", S::Ideal}}},
        {"trs80.lnw_a",
         "LNW80 BASIC ROM A (2K, U78)",
         false,
         {{"cd28e72efcfebde6cf1c7dbec4a4880a69e683da", 2048, "lnw_a.u78", S::Ideal}}},
        {"trs80.lnw_a1",
         "LNW80 BASIC ROM A1 (2K, U75)",
         false,
         {{"ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0", 2048, "lnw_a1.u75", S::Ideal}}},
        {"trs80.lnw_b",
         "LNW80 BASIC ROM B (2K, U79)",
         false,
         {{"13e3d81c6f0de0e93956fa58c465b5368ea51682", 2048, "lnw_b.u79", S::Ideal}}},
        {"trs80.lnw_b1",
         "LNW80 BASIC ROM B1 (2K, U76)",
         false,
         {{"8c489670977892d7f2bfb098f5df0b4dfa8fbba6", 2048, "lnw_b1.u76", S::Ideal}}},
        {"trs80.lnw_c",
         "LNW80 BASIC ROM C (2K, U80)",
         false,
         {{"232efbe23c3f5c2c6655466ebc0a51cf3697be9b", 2048, "lnw_c.u80", S::Ideal}}},
        {"trs80.lnw_c1",
         "LNW80 BASIC ROM C1 (2K, U77)",
         false,
         {{"20102de89a3ee4a65366bc2d62be94da984a156b", 2048, "lnw_c1.u77", S::Ideal}}},
        {"trs80.lnw_chargen",
         "LNW80 character generator (2K, U100)",
         false,
         {{"be2a009a07e4378d070002a558705e9a0de59389", 2048, "lnw_chr.u100", S::Ideal}}},
        {"trs80.aster",
         "Aster CT-80 BASIC and boot ROMs (14K)",
         false,
         {{"4d0a45d5a282b9f29aef8ecb3cdf6d1ca3c8cffd", 14336, "aster.rom", S::Ideal}}},
        {"trs80.aster_chargen",
         "Aster CT-80 character generator (8K)",
         false,
         {{"d3b36e232c529b95038d5ff3690a52045ba519e8", 8192, "aster_chargen.bin", S::Ideal}}},
        {"trs80.max80",
         "Lobo MAX-80 boot ROM (512 bytes, E12)",
         false,
         {{"78663711c6100a67ef18382284565feda2bbbf77", 512, "max80.e12", S::Ideal}}},
        {"trs80.cp500",
         "Prologica CP-500 BASIC and monitor ROM (16K, CI111)",
         false,
         {{"0eb07baee80f1ee1f28a609eb63a9245dcb68adb", 16384, "s_8407_cn62516n_cp500a_prologica_83.ci111", S::Ideal}}},
        {"trs80.cp500_chargen",
         "Prologica CP-500 character generator (2K, CI36)",
         false,
         {{"49176ceea6cc003efa04fad2f31829b9432fe10f", 2048, "100.105.ci36", S::Ideal}}},
        {"trs80.meritum_0",
         "Meritum I BASIC ROM 0 (2K, IC7)",
         false,
         {{"e91cedfe2ce7636d37d5b765e5bbc8168deaba77", 2048, "meritum rom_0.ic7", S::Ideal}}},
        {"trs80.meritum_1",
         "Meritum BASIC ROM 1 (2K, IC8)",
         false,
         {{"ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0", 2048, "meritum rom_1.ic8", S::Ideal}}},
        {"trs80.meritum_2",
         "Meritum BASIC ROM 2 (2K, IC9)",
         false,
         {{"6dfdf3806ed2b6502e09a1b6922f21494134cc05", 2048, "meritum rom_2.ic9", S::Ideal}}},
        {"trs80.meritum_3",
         "Meritum I BASIC ROM 3 (2K, IC10)",
         false,
         {{"8c489670977892d7f2bfb098f5df0b4dfa8fbba6", 2048, "meritum rom_3.ic10", S::Ideal}}},
        {"trs80.meritum_4",
         "Meritum I BASIC ROM 4 (2K, IC11)",
         false,
         {{"232efbe23c3f5c2c6655466ebc0a51cf3697be9b", 2048, "meritum rom_4.ic11", S::Ideal}}},
        {"trs80.meritum_5",
         "Meritum BASIC ROM 5 (2K, IC12)",
         false,
         {{"20102de89a3ee4a65366bc2d62be94da984a156b", 2048, "meritum rom_5.ic12", S::Ideal}}},
        {"trs80.meritum_6",
         "Meritum I extension ROM (2K, IC13)",
         false,
         {{"05f67fed3c3f69ad210823460bacf40166cbf06e", 2048, "meritum rom_6.ic13", S::Ideal}}},
        {"trs80.meritum_chargen",
         "Meritum I character generator (2K, IC72)",
         false,
         {{"1274d14efad46e5397bd9952e1277ebee44e0491", 2048, "meritum char_gen.ic72", S::Ideal}}},
        {"trs80.meritum2_0",
         "Meritum II BASIC ROM 0 (2K, IC7)",
         false,
         {{"dae8b14eb2ddb2a8b4458215180ebc0fb781816a", 2048, "meritum2 01.ic7", S::Ideal}}},
        {"trs80.meritum2_3",
         "Meritum II BASIC ROM 3 (2K, IC10)",
         false,
         {{"602f0ba1e1267f24620f993acac019ac6342a594", 2048, "meritum2 04.ic10", S::Ideal}}},
        {"trs80.meritum2_4",
         "Meritum II BASIC ROM 4 (2K, IC11)",
         false,
         {{"bd19187dd992168af43bd68055343d515f152624", 2048, "meritum2 05.ic11", S::Ideal}}},
        {"trs80.meritum2_6",
         "Meritum II disk ROM (2K, IC13)",
         false,
         {{"faace7353ffbef6587b1b9e7f8b312e0892e3427", 2048, "meritum2 07.ic13", S::Ideal}}},
        {"trs80.meritum2_chargen",
         "Meritum II character generator (4K, IC72)",
         false,
         {{"6e45a27f68c3491c403b4eafe45a108f348dd2fd", 4096, "meritum2 chargen.ic72", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == "MAX80") {
      return trs80::make_max80(params);
    }
    if (params.sync_settings.get_string("model") == "GenieIII") {
      return trs80::make_genie3(params);
    }
    return std::make_unique<Trs80>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Right Shift", "Right Shift"},
        {"Key @", "["},
        {"Key Colon", "-"},
        {"Key Semicolon", ";"},
        {"Key Comma", ","},
        {"Key Minus", "="},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Enter", "Return"},
        {"Key Clear", "Home"},
        {"Key Break", "End"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left, Backspace"},
        {"Key Right", "Right"},
        {"Key Space", "Space"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Underscore", "\\"},
        {"Key Control", "Left Ctrl, Right Ctrl"},
        {"Key Caps", "Caps Lock"},
        {"Key F1", "Page Up"},
        {"Key F2", "Page Down"},
        {"Key F3", "Insert"},
        {"Key F4", "Delete"},
        {"Key Page", "Tab"},
        {"Key High Low", "Tab"},
        {"Key Left Bracket", "Keypad /"},
        {"Key Right Bracket", "Keypad *"},
        {"Key Backslash", "Tab"},
        {"Key Caret", "'"},
        {"Key Escape", "`"},
        {"Key Shift Lock", "Caps Lock"},
        {"Key NMI", "Insert"},
        {"Key F5", "Left Alt + 5"},
        {"Key F6", "Left Alt + 6"},
        {"Key F7", "Left Alt + 7"},
        {"Key F8", "Left Alt + 8"},
        {"Key Reset", "Scroll Lock"},
        {"Key Lock", "Caps Lock"},
        {"Key Ü", "]"},
        {"Key Ö", "'"},
        {"Key Ä", "\\"},
        {"Key ß", "Keypad *"},
        {"Key Keypad 00", "Keypad /"},
        {"Key Keypad Comma", "Keypad +"},
        {"Key Keypad Minus", "Keypad -"},
        {"Key Keypad Period", "Keypad ."},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Keypad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& trs80_factory() {
  static const Trs80Factory factory;
  return factory;
}

} // namespace vitrine::cores