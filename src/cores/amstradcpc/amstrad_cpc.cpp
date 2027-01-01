// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amstrad CPC range: a port of CPCHawk (see docs/amstradcpc.md). The machine is in machine.h; this is
// the core around it: settings, the controller, the media slots and the services.

#include "cores/amstradcpc/amstrad_cpc.h"

#include "common/hash.h"
#include "cores/amstradcpc/keyboard.h"
#include "cores/amstradcpc/m4_board.h"
#include "cores/amstradcpc/machine.h"
#include "cores/amstradcpc/media.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/analysis/tape_protection.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using cpc::Model;

constexpr int kCpuHz = 4'000'000;
constexpr int kNominalFrame = 79872;  // 312 lines of 64 us at 4 MHz: 50.08 Hz
constexpr std::int32_t kPhazerAxisMax = 1024;

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum(
        "machine", "Model",
        "The CPC to emulate. The 6128 is the default: it has the memory and the disc drive, so it runs "
        "everything a 464 does and more. The Plus range and the GX4000 are built round the AMS40489 ASIC "
        "and run cartridges. The CPC 472 is a 464 sold in Spain, where a computer with 64K or less was taxed: it has "
        "a memory chip more, which is connected to nothing. The KC compact is the CPC that Mikroelektronik Muehlhausen "
        "made in the GDR; the "
        "Aleste 520EX a Russian CPC 6128 with 512K, two more screen modes and MSX-DOS.",
        "CPC6128",
        {{"CPC464", "CPC 464"},
         {"CPC464Spanish", "CPC 464 (Spanish)"},
         {"CPC472", "CPC 472"},
         {"CPC472Spanish", "CPC 472 (Spanish keyboard)"},
         {"CPC664", "CPC 664"},
         {"CPC6128", "CPC 6128"},
         {"CPC464Plus", "464 Plus"},
         {"CPC6128Plus", "6128 Plus"},
         {"GX4000", "GX4000"},
         {"KCCompact", "KC compact"},
         {"Aleste520EX", "Aleste 520EX"}});
    s.add_enum("crtc_type", "CRTC type",
               "Which of the five 6845-family CRTCs to fit. Amstrad used several interchangeably, and software can "
               "tell them apart. Default follows the model (464 and 664: type 0, 6128: type 1; the Plus range and "
               "the GX4000 are type 3 and nothing else).",
               "Default",
               {{"Default", "Default"},
                {"Type0", "Type 0 (HD6845S / UM6845)"},
                {"Type1", "Type 1 (UM6845R)"},
                {"Type1B", "Type 1-B (UM6845R)"},
                {"Type2", "Type 2 (MC6845)"},
                {"Type3", "Type 3 (AMS40489, Plus)"},
                {"Type4", "Type 4 (AMS40226, cost-down)"}});
    s.add_enum("border", "Border", "What of the picture to show: what a CTM monitor shows, or the whole signal.", "Visible",
               {{"Visible", "As the monitor shows it"}, {"Uncropped", "The whole signal"}});
    s.add_enum("memory_expansion", "Memory expansion",
               "A standard memory expansion on the CPC 6128 (bits 3-5 of the RAM configuration select the 64K bank), "
               "as some demos and utilities need. The 6128's own second 64K is bank 0.",
               "Standard128K",
               {{"Standard128K", "None (128K)"}, {"Expanded320K", "320K"}, {"Expanded576K", "576K"}});
    s.add_enum("power_on_ram", "Power-on RAM",
               "What RAM holds when the machine is switched on: a DRAM pattern (runs of &00 and &FF, the same on every "
               "boot), as real DRAM comes up, or zeroes.",
               "DramPattern", {{"DramPattern", "DRAM pattern"}, {"Zeroed", "Zeroed"}});
    s.add_bool("auto_tape", "Auto start/stop tape",
               "Start the tape when the machine turns the cassette motor on, and stop it (after the transport runs "
               "down) when it turns it off.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the Centronics port, printing to a file: never busy, so the firmware's printer stream "
               "(PRINT #8, LIST #8) reaches it, 7 bits a character as the port has (the GUI keeps each print job in "
               "userdata/printer; the CLI's --printer names the file). Without it BUSY reads high, as with nothing "
               "plugged in.",
               false);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "Cut short the loader's wait for each edge on the tape: the loop that watches the tape is recognised, "
               "and the tape moves on to the next edge at once, the loop's counters stepped as if it had waited. "
               "The loader still measures every pulse at its true length, so custom and protected loaders load as "
               "ever, much sooner, while the machine runs at its normal speed.",
               true);
    s.add_enum("tape_load_speed", "Tape load speed",
               "Accurate plays the tape in real time, as the hardware does. Turbo runs several machine frames each "
               "frame while a tape plays (CPCHawk's way): the picture updates only every few machine frames. "
               "Accelerate loaders is faster for most tapes, at full frame rate.",
               "Accurate", {{"Accurate", "Accurate"}, {"Turbo", "Turbo"}});
    s.add_int("turbo_multiplier", "Turbo load multiplier", "Machine frames run each frame while a tape plays in Turbo.",
              20, 5, 50);
    s.add_bool("second_drive", "Second disc drive (FD-1)",
               "Fits Amstrad's FD-1 as drive B to the 6128, 664 or 6128 Plus (|B, B:), or the KC compact's floppy unit "
               "or the Aleste 520EX with its second drive.",
               false);
    s.add_enum("drive_a", "Drive A",
               "Drive A's mechanism: the CPC's own 3\" drive (one side, 40 tracks), or a 3.5\" drive fitted in its "
               "place (two sides, 80 tracks), which takes discs too big for a 3\" side. A disc no 3\" drive could "
               "read goes in as a 3.5\" whatever this says.",
               "Drive3Inch", {{"Drive3Inch", "3\" (original)"}, {"Drive35Inch", "3.5\" (80 tracks, two sides)"}});
    s.add_enum("drive_b", "Drive B",
               "Drive B's mechanism, with a second drive fitted: the FD-1's 3\", or a 3.5\" (the commoner B drive "
               "in later years).",
               "Drive3Inch", {{"Drive3Inch", "3\" (FD-1)"}, {"Drive35Inch", "3.5\" (80 tracks, two sides)"}});
    s.add_bool("m4_board", "M4 Board",
               "Fits Duke's M4 Board (its SD card) to the CPC 6128, as games released for it need. The discs in drive "
               "A's queue are on its SD card, and it starts inside the first, so RUN\" works as from a drive. Needs "
               "the M4 ROM (not included).",
               false);
    s.add_bool("kc_disk_unit", "KC compact floppy unit",
               "Fits the KC compact's floppy unit: a controller, 5.25-inch drives of 80 tracks and two sides, and 64K more "
               "memory. Its own BASDOS ROM is not known to be preserved, so AMSDOS, which BASDOS copies, stands in for "
               "it. Without the unit the machine has a cassette recorder and 64K. For the KC compact only.",
               true);
    s.add_enum("speech", "Speech synthesiser",
               "A speech synthesiser on the expansion port: Amstrad's SSA-1 (&FBEE) or the Dk'tronics unit (&FBFE), "
               "both an SP0256-AL2, as 3D Boxing, Roland in Space and others speak through. Needs the SP0256-AL2 ROM "
               "(not included). Not on the GX4000.",
               "None", {{"None", "None"}, {"Ssa1", "Amstrad SSA-1"}, {"Dktronics", "Dk'tronics"}});
    s.add_enum("light_gun", "Light gun",
               "The light gun plugged in. The Trojan Light Phazer goes in the Plus range's and the GX4000's AUX "
               "socket; the Magnum Light Phaser in the expansion port (not the GX4000); the West Phaser and the Gun "
               "Stick in the joystick port.",
               "None",
               {{"None", "None"},
                {"TrojanLightPhazer", "Trojan Light Phazer"},
                {"MagnumLightPhaser", "Magnum Light Phaser"},
                {"WestPhaser", "West Phaser"},
                {"GunStick", "Gun Stick"}});
    s.add_bool("mouse", "AMX mouse",
               "Advanced Memory Systems' mouse on the joystick port, moved by this computer's. AMX Art, Stop Press and "
               "Advanced Art Studio use it.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("ay_pan", "AY panning", "How the PSG's three channels are placed across the stereo picture.", "ABC",
               {{"MONO", "Mono"}, {"ABC", "ABC"}, {"ACB", "ACB"}, {"BAC", "BAC"}, {"BCA", "BCA"}, {"CAB", "CAB"}, {"CBA", "CBA"}});
    s.add_int("ay_volume", "AY volume", "The AY-3-8912's volume.", 75, 0, 100);
    s.add_enum("display", "Monitor or TV",
               "What the CPC is plugged into, and the bezel drawn round it. Auto: the model's own (the CTM644 for "
               "the 464, 664 and 6128, the white monitor for the Plus range, a TV for the GX4000). The green-screen "
               "GT64/GT65 takes the CPC's luminance line (R, G and B summed). A TV: through Amstrad's MP-1 or MP-2 "
               "modulator, in colour.",
               "Auto", {{"Auto", "Auto (the model's own)"}, {"CTM644", "CTM644 colour monitor"},
                        {"GT65", "GT65 green-screen monitor"}, {"Plus", "Plus colour monitor (white)"},
                        {"TV", "TV through the modulator (black)"}, {"WhiteTV", "TV through the modulator (white)"}});
    s.add_int("monitor_brightness", "Monitor brightness", "The brightness knob: turning it up lifts the black level.", 0,
              -100, 100);
    s.add_int("monitor_contrast", "Monitor contrast", "The green screen's contrast knob, as a gain in percent.", 100, 50,
              150);
    s.add_int("monitor_v_hold", "Monitor V-Hold",
              "The V-Hold knob, in steps of two lines of free-running period: whether an unusual frame length locks or "
              "rolls.",
              0, -20, 20);
    s.add_bool("blend_frames", "Blend frames",
               "Each frame mixed with the one before, as a CRT's persistence does: software that alternates two "
               "pictures every frame for more colours needs it.",
               true);
    s.add_int("tape_volume", "Tape volume", "The tape's sound while it loads.", 50, 0, 100);
    s.add_int("printer_dac_volume", "Printer port DAC",
              "A Digiblaster-style 8-bit DAC on the printer port, as some demos use for samples. 0 leaves the port "
              "unconnected.",
              0, 0, 100);
    s.add_int("amdrum_volume", "Amdrum",
              "Cheetah's Amdrum drum machine: an 8-bit DAC written at port &FFxx, for its own software and the demos "
              "that use it. 0 leaves it unconnected.",
              0, 0, 100);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "CPC464" || v == "CPC464Spanish" || v.starts_with("CPC472"))
    return Model::Cpc464; // one board, other ROMs
  if (v == "CPC664") return Model::Cpc664;
  if (v == "CPC464Plus") return Model::Cpc464Plus;
  if (v == "CPC6128Plus") return Model::Cpc6128Plus;
  if (v == "GX4000") return Model::Gx4000;
  if (v == "KCCompact") return Model::KcCompact;
  if (v == "Aleste520EX") return Model::Aleste520;
  return Model::Cpc6128;
}

// The keyboard matrix as the PSG reads it, lines 0-9 (&40-&49), bit 0 first (CPCHawk's names).
constexpr std::array<const char*, 80> kMatrix = {
    "Key CURUP",   "Key CURRIGHT", "Key CURDOWN",     "Key F9",           "Key F6",        "Key F3",       "Key ENTER",        "Key FDOT",
    "Key CURLEFT", "Key COPY",     "Key F7",          "Key F8",           "Key F5",        "Key F1",       "Key F2",           "Key F0",
    "Key CLR",     "Key LeftBracket", "Key RETURN",   "Key RightBracket", "Key F4",        "Key SHIFT",    "Key BackSlash",    "Key CONTROL",
    "Key Hat",     "Key Dash",     "Key @",           "Key P",            "Key SemiColon", "Key Colon",    "Key ForwardSlash", "Key Period",
    "Key 0",       "Key 9",        "Key O",           "Key I",            "Key L",         "Key K",        "Key M",            "Key Comma",
    "Key 8",       "Key 7",        "Key U",           "Key Y",            "Key H",         "Key J",        "Key N",            "Key SPACE",
    "Key 6",       "Key 5",        "Key R",           "Key T",            "Key G",         "Key F",        "Key B",            "Key V",
    "Key 4",       "Key 3",        "Key E",           "Key W",            "Key S",         "Key D",        "Key C",            "Key X",
    "Key 1",       "Key 2",        "Key ESC",         "Key Q",            "Key TAB",       "Key A",        "Key CAPSLOCK",     "Key Z",
    "P1 Up",       "P1 Down",      "P1 Left",         "P1 Right",         "P1 Fire1",      "P1 Fire2",     "P1 Fire3",         "Key DEL",
};

// The Aleste's own keys: line 10, the CPC's having ten, and the Russian/Latin key at line 9, bit 6.
constexpr std::array<const char*, 8> kAlesteLine = {"Key HARDSIGN", "Key INS", "Key HELP", "Key PF5",
                                                    "Key PF4",      "Key PF3", "Key PF2",  "Key PF1"};
constexpr const char* kAlesteLanguageKey = "Key RUSLAT";
constexpr std::size_t kAlesteLanguagePlace = 9 * 8 + 6;

// The controller's keys, in CPCHawk's order (its controller definition).
constexpr std::array<const char*, 77> kKeyOrder = {
    "Key ESC", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0", "Key Dash",
    "Key Hat", "Key CLR", "Key DEL", "Key TAB", "Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I",
    "Key O", "Key P", "Key @", "Key LeftBracket", "Key RETURN", "Key CAPSLOCK", "Key A", "Key S", "Key D", "Key F",
    "Key G", "Key H", "Key J", "Key K", "Key L", "Key Colon", "Key SemiColon", "Key RightBracket", "Key SHIFT", "Key Z",
    "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma", "Key Period", "Key ForwardSlash", "Key BackSlash",
    "Key SPACE", "Key CONTROL", "Key CURUP", "Key CURDOWN", "Key CURLEFT", "Key CURRIGHT", "Key COPY", "Key F0", "Key F1",
    "Key F2", "Key F3", "Key F4", "Key F5", "Key F6", "Key F7", "Key F8", "Key F9", "Key FDOT", "Key ENTER",
    nullptr, nullptr, nullptr, nullptr};

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Get Tape Status"};

struct DiskEntry {
  std::shared_ptr<devices::FluxDisk> disk;
  std::shared_ptr<const std::vector<std::uint8_t>> image;  // the file, for the M4's SD card
};

class AmstradCpc final : public Core,
                         private MemoryDomains,
                         private MediaBay,
                         private OnScreenKeyboard,
                         private DriveActivity,
                         private DriveLight,
                         private DiskInfo,
                         private CartridgeInfo,
                         private TapeDeckStatus,
                         private Debuggable,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks,
                         private SoundChipLog,
                         private emu::Printer {
public:
  explicit AmstradCpc(const CoreCreateParams& params) : controller_def_("AmstradCPC Controller") {
    const auto& sync = params.sync_settings;
    cpc::Config config;
    config.model = model_of(sync.get_string("machine"));
    const bool plus = cpc::is_plus(config.model);
    message_ = params.message;

    // the CRTC: a Plus is the 40489 and nothing else
    const auto& crtc = sync.get_string("crtc_type");
    const int chosen = crtc == "Type0" ? 0 : crtc == "Type1" ? 1 : crtc == "Type1B" ? 5 : crtc == "Type2" ? 2
                       : crtc == "Type3" ? 3 : crtc == "Type4" ? 4 : -1;
    if (plus) {
      if (chosen >= 0 && chosen != 3) {
        say("The Plus range and the GX4000 have the AMS40489's CRTC (type 3): the CRTC type setting is ignored.");
      }
      config.crtc_type = 3;
    } else {
      config.crtc_type = chosen >= 0 ? chosen : config.model == Model::Cpc6128 ? 1 : 0;
      if (config.kc_compact() && (chosen == 3 || chosen == 4)) {
        say("The KC compact has a 6845 of its own, not one inside an Amstrad ASIC: it is fitted with type 0.");
        config.crtc_type = 0;
      }
      if (config.aleste() && (chosen == 3 || chosen == 4)) {
        say("The Aleste 520EX has a 6845 of its own, not one inside an Amstrad ASIC: it is fitted with type 0.");
        config.crtc_type = 0;
      }
    }
    config.visible_border = sync.get_string("border") != "Uncropped";
    const auto& expansion = sync.get_string("memory_expansion");
    config.ram_banks = config.model != Model::Cpc6128 ? 1 : expansion == "Expanded320K" ? 4 : expansion == "Expanded576K" ? 8 : 1;
    if (config.aleste()) {
      config.ram_banks = 7;  // 512K
    }
    config.power_on_zeroed = sync.get_string("power_on_ram") == "Zeroed";
    config.auto_tape = sync.get_bool("auto_tape");
    config.turbo_tape = sync.get_string("tape_load_speed") == "Turbo";
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.printer = sync.get_bool("printer");
    config.turbo_multiplier = static_cast<int>(sync.get_int("turbo_multiplier"));
    config.kc_disk_unit = config.kc_compact() && sync.get_bool("kc_disk_unit");
    config.second_drive = sync.get_bool("second_drive") && config.disk_fitted();
    // (the KC compact's drives have two heads and 80 tracks too, though they are 5.25-inch ones)
    const bool wide_drives = config.kc_compact() || config.aleste();
    config.drive_a_35 = wide_drives || sync.get_string("drive_a") == "Drive35Inch";
    config.drive_b_35 = wide_drives || sync.get_string("drive_b") == "Drive35Inch";

    const auto& gun = sync.get_string("light_gun");
    config.light_gun = gun == "TrojanLightPhazer"   ? cpc::LightGun::Trojan
                       : gun == "MagnumLightPhaser" ? cpc::LightGun::Magnum
                       : gun == "WestPhaser"        ? cpc::LightGun::WestPhaser
                       : gun == "GunStick"          ? cpc::LightGun::GunStick
                                                    : cpc::LightGun::None;
    if (config.light_gun == cpc::LightGun::Trojan && !plus) {
      say("The Trojan Light Phazer plugs into the AUX socket of the Plus range and the GX4000: choose one of those.");
      config.light_gun = cpc::LightGun::None;
    }
    if (config.light_gun == cpc::LightGun::Magnum && config.model == Model::Gx4000) {
      say("The Magnum Light Phaser plugs into the expansion port, and the GX4000 has none.");
      config.light_gun = cpc::LightGun::None;
    }

    config.amx_mouse = sync.get_bool("mouse");

    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    switch (config.model) {
    case Model::Cpc464:
      if (sync.get_string("machine") == "CPC472") { // the British keyboard: the 664's ROM, without its disk drive
        config.os_rom = firmware("cpc.os664", "CPC 664 OS ROM");
        config.basic_rom = firmware("cpc.basic664", "CPC 664 BASIC ROM");
        break;
      }
      spanish_ = sync.get_string("machine").ends_with("Spanish");
      config.os_rom =
          spanish_ ? firmware("cpc.os464_es", "Spanish CPC 464 OS ROM") : firmware("cpc.os464", "CPC 464 OS ROM");
      config.basic_rom = firmware("cpc.basic10", "BASIC 1.0 ROM");
      break;
    case Model::Cpc664:
      config.os_rom = firmware("cpc.os664", "CPC 664 OS ROM");
      config.basic_rom = firmware("cpc.basic664", "CPC 664 BASIC ROM");
      config.amsdos_rom = firmware("cpc.amsdos", "AMSDOS ROM");
      break;
    case Model::Cpc6128:
      config.os_rom = firmware("cpc.os6128", "CPC 6128 OS ROM");
      config.basic_rom = firmware("cpc.basic11", "BASIC 1.1 ROM");
      config.amsdos_rom = firmware("cpc.amsdos", "AMSDOS ROM");
      break;
    case Model::Cpc464Plus:
      system_cartridge_[0] = firmware("cpc.os464", "CPC 464 OS ROM");
      system_cartridge_[1] = firmware("cpc.basic10", "BASIC 1.0 ROM");
      break;
    case Model::Cpc6128Plus:
      system_cartridge_[0] = firmware("cpc.os6128", "CPC 6128 OS ROM");
      system_cartridge_[1] = firmware("cpc.basic11", "BASIC 1.1 ROM");
      system_cartridge_[3] = firmware("cpc.amsdos", "AMSDOS ROM");
      break;
    case Model::Gx4000: break;  // no ROM at all: with no cartridge it runs the empty port
    case Model::KcCompact:
      config.os_rom = firmware("cpc.kccompact_os", "KC compact operating system ROM");
      config.basic_rom = firmware("cpc.basic11", "BASIC 1.1 ROM");
      config.colour_rom = firmware("cpc.kccompact_colour", "KC compact colour ROM");
      if (config.kc_disk_unit) {
        config.amsdos_rom = firmware("cpc.amsdos", "AMSDOS ROM");
      }
      break;
    case Model::Aleste520: {
      // one 64K EPROM: the OS, BASIC, AMSDOS and the loader of MSX-DOS with its SETUP
      constexpr std::ptrdiff_t kRom = 0x4000;
      auto rom = firmware("cpc.aleste", "Aleste 520EX ROM");
      rom.resize(static_cast<std::size_t>(4 * kRom), 0xFF);
      config.os_rom.assign(rom.begin(), rom.begin() + kRom);
      config.basic_rom.assign(rom.begin() + kRom, rom.begin() + 2 * kRom);
      config.amsdos_rom.assign(rom.begin() + 2 * kRom, rom.begin() + 3 * kRom);
      config.boot_rom.assign(rom.begin() + 3 * kRom, rom.end());
      config.colour_rom = firmware("cpc.aleste_colour", "Aleste 520EX colour PROM");
      break;
    }
    }
    const auto& speech = sync.get_string("speech");
    if (speech != "None" && config.model != Model::Gx4000) {
      config.speech = speech == "Dktronics" ? cpc::Speech::Dktronics : cpc::Speech::Ssa1;
      config.sp0256_rom = firmware("cpc.sp0256al2", "SP0256-AL2 speech ROM");
    }
    const bool m4 = sync.get_bool("m4_board") && config.model == Model::Cpc6128;
    if (m4) {
      config.m4_rom = firmware("cpc.m4rom", "M4 Board ROM");
    }

    model_ = config.model;
    has_disk_ = config.disk_fitted();
    machine_ = std::make_unique<cpc::Machine>(std::move(config));
    machine_->printed.reserve(cpc::Machine::kPrintedRoom);
    if (plus) {
      // A Plus with no cartridge has a system cartridge of the firmware (Amstrad's own bundled one, less
      // the game); a GX4000's port is simply empty, and it fetches &FF (RST &38) from reset on.
      machine_->insert_cartridge(system_cartridge_);
      machine_->hard_reset();
    }
    if (m4) {
      machine_->attach_m4([this] { return disks_[0].names(); },
                          [this](int i) {
                            const auto& e = disks_[0].entries();
                            return i >= 0 && i < static_cast<int>(e.size()) ? e[static_cast<std::size_t>(i)].value.disk : nullptr;
                          },
                          [this](int i) {
                            const auto& e = disks_[0].entries();
                            return i >= 0 && i < static_cast<int>(e.size()) ? *e[static_cast<std::size_t>(i)].value.image
                                                                           : std::vector<std::uint8_t>{};
                          });
    }

    build_controller();
    build_media_slots();
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    // Turbo tape loading: several whole machine frames while a tape plays (the loader reads every pulse).
    int steps = 1;
    if (m.config().turbo_tape && m.deck.playing()) {
      steps = std::clamp(m.config().turbo_multiplier, 5, 50);
    }
    m.input_read = false;
    std::uint64_t cycles = 0;
    for (int i = 0; i < steps; ++i) {
      const bool last = i == steps - 1;
      m.execute_frame(flags.render_video && last);
      cycles += static_cast<std::uint64_t>(m.last_frame_cycles());
      audio_ = m.end_audio_frame();
    }
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& mon = machine_->monitor;
    return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kNominalFrame}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    auto& m = *machine_;
    const auto& pan = s.get_string("ay_pan");
    using Pan = devices::Ay3891x::Pan;
    m.set_ay_pan(pan == "MONO" ? Pan::Mono : pan == "ACB" ? Pan::ACB : pan == "BAC" ? Pan::BAC : pan == "BCA" ? Pan::BCA
                 : pan == "CAB" ? Pan::CAB : pan == "CBA" ? Pan::CBA : Pan::ABC);
    m.set_ay_volume(static_cast<int>(s.get_int("ay_volume")));
    m.monitor.set_tube(s.get_string("display") == "GT65" ? devices::CrtMonitor::Tube::Green : devices::CrtMonitor::Tube::Colour);
    m.monitor.set_brightness(static_cast<int>(s.get_int("monitor_brightness")));
    m.monitor.set_contrast(static_cast<int>(s.get_int("monitor_contrast")));
    m.monitor.set_v_hold(static_cast<int>(s.get_int("monitor_v_hold")));
    m.monitor.set_blend_frames(s.get_bool("blend_frames"));
    m.set_tape_volume(static_cast<int>(s.get_int("tape_volume")));
    m.set_printer_dac_volume(static_cast<int>(s.get_int("printer_dac_volume")));
    m.set_amdrum_volume(static_cast<int>(s.get_int("amdrum_volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("amstradcpc", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      // the media are not in the state; which were queued and which were in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "amstradcpc/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "amstradcpc/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
        carts_.sync_state(ar, "amstradcpc/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          load_cartridge(false);
        }
        ar.sync_array("held", std::span(held_));
      });
      machine_->sync_state(ar);
      // what the machine wrote to every disk in the queues, not only the ones in the drives
      for (auto& q : disks_) {
        for (auto& e : q.entries()) {
          e.value.disk->sync_writes(ar);
        }
      }
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard: return model_ == Model::Gx4000 ? nullptr : static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveActivity: return has_disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DiskInfo: return has_disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::CartridgeInfo: return cpc::is_plus(model_) ? static_cast<CartridgeInfo*>(this) : nullptr;
    case ServiceId::TapeDeck: return tape_slot_ ? static_cast<TapeDeckStatus*>(this) : nullptr;
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::SoundChipLog: return static_cast<SoundChipLog*>(this);
    case ServiceId::Printer: return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }

  // ---- SoundChipLog: the PSG, an AY-3-8912 at 1 MHz ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    return {{SoundChipLog::Kind::Ay, 1'000'000, 1}};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    machine_->chip_logging = on;
    machine_->chip_log.clear();
    if (on) {
      machine_->chip_log.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return machine_->chip_log; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override {
    return static_cast<std::uint32_t>(machine_->last_frame_cycles());
  }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Ay) {
      return {};
    }
    std::vector<std::uint8_t> r;
    for (const int v : machine_->ay.registers()) {
      r.push_back(static_cast<std::uint8_t>(v));
    }
    return r;
  }

private:
  void say(const std::string& text) const {
    if (message_) {
      message_(text);
    }
  }

  // ---- the controller (CPCHawk's: only the controls the model has) ----

  void build_controller() {
    for (const char* b : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire1", "P1 Fire2", "P1 Fire3"}) {
      controller_def_.add_button(b, "J1");
    }
    for (const char* b : {"P2 Up", "P2 Down", "P2 Left", "P2 Right", "P2 Fire"}) {
      controller_def_.add_button(b, "J2");
    }
    if (model_ != Model::Gx4000) {
      for (const char* k : kKeyOrder) {
        if (k != nullptr && (model_ != Model::KcCompact || cpc::kc_compact_has_key(k))) {
          controller_def_.add_button(k, "Keyboard");
        }
      }
    }
    if (model_ == Model::Aleste520) {
      for (auto k = kAlesteLine.rbegin(); k != kAlesteLine.rend(); ++k) {
        controller_def_.add_button(*k, "Keyboard");
      }
      controller_def_.add_button(kAlesteLanguageKey, "Keyboard");
    }
    if (machine_->config().light_gun != cpc::LightGun::None) {
      axis_x_ = controller_def_.add_axis("Phazer X", {0, kPhazerAxisMax, kPhazerAxisMax / 2}, "Light Phazer");
      axis_y_ = controller_def_.add_axis("Phazer Y", {0, kPhazerAxisMax, kPhazerAxisMax / 2}, "Light Phazer");
      btn_trigger_ = controller_def_.add_button("Phazer Trigger", "Light Phazer");
    }
    if (machine_->config().amx_mouse) {
      mouse_axes_ = {controller_def_.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
                     controller_def_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
      mouse_buttons_ = {controller_def_.add_button("Mouse Left", "Mouse"),
                        controller_def_.add_button("Mouse Middle", "Mouse"),
                        controller_def_.add_button("Mouse Right", "Mouse")};
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    if (model_ != Model::Gx4000) {
      for (const char* t : kTapeControls) {
        tape_buttons_.push_back(controller_def_.add_button(t, "Datacorder"));
      }
    }
    if (has_disk_) {
      for (const char* d : {"Insert Next Disk", "Insert Previous Disk", "Get Disk Status"}) {
        disk_buttons_.push_back(controller_def_.add_button(d, "Amstrad Disk Drive"));
      }
      if (machine_->has_drive_b()) {
        for (const char* d : {"Drive B: Insert Next Disk", "Drive B: Insert Previous Disk", "Drive B: Eject"}) {
          disk_buttons_.push_back(controller_def_.add_button(d, "Amstrad Disk Drive"));
        }
      }
    }
    for (std::size_t i = 0; i < kMatrix.size(); ++i) {
      const auto b = controller_def_.find_button(kMatrix[i]);
      matrix_index_[i] = b ? static_cast<int>(*b) : -1;
    }
    for (std::size_t i = 0; i < kAlesteLine.size(); ++i) {
      const auto b = controller_def_.find_button(kAlesteLine[i]);
      aleste_index_[i] = b ? static_cast<int>(*b) : -1;
    }
    if (const auto b = controller_def_.find_button(kAlesteLanguageKey)) {
      aleste_language_index_ = static_cast<int>(*b);
    }
    for (std::size_t i = 0; i < 5; ++i) {
      p2_index_[i] = *controller_def_.find_button(std::array{"P2 Up", "P2 Down", "P2 Left", "P2 Right", "P2 Fire"}[i]);
    }
  }

  // Once a frame: the keys and joysticks into the matrix, the gun, and the machine's own controls on
  // the press (CPCHawk's PollInput).
  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const auto edge = [&](std::size_t button, std::size_t held) {
      const bool down = input.pressed(button);
      const bool fresh = down && !held_[held];
      held_[held] = down;
      return fresh;
    };
    if (edge(btn_power_, 0)) {
      m.hard_reset();
    }
    if (edge(btn_reset_, 1)) {
      m.soft_reset();
    }
    const bool gun = m.config().light_gun != cpc::LightGun::None;
    if (gun) {
      m.aim_light_gun(input.axis(axis_x_), input.axis(axis_y_), kPhazerAxisMax);
    } else {
      m.aim_light_gun(-1, -1, kPhazerAxisMax);
    }
    m.gun_trigger = gun && input.pressed(btn_trigger_);
    // the Trojan's trigger is wired to joystick fire (row 9 bit 4, P1 Fire1); the Magnum's is read through
    // the gun itself
    const bool trojan_fire = m.gun_trigger && m.config().light_gun == cpc::LightGun::Trojan;
    for (std::size_t i = 0; i < kMatrix.size(); ++i) {
      const int b = matrix_index_[i];
      m.key_status[i] = (b >= 0 && input.pressed(static_cast<std::size_t>(b))) || (trojan_fire && i == 9 * 8 + 4);
    }
    if (m.config().amx_mouse) {
      m.amx_mouse().move(input.axis(mouse_axes_[0]), input.axis(mouse_axes_[1]), input.pressed(mouse_buttons_[0]),
                         input.pressed(mouse_buttons_[1]), input.pressed(mouse_buttons_[2]));
    }
    if (model_ == Model::Aleste520) {
      for (std::size_t i = 0; i < kAlesteLine.size(); ++i) {
        m.key_status[kMatrix.size() + i] = input.pressed(static_cast<std::size_t>(aleste_index_[i]));
      }
      if (input.pressed(static_cast<std::size_t>(aleste_language_index_))) {
        m.key_status[kAlesteLanguagePlace] = true;
      }
    }
    // the second joystick is wired across the keyboard: 6, 5, R, T and G (on the GX4000 as well)
    constexpr std::array<std::size_t, 5> kP2Keys = {6 * 8 + 0, 6 * 8 + 1, 6 * 8 + 2, 6 * 8 + 3, 6 * 8 + 4};
    for (std::size_t i = 0; i < 5; ++i) {
      if (input.pressed(p2_index_[i])) {
        m.key_status[kP2Keys[i]] = true;
      }
    }
    // the datacorder
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      if (!edge(tape_buttons_[t], 2 + t)) {
        continue;
      }
      switch (t) {
      case 0: m.tape_play(); break;
      case 1: m.tape_stop(); break;
      case 2: m.deck.rewind(); break;
      case 3: m.deck.record(); break;  // RECORD with PLAY: what the CPC SAVEs goes onto the tape (decision 20)
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(*tape_slot_, *n);
        }
        break;
      case 6: m.deck.skip_block(true); break;
      case 7: m.deck.skip_block(false); break;
      default: break;  // Get Tape Status: nothing to do
      }
    }
    // the drives
    for (std::size_t d = 0; d < disk_buttons_.size(); ++d) {
      if (!edge(disk_buttons_[d], 11 + d)) {
        continue;
      }
      switch (d) {
      case 0:
      case 1:
        if (const auto n = disks_[0].neighbour(d == 0)) {
          select(drive_slot_[0], *n);
        }
        break;
      case 3:
      case 4:
        if (const auto n = disks_[1].neighbour(d == 3)) {
          select(drive_slot_[1], *n);
        }
        break;
      case 5: select(drive_slot_[1], std::nullopt); break;
      default: break;  // Get Disk Status
      }
    }
  }

  // ---- media ----

  void build_media_slots() {
    if (has_disk_) {
      drive_slot_[0] = media_slots_.size();
      media_slots_.push_back({"drive_a", "Drive A", {"dsk", "edsk", "ipf", "hfe", "scp", "mfi", "udi", "fdi", "raw", "hxcstream", "ctr", "td0", "bas", "bin"}});
      if (machine_->has_drive_b()) {
        drive_slot_[1] = media_slots_.size();
        media_slots_.push_back({"drive_b", "Drive B", {"dsk", "edsk", "ipf", "hfe", "scp", "mfi", "udi", "fdi", "raw", "hxcstream", "ctr", "td0", "bas"}});
      }
    }
    if (model_ != Model::Gx4000) {
      tape_slot_ = media_slots_.size();
      media_slots_.push_back({"tape", "Tape", {"cdt", "tzx", "csw", "wav"}});
    }
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"cpr", "bin"}});
    if (model_ != Model::Gx4000) {
      snapshot_slot_ = media_slots_.size();
      media_slots_.push_back({"snapshot", "Snapshot", {"sna"}, false});
      rom_slot_ = media_slots_.size();
      media_slots_.push_back({"rom", "Expansion ROM", {"rom"}, false});
    }
  }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) {
        return d;
      }
    }
    return -1;
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    const bool wide = machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value.disk : nullptr);
    // as the +3 does: say so when an 80-track disc turns a 3" drive into a 3.5" one, and when it goes back
    if (!machine_->drive_35(static_cast<int>(d)) && wide != drive_wide_[d]) {
      say(std::string("Drive ") + (d == 0 ? "A" : "B") +
          (wide ? ": an 80-track disc: the drive works as a 3.5\" drive while it is in" : " is the 3\" drive again"));
    }
    drive_wide_[d] = wide;
  }

  // ---- CartridgeInfo (the cartridge panel; the Plus and GX4000's port) ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const auto v = machine_->cartridge_view();
    if (v.banks == 0) {
      return std::nullopt;  // the GX4000's empty port
    }
    CartridgeInfo::Report r;
    const auto* e = carts_.current_entry();
    r.name = e != nullptr ? std::filesystem::path(e->name).stem().string() : std::string("System cartridge");
    r.type = e != nullptr ? "Plus cartridge (CPR)" : "The firmware, as Amstrad's own cartridge has it";
    const auto kb = v.bytes / 1024;
    r.rom = std::to_string(kb) + "K" + (v.banks > 1 ? ": " + std::to_string(v.banks) + " banks of 16K" : std::string());
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    const auto v = machine_->cartridge_view();
    CartridgeInfo::Live l;
    static constexpr const char* kPage[] = {"&0000", "&4000", "&8000", "&C000"};
    l.values.push_back({"Lower ROM", "Bank " + std::to_string(v.lower_bank)});
    l.values.push_back({"At", kPage[v.lower_slot & 3]});
    const int p = v.upper_position;
    l.values.push_back({"Upper ROM", p >= 128 && p < 160 ? "Bank " + std::to_string(p - 128)
                                     : p == 7          ? std::string("Bank 3 (7)")
                                                       : "Bank 1 (" + std::to_string(p) + ")"});
    l.lines.push_back({"Lower in", "The lower ROM is paged in", v.lower_paged});
    l.lines.push_back({"Upper in", "The upper ROM is paged in at &C000", v.upper_paged});
    return l;
  }

  // The cartridge port's medium. A new cartridge means a power cycle (it is the ROM); a state's
  // cartridge is put back as it was, the state restoring the rest.
  void load_cartridge(bool power_cycle) {
    in_port_ = carts_.current();
    if (const auto* e = carts_.current_entry()) {
      machine_->insert_cartridge(e->value);
    } else if (cpc::is_plus(model_)) {
      machine_->insert_cartridge(system_cartridge_);
    } else {
      machine_->remove_cartridge();
    }
    if (power_cycle) {
      machine_->hard_reset();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= media_slots_.size()) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (snapshot_slot_ && slot == *snapshot_slot_) {
      if (!devices::is_cpc_snapshot(image)) {
        throw std::runtime_error("not a CPC snapshot");
      }
      const auto s = devices::read_cpc_snapshot(image);
      machine_->hard_reset();
      machine_->apply_snapshot(s);
      say("Snapshot loaded: " + name);
      return 0;
    }
    if (rom_slot_ && slot == *rom_slot_) {
      if (!cpc::is_expansion_rom(image)) {
        throw std::runtime_error("not a CPC sideways ROM");
      }
      int at = -1;
      const auto rsx = cpc::expansion_rom_name(image);
      if (!machine_->fit_expansion_rom(std::move(image), at)) {
        throw std::runtime_error("every free upper ROM slot (1-6) is taken");
      }
      machine_->hard_reset();  // ROMs are fitted with the power off; the firmware finds them as it starts
      say("ROM " + rsx + " is in upper ROM slot " + std::to_string(at) + ": type |" + rsx);
      return 0;
    }
    if (tape_slot_ && slot == *tape_slot_) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = devices::read_tape(image);
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == cart_slot_) {
      if (cpc::amsdos_has_header(image)) {
        throw std::runtime_error("this is an AMSDOS file, not a cartridge: put it in drive A");
      }
      cpc::CartridgeBanks banks;
      try {
        banks = cpc::read_cartridge(image);
      } catch (const std::runtime_error& e) {
        throw std::runtime_error(e.what());
      }
      if (!cpc::is_plus(model_)) {
        say("A cartridge is for the 464 Plus, 6128 Plus or GX4000: it is mapped as the ROM here, but needs the "
            "ASIC those machines have.");
      }
      const auto index = carts_.add(std::move(name), hash, std::move(banks));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    const int d = drive_of(slot);
    if (d < 0) {
      throw std::out_of_range("no such media slot");
    }
    auto& queue = disks_[static_cast<std::size_t>(d)];
    std::vector<std::shared_ptr<devices::FluxDisk>> sides;
    std::string base = name;
    try {
      if (cpc::amsdos_has_header(image)) {
        // a file lifted off a disc goes back onto one, for AMSDOS to load the ordinary way
        say("AMSDOS file " + cpc::amsdos_name(image) + " is on a disc in drive " + (d == 0 ? "A" : "B") +
            ": type RUN\"" + cpc::amsdos_name(image));
        image = cpc::amsdos_to_disk(image);
      }
      // MSX-DOS's disks, sector by sector as a PC has them: for the Aleste
      constexpr std::size_t kMsxDosDisk = 737280;
      const bool msx_dos = model_ == Model::Aleste520 && image.size() == kMsxDosDisk && !devices::is_known_disk_image(image);
      if (!msx_dos && !devices::is_known_disk_image(image)) {
        throw std::runtime_error(name + " is not a disc image the CPC reads");
      }
      auto flux = msx_dos ? devices::flux_from_raw_sectors(image, devices::DiskGeometry{80, 2, 9, 512, 1, 84})
                          : devices::load_disk_image(image);
      if (flux.sides() > 1 && flux.cylinders() <= 42 && !machine_->drive_35(d)) {
        // a 3" drive has one head: each side of a double-sided 3" image is a disc of its own (a 3.5"
        // drive reads both)
        sides.push_back(std::make_shared<devices::FluxDisk>(flux.extract_side(0)));
        sides.push_back(std::make_shared<devices::FluxDisk>(flux.extract_side(1)));
      } else {
        sides.push_back(std::make_shared<devices::FluxDisk>(std::move(flux)));
      }
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto file = std::make_shared<const std::vector<std::uint8_t>>(std::move(image));
    std::size_t first = 0;
    if (sides.size() == 2) {
      first = queue.add(base + " (side A)", hash, {sides[0], file});
      queue.add(base + " (side B)", hash ^ 0x5B5B5B5B5B5B5B5Bull, {sides[1], file});
    } else {
      first = queue.add(std::move(base), hash, {sides[0], file});
    }
    if (!queue.current()) {
      select(slot, first);
    }
    return first;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (tape_slot_ && slot == *tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (slot == cart_slot_) {
      carts_.set_current(index);
      load_cartridge(true);
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(static_cast<std::size_t>(d));
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (tape_slot_ && slot == *tape_slot_) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
      return;
    }
    if (slot == cart_slot_) {
      if (carts_.current() == index) {
        select(slot, std::nullopt);
      }
      carts_.remove(index);
      in_port_ = carts_.current();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      auto& q = disks_[static_cast<std::size_t>(d)];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
    }
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value.disk->write_protected) : std::nullopt;
  }
  // A disk the machine wrote to, back as a file (decision 20): its own format, or an Extended DSK.
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (tape_slot_ && slot == *tape_slot_) {
      // the tape in the deck, recorded on: its whole signal as a CSW
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    const auto* q = d >= 0 ? &disks_[static_cast<std::size_t>(d)] : nullptr;
    if (q == nullptr || index >= q->entries().size()) {
      return std::nullopt;
    }
    const auto& e = q->entries()[index];
    if (!e.value.disk || !e.value.disk->has_writes()) {
      return std::nullopt;
    }
    return devices::write_disk_image(*e.value.disk, e.name, "dsk");
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value.disk->write_protected = on;
    return true;
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (tape_slot_ && slot == *tape_slot_) {
      return tapes_.names();
    }
    if (slot == cart_slot_) {
      return carts_.names();
    }
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    return {};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (tape_slot_ && slot == *tape_slot_) {
      return tapes_.current();
    }
    if (slot == cart_slot_) {
      return carts_.current();
    }
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    return std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (!tape_slot_ || slot != *tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return tape_slot_ && slot == *tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (drive_of(slot) < 0) {
      return std::nullopt;
    }
    return devices::merge_flux_streams(files);
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return *tape_slot_; }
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

  [[nodiscard]] std::string loader() const override {
    return devices::tape_protection_name(devices::detect_tape_protection(machine_->deck.blocks()));
  }

  // The tape as programs and blocks, for the tape panel. Blocks in the firmware's format are read as it
  // writes them: a sync byte (&2C a header, &16 data), then 256-byte segments each with a CRC-16
  // (CCITT, inverted, high byte first). A header names the file and gives its block number, type,
  // length and address. Protected tapes reuse the shape with their own contents: their fields are
  // shown only when they make sense.
  [[nodiscard]] std::vector<TapeDeckStatus::Block> block_details() const override {
    std::vector<TapeDeckStatus::Block> out;
    const auto& deck = machine_->deck;
    const auto& blocks = deck.blocks();
    int program = -1;
    std::string program_name;
    std::string last_file;
    int pending_length = -1, pending_address = -1;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const auto& b = blocks[i];
      const auto& data = b.data;
      TapeDeckStatus::Block d;
      d.type = devices::tape_block_type_name(b.type);
      d.title = d.type;
      const int segments = data.size() >= 259 ? static_cast<int>((data.size() - 1) / 258) : 0;
      if (segments > 0 && (data[0] == 0x2C || data[0] == 0x16)) {
        bool ok = true;
        for (int seg = 0; seg < segments; ++seg) {
          const std::size_t at = 1 + static_cast<std::size_t>(seg) * 258;
          std::uint16_t crc = 0xFFFF;
          for (std::size_t k = 0; k < 256; ++k) {
            crc = static_cast<std::uint16_t>(crc ^ (data[at + k] << 8));
            for (int bit = 0; bit < 8; ++bit) {
              crc = (crc & 0x8000) != 0 ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021) : static_cast<std::uint16_t>(crc << 1);
            }
          }
          crc = static_cast<std::uint16_t>(~crc);
          ok = ok && crc == static_cast<std::uint16_t>(data[at + 256] << 8 | data[at + 257]);
        }
        d.checksum_ok = ok;
        if (data[0] == 0x2C) {
          const std::uint8_t* h = data.data() + 1;
          std::string name;
          for (int k = 0; k < 16 && h[k] != 0; ++k) {
            name += h[k] >= 0x20 && h[k] < 0x7F ? static_cast<char>(h[k]) : '?';
          }
          while (!name.empty() && name.back() == ' ') {
            name.pop_back();
          }
          if (name.empty()) {
            name = "(no name)";
          }
          const int block_no = h[16];
          const bool plausible = block_no >= 1 && (h[17] == 0 || h[17] == 0xFF) && (h[23] == 0 || h[23] == 0xFF);
          d.title = "Header: " + name;
          if (plausible) {
            static constexpr const char* kTypes[] = {"BASIC", "Protected BASIC", "Binary", "Protected binary",
                                                     "Screen", "Protected screen", "ASCII", "Protected ASCII"};
            const int type = h[18];
            const int length = h[19] | h[20] << 8;
            const int address = h[21] | h[22] << 8;
            d.title += ", block " + std::to_string(block_no);
            d.fields.emplace_back("File type", (type >> 1 & 7) < 8 ? kTypes[(type >> 1) & 7] : "?");
            d.fields.emplace_back("Block length", std::to_string(length) + " bytes");
            char buf[16];
            std::snprintf(buf, sizeof buf, "&%04X", address);
            d.fields.emplace_back("Load address", buf);
            if (h[23] == 0xFF) {
              const int exec = h[26] | h[27] << 8;
              std::snprintf(buf, sizeof buf, "&%04X", exec);
              d.fields.emplace_back("Execution address", buf);
              d.fields.emplace_back("File length", std::to_string(h[24] | h[25] << 8) + " bytes");
            }
            if (h[17] == 0xFF) {
              d.fields.emplace_back("Last block", "Yes");
            }
            pending_length = length;
            pending_address = address;
            // a new program: the first block of a file with a new name
            if (block_no == 1 || name != last_file) {
              d.starts_program = name != last_file || block_no == 1;
            }
          } else {
            pending_length = pending_address = -1;
            d.starts_program = name != last_file;
          }
          if (d.starts_program) {
            program_name = name;
          }
          last_file = name;
        } else {
          const int bytes = pending_length >= 0 ? pending_length : segments * 256;
          d.title = "Data, " + std::to_string(bytes) + " bytes";
          d.screen = pending_address == 0xC000 && pending_length == 0x4000;
          pending_length = pending_address = -1;
        }
      } else if (!data.empty()) {
        d.title = d.type + ", " + std::to_string(data.size()) + " bytes";
      } else {
        for (const auto& [kind, value] : b.info) {
          if (kind != devices::TapeInfo::BlockId) {
            d.title += " - " + value;
            break;
          }
        }
      }
      if (b.type == devices::TapeBlockType::GroupStart) {
        program_name = "Group";
        for (const auto& [kind, value] : b.info) {
          if (kind != devices::TapeInfo::BlockId) {
            program_name = value;
          }
        }
        d.starts_program = true;
      }
      if (program < 0 && !d.starts_program) {
        program_name = "Start of tape";
        d.starts_program = true;
      }
      if (d.starts_program) {
        ++program;
      }
      d.program = program;
      d.program_name = program_name;
      for (const auto& [kind, value] : b.info) {
        if (kind != devices::TapeInfo::BlockId) {
          d.fields.emplace_back(devices::tape_info_name(kind), value);
        }
      }
      const bool pause_listed =
          std::ranges::any_of(d.fields, [](const auto& f) { return f.first.find("Pause") != std::string::npos; });
      if (b.pause_ms > 0 && !pause_listed) {
        d.fields.emplace_back("Pause after", std::to_string(b.pause_ms) + " ms");
      }
      d.start_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i))) / 3'500'000.0;
      d.length_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i) + 1) -
                                             deck.block_start_tstates(static_cast<int>(i))) /
                         3'500'000.0;
      out.push_back(std::move(d));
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
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  // ---- DriveActivity, DriveLight and DiskInfo: the 3" drives (3.5" for a wide disc) ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < 2; ++d) {
      const auto* drive = machine_->drive(d);
      if (drive == nullptr) {
        continue;
      }
      DriveActivity::Drive a;
      const bool three_inch = drive->profile().track_to_track_ms == devices::FloppyDriveProfile::kEme150.track_to_track_ms;
      a.kind = model_ == Model::KcCompact ? "5.25inch" : three_inch ? "3inch" : "3.5inch";
      a.motor = drive->motor_on;
      a.disk = drive->disk != nullptr;
      a.steps = drive->steps_taken;
      a.step_ms = three_inch ? 12 : 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] bool light_on() const override {
    return machine_->deck.playing() || machine_->fdc_active() ||
           (machine_->m4() != nullptr && machine_->m4()->active(machine_->frame_count));
  }
  // what the light is showing: the tape while it plays (a 6128 has a drive, but no disc need be in it)
  [[nodiscard]] std::string light_label() const override {
    const bool disc = machine_->fdc_active() || (machine_->m4() != nullptr && machine_->m4()->active(machine_->frame_count));
    return disc || (has_disk_ && !machine_->deck.playing()) ? "Disc" : "Tape";
  }

  [[nodiscard]] int disk_drives() const override { return machine_->has_drive_b() ? 2 : 1; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto* d = machine_->drive(drive);
    return d != nullptr ? DiskInfo::Live{d->current_cylinder(), d->motor_on} : DiskInfo::Live{};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const auto* fd = machine_->drive(drive);
    const devices::FluxDisk* disk = fd != nullptr ? fd->disk.get() : nullptr;
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();  // (re-read once the machine has written to it)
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
    return model_ == Model::KcCompact   ? cpc::kc_compact_keyboard_rows()
           : model_ == Model::Aleste520 ? cpc::aleste_keyboard_rows()
                                        : cpc::keyboard_rows(keyboard_style().shape, spanish_);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {model_ == Model::Cpc464 ? "cpc464" : model_ == Model::Cpc664 ? "cpc664"
            : model_ == Model::KcCompact ? "kccompact" : model_ == Model::Aleste520 ? "aleste" : "cpc"};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    using C = cpc::Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},           {"F", c.Regs[C::F], 8},           {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},      {"DE", r16(C::E, C::D), 16},      {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},  {"IY", r16(C::Iyl, C::Iyh), 16},  {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},  {"I", c.Regs[C::I], 8},           {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16}, {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16}, {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8}, {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    using C = cpc::Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    if (name == "A") { c.Regs[C::A] = v8; return true; }
    if (name == "F") { c.Regs[C::F] = v8; return true; }
    if (name == "AF") { c.set_reg16(C::F, C::A, v16); return true; }
    if (name == "BC") { c.set_reg16(C::C, C::B, v16); return true; }
    if (name == "DE") { c.set_reg16(C::E, C::D, v16); return true; }
    if (name == "HL") { c.set_reg16(C::L, C::H, v16); return true; }
    if (name == "IX") { c.set_reg16(C::Ixl, C::Ixh, v16); return true; }
    if (name == "IY") { c.set_reg16(C::Iyl, C::Iyh, v16); return true; }
    if (name == "SP") { c.set_reg16(C::SPl, C::SPh, v16); return true; }
    if (name == "PC") { c.set_reg16(C::PCl, C::PCh, v16); return true; }
    if (name == "I") { c.Regs[C::I] = v8; return true; }
    if (name == "R") { c.Regs[C::R] = v8; return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->cpu.TotalExecutedCycles);
  }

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
    machine_->port_write_hook = std::move(hook);
    return true;
  }
  // The CPU's data reads and writes (not its opcode fetches): the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    machine_->mem_access_hook = std::move(hook);
    return true;
  }
  // The CPU has one callback before each instruction; the trace and the hooks share it.
  void hook_cpu() {
    auto& cpu = machine_->cpu;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu.TraceCallback = nullptr;
      return;
    }
    cpu.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto& c = machine_->cpu;
      const auto pc = c.reg16(cpc::Cpu::PCl, cpc::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(c)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, c.reg16(cpc::Cpu::SPl, cpc::Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  // The CPU's view of memory, without side effects.
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(machine_->ram_);
      domain_ptrs_ = {&ram_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // the machine
  std::unique_ptr<cpc::Machine> machine_;
  Model model_ = Model::Cpc6128;
  bool spanish_ = false; // the 464 or 472 with the Spanish keyboard
  bool has_disk_ = false;
  MessageSink message_;
  cpc::CartridgeBanks system_cartridge_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  // the controller
  ControllerDefinition controller_def_;
  std::array<int, 80> matrix_index_{};
  std::array<int, 8> aleste_index_{};
  int aleste_language_index_ = -1;
  std::array<std::size_t, 5> p2_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0, btn_trigger_ = 0, axis_x_ = 0, axis_y_ = 0;
  std::array<std::size_t, 2> mouse_axes_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  std::vector<std::size_t> tape_buttons_, disk_buttons_;
  std::array<bool, 17> held_{};  // power, reset, 9 tape, 6 disk

  // the media
  std::vector<MediaSlot> media_slots_;
  std::optional<std::size_t> tape_slot_, snapshot_slot_, rom_slot_;
  std::size_t cart_slot_ = 0;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::array<MediaQueue<DiskEntry>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  std::array<bool, 2> drive_wide_{};  // a drive working as a 3.5" one for the disc in it (for the message)
  MediaQueue<cpc::CartridgeBanks> carts_;
  std::optional<std::size_t> in_port_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class AmstradCpcFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "amstradcpc",
        "AmstradCPC",
        "Amstrad CPC",
        "Amstrad CPC",
        "Vitrine contributors",
        "The CPC 464, 472, 664 and 6128, the 464 Plus and 6128 Plus, the GX4000, the KC compact and "
        "the Aleste 520EX.",
        "Amstrad",
        1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Motorola 6845 CRTC, Amstrad gate array", "General Instrument AY-3-8912", "64K",
         "cassette"},
        {"CPC664", "", "", "", "", "3-inch disk (NEC uPD765A), cassette"},
        {"CPC6128", "", "", "", "128K", "3-inch disk (NEC uPD765A), cassette"},
        {"CPC464Plus", "", "Amstrad ASIC (6845 CRTC)", "", "", "cassette, cartridge"},
        {"CPC6128Plus", "", "Amstrad ASIC (6845 CRTC)", "", "128K", "3-inch disk (NEC uPD765A), cartridge"},
        {"GX4000", "", "Amstrad ASIC (6845 CRTC)", "", "", "cartridge"},
        {"KCCompact", "Mikroelektronik Erfurt U880A (Z80), 4 MHz", "Hitachi HD6845 CRTC, TTL logic, U82536 (Z8536 CIO)", "", "",
         "cassette, 5.25-inch disk (floppy unit)"},
        {"Aleste520EX", "Zilog Z80A, 4 MHz (3.33 MHz in its own screen modes)", "Motorola 6845 CRTC, TTL logic",
         "General Instrument AY-3-8910", "512K", "3.5-inch disk (Intel 8272), cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"cpc.os464",
         "CPC 464 OS ROM",
         true,
         {{"475c8080065a7aa9984daca0415a3d70a5305be2", 16384, "OS 464", S::Ideal}}},
        {"cpc.os464_es",
         "Spanish CPC 464 OS ROM (also the CPC 472's)",
         false,
         {{"6a0ca5ba328976d7e855a39ffb2aab293f1101dd", 16384, "OS 464, Spanish", S::Ideal}}},
        {"cpc.basic10",
         "Locomotive BASIC 1.0 ROM",
         true,
         {{"0e414c79f7d4458c68ddc0fc2fec96b0045fda88", 16384, "BASIC 1.0", S::Ideal}}},
        {"cpc.os664",
         "CPC 664 OS ROM",
         true,
         {{"285cfd583b69b4a50cd1bf2d0ce2a2eb2e5863ec", 16384, "OS 664", S::Ideal}}},
        {"cpc.basic664",
         "CPC 664 BASIC ROM",
         true,
         {{"471b8068f29e6e9c43723864e220c0b0387f5cbe", 16384, "BASIC 1.1 (664)", S::Ideal}}},
        {"cpc.os6128",
         "CPC 6128 OS ROM",
         true,
         {{"732ac62865052d7526a0a1a93f5beb66fa18f67d", 16384, "OS 6128", S::Ideal}}},
        {"cpc.basic11",
         "Locomotive BASIC 1.1 ROM",
         true,
         {{"d7d03755099d0aff501fa5fffc9c0b14c0825448", 16384, "BASIC 1.1", S::Ideal}}},
        {"cpc.amsdos",
         "AMSDOS ROM",
         true,
         {{"39102c8e9cb55fcc0b9b62098780ed4a3cb6a4bb", 16384, "AMSDOS 0.5", S::Ideal}}},
        {"cpc.kccompact_os",
         "KC compact operating system ROM",
         false,
         {{"f828045e98e767f737fd93df0af03917f936ad08", 16384, "KC compact OS", S::Ideal}}},
        {"cpc.kccompact_colour",
         "KC compact colour ROM (farben)",
         false,
         {{"2f229ac9f62d56973139dad9992c208421bc0f51", 2048, "KC compact colours", S::Ideal}}},
        {"cpc.aleste",
         "Aleste 520EX ROM (OS, BASIC, AMSDOS and the MSX-DOS loader)",
         false,
         {{"ad5827582cb19eaaae1b76e67df62d96da6ad96b", 65536, "Aleste 520EX", S::Ideal}}},
        {"cpc.aleste_colour",
         "Aleste 520EX colour PROM (RFCOLDAT)",
         false,
         {{"2f4c51fcfaacb8deed68f6ae9388b870bc962cef", 2048, "RFCOLDAT", S::Ideal}}},
        {"cpc.m4rom",
         "M4 Board ROM",
         false,
         {{"05f9447d307ab17eae9e2100f91c36b0c9560d4b", 16384, "M4ROM 2.0.6", S::Ideal}}},
        {"cpc.sp0256al2",
         "SP0256-AL2 speech ROM",
         false,
         {{"e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc", 2048, "SP0256-AL2", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AmstradCpc>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"crtc_type"}; }
  // The models as they came, and the additions most owners made (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"cpc464", "CPC 464", "The 464 with its built-in cassette deck and 64K.", {{"machine", s("CPC464")}}},
        {"cpc464-phaser",
         "CPC 464 with the Magnum Light Phaser",
         "The 464 with Amstrad's light gun, as sold in the Light Phaser pack.",
         {{"machine", s("CPC464")}, {"light_gun", s("MagnumLightPhaser")}}},
        {"cpc464-spanish",
         "CPC 464 (Spanish)",
         "The 464 as sold in Spain later on, with an \u00D1 key and the letters of Spanish.",
         {{"machine", s("CPC464Spanish")}}},
        {"cpc472",
         "CPC 472",
         "Spain's 464 of 1985 with a British keyboard: it has BASIC 1.1, and 8K more that nothing can reach.",
         {{"machine", s("CPC472")}}},
        {"cpc472-spanish",
         "CPC 472 (Spanish keyboard)",
         "The later CPC 472, with an \u00D1 key and BASIC 1.0.",
         {{"machine", s("CPC472Spanish")}}},
        {"cpc664", "CPC 664", "The 664 with its 3-inch drive and 64K.", {{"machine", s("CPC664")}}},
        {"cpc6128", "CPC 6128", "The 6128 with its 3-inch drive and 128K.", {{"machine", s("CPC6128")}}},
        {"cpc6128-fd1",
         "CPC 6128 with the FD-1",
         "The 6128 with Amstrad's FD-1 second 3-inch drive as drive B.",
         {{"machine", s("CPC6128")}, {"second_drive", SettingValue(true)}}},
        {"cpc6128-576k",
         "CPC 6128 with 576K",
         "The 6128 with a memory expansion to 576K, as RAM disks and big programs used.",
         {{"machine", s("CPC6128")}, {"memory_expansion", s("Expanded576K")}}},
        {"cpc6128-m4",
         "CPC 6128 with the M4 Board",
         "The 6128 with the modern M4 Board (files from an SD card).",
         {{"machine", s("CPC6128")}, {"m4_board", SettingValue(true)}}},
        {"cpc464plus",
         "464 Plus",
         "The 464 Plus with its cartridge slot and cassette deck.",
         {{"machine", s("CPC464Plus")}}},
        {"cpc6128plus",
         "6128 Plus",
         "The 6128 Plus with its cartridge slot and 3-inch drive.",
         {{"machine", s("CPC6128Plus")}}},
        {"gx4000",
         "GX4000",
         "Amstrad's console: the Plus range's cartridges, no keyboard.",
         {{"machine", s("GX4000")}}},
        {"kccompact",
         "KC compact",
         "The GDR's CPC of 1989, with a cassette recorder and 64K.",
         {{"machine", s("KCCompact")}, {"kc_disk_unit", SettingValue(false)}}},
        {"kccompact-floppy",
         "KC compact with its floppy unit",
         "The KC compact with its floppy unit: a 5.25-inch drive and 64K more memory.",
         {{"machine", s("KCCompact")}, {"kc_disk_unit", SettingValue(true)}}},
        {"aleste",
         "Aleste 520EX",
         "Patisonic's CPC 6128 of 1993, from Omsk: 512K, two finer screen modes, MSX-DOS and a 3.5-inch drive. "
         "Hold SHIFT as it starts for BASIC.",
         {{"machine", s("Aleste520EX")}}},
    };
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the CPC's keys sit, on a UK PC keyboard; the function keypad on the numeric keypad
    std::map<std::string, std::string> b{
        {"Key PF1", "F1"},
        {"Key PF2", "F2"},
        {"Key PF3", "F3"},
        {"Key PF4", "F4"},
        {"Key PF5", "F5"},
        {"Key HELP", "Page Up"},
        {"Key RUSLAT", "Page Down"},
        {"Key ESC", "Escape"},
        {"Key Dash", "-"},
        {"Key Hat", "="},
        {"Key CLR", "Delete"},
        {"Key DEL", "Backspace"},
        {"Key TAB", "Tab"},
        {"Key @", "["},
        {"Key LeftBracket", "]"},
        {"Key RETURN", "Return"},
        {"Key CAPSLOCK", "CapsLock"},
        {"Key Colon", ";"},
        {"Key SemiColon", "'"},
        {"Key RightBracket", "#"},
        {"Key SHIFT", "Left Shift, Right Shift"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key ForwardSlash", "/"},
        {"Key BackSlash", "\\"},
        {"Key SPACE", "Space"},
        {"Key CONTROL", "Left Ctrl, Right Ctrl"},
        {"Key COPY", "Left Alt, Right Alt"},
        {"Key CURUP", "Up"},
        {"Key CURDOWN", "Down"},
        {"Key CURLEFT", "Left"},
        {"Key CURRIGHT", "Right"},
        {"Key FDOT", "Keypad ."},
        {"Key ENTER", "Keypad Enter"},
        {"Phazer Trigger", "Mouse Left"},
        {"Mouse Left", "Mouse Left"},
        {"Mouse Middle", "Mouse Middle"},
        {"Mouse Right", "Mouse Right"},
        {"Key INS", "Insert"},
        {"Key HARDSIGN", "`"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key F") + c] = std::string("Keypad ") + c;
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
    }
    b["P1 Fire1"] = "Pad1 A";
    b["P1 Fire2"] = "Pad1 B";
    b["P1 Fire3"] = "Pad1 X";
    b["P2 Fire"] = "Pad2 A";
    return b;
  }
};

} // namespace

const emu::CoreFactory& amstradcpc_factory() {
  static const AmstradCpcFactory factory;
  return factory;
}

} // namespace vitrine::cores
