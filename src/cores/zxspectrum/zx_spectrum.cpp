// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/ (ZXSpectrum.cs, ZXSpectrum.Controllers.cs,
//               ZXSpectrum.ISettable.cs, ZXSpectrum.IEmulator.cs, ZXSpectrum.IStatable.cs, ZXSpectrum.IMemoryDomains.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/zx_spectrum.h"

#include "common/hash.h"
#include "cores/zxspectrum/hardware/disk_controllers.h"
#include "cores/zxspectrum/hardware/keyboards.h"
#include "cores/zxspectrum/machine/elwro.h"
#include "cores/zxspectrum/machine/cobra.h"
#include "cores/zxspectrum/machine/hc.h"
#include "cores/zxspectrum/machine/hobbit.h"
#include "cores/zxspectrum/machine/pevm_byte.h"
#include "cores/zxspectrum/machine/profi.h"
#include "cores/zxspectrum/machine/spectrum_base.h"
#include "cores/zxspectrum/media/mdr_catalogue.h"
#include "cores/zxspectrum/media/rzx.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/analysis/tape_protection.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <stdexcept>
#include <string>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using zx::MachineType;

struct ModelInfo {
  const char* value;  // ZXHawk's MachineType name, kept for movie and settings compatibility
  const char* label;
  MachineType type;
  const char* firmware;
};

constexpr std::array<ModelInfo, 32> kModels{{
    {"ZXSpectrum16", "ZX Spectrum 16K", MachineType::ZX16, "zx.rom48"},
    {"ZXSpectrum48", "ZX Spectrum 48K / 48K+", MachineType::ZX48, "zx.rom48"},
    {"ZXSpectrum128", "ZX Spectrum 128", MachineType::ZX128, "zx.rom128"},
    {"ZXSpectrum128Plus2", "ZX Spectrum +2", MachineType::ZX128Plus2, "zx.romplus2"},
    {"ZXSpectrum128Plus2a", "ZX Spectrum +2A", MachineType::ZX128Plus2a, "zx.romplus2a"},
    {"ZXSpectrum128Plus3", "ZX Spectrum +3", MachineType::ZX128Plus3, "zx.romplus2a"},
    {"Pentagon128", "Pentagon 128", MachineType::Pentagon128, "zx.rompentagon"},
    {"Scorpion256", "Scorpion ZS-256", MachineType::Scorpion256, "zx.romscorpion"},
    {"TimexTC2048", "Timex Computer 2048", MachineType::TimexTC2048, "zx.romtc2048"},
    {"TimexTC2068", "Timex Computer 2068", MachineType::TimexTC2068, "zx.romts2068home"},
    {"TimexTS2068", "Timex Sinclair 2068", MachineType::TimexTS2068, "zx.romts2068home"},
    {"MicrodigitalTK90X", "Microdigital TK90X", MachineType::TK90X, "zx.romtk90x"},
    {"MicrodigitalTK95", "Microdigital TK95", MachineType::TK95, "zx.romtk95"},
    {"InvesSpectrumPlus", "Inves Spectrum+", MachineType::InvesPlus, "zx.rominves"},
    {"DidaktikGama", "Didaktik Gama", MachineType::DidaktikGama, "zx.romdidaktikgama"},
    {"DidaktikM", "Didaktik M", MachineType::DidaktikM, "zx.romdidaktikm"},
    {"DidaktikKompakt", "Didaktik Kompakt", MachineType::DidaktikKompakt, "zx.romdidaktikkompakt"},
    {"Hobbit", "InterCompex Hobbit", MachineType::Hobbit, "zx.romhobbit"},
    {"AtmTurbo1", "ATM Turbo", MachineType::AtmTurbo1, "zx.romatm1"},
    {"AtmTurbo2", "ATM Turbo 2", MachineType::AtmTurbo2, "zx.romatm2"},
    {"AtmTurbo2Plus", "ATM Turbo 2+", MachineType::AtmTurbo2Plus, "zx.romatm2plus"},
    {"Elwro800Junior", "Elwro 800 Junior", MachineType::Elwro800, "zx.romelwro800"},
    {"HC85", "ICE Felix HC-85", MachineType::HC85, "zx.romhc85"},
    {"HC90", "ICE Felix HC-90", MachineType::HC90, "zx.romhc90"},
    {"HC91", "ICE Felix HC-91", MachineType::HC91, "zx.romhc91"},
    {"HC2000", "ICE Felix HC-2000", MachineType::HC2000, "zx.romhc2000"},
    {"Cobra", "CoBra", MachineType::Cobra, "zx.cobraboot"},
    {"Byte", "PEVM Byte", MachineType::PevmByte, "zx.rombyte"},
    {"Leningrad", "Leningrad", MachineType::Leningrad, "zx.rom48"},
    {"Kay1024", "KAY-1024", MachineType::Kay1024, "zx.romkay1024"},
    {"Profi", "Profi", MachineType::Profi, "zx.romprofi"},
    {"HC128", "ICE Felix HC-91+", MachineType::HC128, "zx.romhc128"},
}};

const ModelInfo& model_info(const std::string& value) {
  for (const auto& m : kModels) {
    if (value == m.value) {
      return m;
    }
  }
  throw std::invalid_argument("unknown Spectrum model " + value);
}

// Timex's 2068s, with the cartridge connector, the EXROM and an AY of their own.
constexpr bool is_timex_2068(MachineType t) { return t == MachineType::TimexTC2068 || t == MachineType::TimexTS2068; }

// The models with a Beta 128 disk interface and TR-DOS.
constexpr bool is_beta(MachineType t) {
  return t == MachineType::Pentagon128 || t == MachineType::Scorpion256 || t == MachineType::Kay1024 || t == MachineType::Profi ||
         t == MachineType::Hobbit || zx::is_atm(t);
}
// An ATM Turbo with the memory manager, the character generator, the IDE interface and the PC's keyboard.
constexpr bool is_atm2(MachineType t) { return t == MachineType::AtmTurbo2 || t == MachineType::AtmTurbo2Plus; }
// (or a Beta 128 interface fitted to a 48K, 128 or +2)
// The MGT interfaces fit the 48K, 128 and grey +2 (docs/plusd.md, docs/disciple.md); the +2A/+3's
// changed expansion port needs Datel's Fixer board, which isn't modelled.
bool takes_mgt_interface(MachineType t) {
  return t == MachineType::ZX48 || t == MachineType::ZX128 || t == MachineType::ZX128Plus2;
}

// The disk interface chosen, as far as the machine takes it. Didaktik's own drives fit its Gama and M too.
bool takes_disk_interface(const std::string& kind, MachineType t) {
  return takes_mgt_interface(t) ||
         ((t == MachineType::DidaktikGama || zx::is_didaktik_m(t)) && kind.starts_with("Didaktik80"));
}

// The disk interface fitted: the setting's where the machine takes it, or a Kompakt's own.
std::string disk_interface_of(const SettingsValues& sync) {
  const auto type = model_info(sync.get_string("machine")).type;
  const auto& chosen = sync.get_string("disk_interface");
  if (chosen != "None" && takes_disk_interface(chosen, type)) {
    return chosen;
  }
  return type == MachineType::DidaktikKompakt ? "Didaktik80" : "None";
}

// The Interface 1 fits the machines with the original expansion port and ROM (not the +2A's and +3's).
bool takes_interface1(MachineType t) { return t == MachineType::ZX16 || takes_mgt_interface(t); }

// The Multiface One and 128 fit the machines with the original expansion port; the Multiface 3 the +2A and +3.
bool takes_multiface(const std::string& kind, MachineType t) {
  if (kind == "One" || kind == "M128") {
    return takes_interface1(t);
  }
  return kind == "M3" && (t == MachineType::ZX128Plus2a || t == MachineType::ZX128Plus3);
}

// ICE Felix's disk interface: an HC-2000's own, and an option for the others.
bool has_hc_interface(const SettingsValues& sync) {
  const auto type = model_info(sync.get_string("machine")).type;
  return type == MachineType::HC2000 || (zx::is_hc(type) && sync.get_bool("hc_interface"));
}

std::vector<SettingOption> joystick_options() {
  return {{"NULL", "None"},
          {"Kempston", "Kempston"},
          {"SinclairLEFT", "Sinclair 1 (keys 1-5)"},
          {"SinclairRIGHT", "Sinclair 2 (keys 6-0)"},
          {"Cursor", "Cursor (keys 5-8, 0)"},
          {"Fuller", "Fuller (port &7F)"},
          {"TimexLEFT", "Timex 2068, left port"},
          {"TimexRIGHT", "Timex 2068, right port"}};
}

zx::JoystickType joystick_type(const std::string& v) {
  if (v == "Kempston") {
    return zx::JoystickType::Kempston;
  }
  if (v == "SinclairLEFT") {
    return zx::JoystickType::SinclairLeft;
  }
  if (v == "SinclairRIGHT") {
    return zx::JoystickType::SinclairRight;
  }
  if (v == "Cursor") {
    return zx::JoystickType::Cursor;
  }
  if (v == "Fuller") {
    return zx::JoystickType::Fuller;
  }
  if (v == "TimexLEFT") {
    return zx::JoystickType::TimexLeft;
  }
  if (v == "TimexRIGHT") {
    return zx::JoystickType::TimexRight;
  }
  return zx::JoystickType::Null;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    std::vector<SettingOption> models;
    for (const auto& m : kModels) {
      models.push_back({m.value, m.label});
    }
    s.add_enum("machine", "Spectrum model", "The model of Spectrum to emulate.", "ZXSpectrum48", models);
    s.add_enum("border", "Border type", "How much of the border to show.", "Full",
               {{"Full", "Full"}, {"Medium", "Medium"}, {"Small", "Small"}, {"None", "None"}, {"Widescreen", "Widescreen (no top or bottom)"}});
    s.add_enum("joystick1", "Joystick 1", "The joystick on P1's controls. Each joystick type should be used once.", "Kempston",
               joystick_options());
    s.add_enum("joystick2", "Joystick 2", "The joystick on P2's controls.", "SinclairLEFT", joystick_options());
    s.add_enum("joystick3", "Joystick 3", "The joystick on P3's controls.", "SinclairRIGHT", joystick_options());
    s.add_bool("auto_load_tape", "Auto-load/stop tape",
               "Start the tape when the machine is seen loading, and stop it when it stops.", true);
    s.add_enum("pentagon_drive", "Beta 128 disk drive",
               "The Beta 128 drive on the Pentagon and the Scorpion, and on the Beta 128 interface (Disk interface). "
               "Both spin at 300 rpm; this changes spin-up and stepping.",
               "Drive35Inch",
               {{"Drive35Inch", "3.5\""}, {"Drive525Inch", "5.25\""}});
    s.add_enum("plus3_drive", "+3 disk drive",
               "The +3's drive A: its own 3\" drive (one side, 40 tracks), or the common 3.5\" fitting (two sides, "
               "80 tracks), which takes disks too big for a 3\" side.",
               "Drive3Inch", {{"Drive3Inch", "3\" (original)"}, {"Drive35Inch", "3.5\" (80 tracks, two sides)"}});
    s.add_enum("disk_interface", "Disk interface",
               "A disk interface on the expansion port, on the 48K, 128 and +2: MGT's +D (G+DOS) or DISCiPLE "
               "(GDOS), with two 3.5\" drives, a printer port and a snapshot button. Each needs its ROM "
               "(Firmware). Boot the interface's system tape or disk to load its DOS. With UNI-DOS: S.D. "
               "Software's replacement ROM (1990), which boots UNI-DOS, a DOS with subdirectories, from its disk. "
               "Or Technology Research's Beta 128 with TR-DOS (its ROM is the Pentagon's TR-DOS): RANDOMIZE USR "
               "15616 starts TR-DOS, for TRD and SCL disks. Or Opus Supplies' Opus Discovery (1985): two 3.5\" drives "
               "with the Interface 1's commands (LOAD *\"m\";1;\"name\", CAT 1), for OPD disks. Or Didaktik "
               "Skalica's Didaktik 80 (1991) with MDOS, two 3.5\" drives, for D80 and D40 disks, or its later board with "
               "MDOS 2 (1993).",
               "None",
               {{"None", "None"},
                {"PlusD", "MGT +D"},
                {"Disciple", "MGT DISCiPLE"},
                {"PlusDUniDos", "MGT +D with UNI-DOS"},
                {"DiscipleUniDos", "MGT DISCiPLE with UNI-DOS"},
                {"Beta128", "Beta 128 (TR-DOS)"},
                {"Opus", "Opus Discovery"},
                {"Didaktik80", "Didaktik 80 (MDOS)"},
                {"Didaktik80Mdos2", "Didaktik 80 (MDOS 2)"}});
    s.add_enum("interface1", "Interface 1",
               "Sinclair's ZX Interface 1, on the 16K, 48K, 128 and +2: Microdrives (MDR cartridges) and "
               "its extended BASIC (CAT 1, LOAD *\"m\";1;\"name\", FORMAT...). It needs its ROM (Firmware): the "
               "second edition (1983, the common one) or the first. Not with a disk interface: both page in at "
               "the same place. The Printer setting puts a printer on its RS232 port; its network is not connected.",
               "None",
               {{"None", "None"}, {"Edition2", "Interface 1 (ROM edition 2)"}, {"Edition1", "Interface 1 (ROM edition 1)"}});
    s.add_bool(
         "byte_compatible", "Compatible with the Spectrum",
         "The Byte's button \"Совмест.\", pressed: two PROMs give back Sinclair's bytes in the places of the ROM that "
         "games look at, once something has read the joystick's port. Released, they correct the Byte's own ROM.",
         false)
        .for_models({"Byte"});
    s.add_enum("profi_rom", "Board and ROM (Profi)",
                 "The Profi Plus as Condor sold it, with its own menu, or the later controller board with the start-up "
                 "ROM of PQ-DOS, a system that writes a PC's disks.",
                 "Condor", {{"Condor", "Condor's, 1994"}, {"PQ-DOS", "Later board, PQ-DOS 0.41"}})
        .for_models({"Profi"});
    s.add_enum("cobra_rom", "BASIC (CoBra)",
               "What is in the CoBra's second EPROM: Sinclair's BASIC with the commands for its own disks, or OPUS, a "
               "Z80 monitor, assembler and tape copier.",
               "Disk", {{"Disk", "BASIC with disks"}, {"Sinclair", "Sinclair's BASIC"}, {"OPUS", "OPUS 3.2"}})
        .for_models({"Cobra"});
    s.add_bool("hc_interface", "Disk interface",
               "ICE Felix's disk interface for the HC-85, HC-90 and HC-91 (an HC-2000 has it inside): two disk drives, "
               "with the Interface 1's commands (CAT 1, LOAD *\"d\";1;\"name\"), and a serial port. It needs its ROM "
               "(Firmware).",
               false)
        .for_models({"HC85", "HC90", "HC91"});
    s.add_enum("multiface", "Multiface",
               "Romantic Robot's Multiface: its red button stops the program and opens its menu, to save it to tape "
               "(or disk, Microdrive), poke it, print or copy the screen, and return. The Multiface One and 128 fit "
               "the 16K, 48K, 128 and +2; the Multiface 3 the +2A and +3. Each needs its ROM (Firmware).",
               "None",
               {{"None", "None"}, {"One", "Multiface One"}, {"M128", "Multiface 128"}, {"M3", "Multiface 3"}});
    s.add_bool("multiface_switch", "Multiface One switch",
               "The Multiface One's on/off switch. When off, the interface is invisible and its red button has no "
               "effect.",
               true);
    s.add_bool("currah_speech", "Currah MicroSpeech",
               "Currah's speech unit (SP0256-AL2), for games written to talk through it, and BASIC's "
               "LET s$=\"...\". Fits the 16K, 48K, 128 and +2. Needs its ROM and the SP0256-AL2's (Firmware).",
               false);
    s.add_bool("zx_printer", "ZX Printer",
               "Sinclair's ZX Printer: 32 columns burnt onto silver paper, for LPRINT, LLIST and COPY in 48K BASIC "
               "(and programs that drive it themselves). What it prints is kept as a picture. Fits the 16K, 48K, "
               "128 and +2, but not with the +D, DISCiPLE or Didaktik 80, whose ports it would answer too.",
               false);
    s.add_enum("if2_cartridge", "Interface 2 cartridge board",
               "What an Interface 2 cartridge is built on: Sinclair's own (an 8K or 16K ROM), or one of Paul Farrow's "
               "banked boards, which page 16K banks of a larger ROM in and out through their control area: the ZXC2 "
               "(an EPROM of up to 256K), the ZXC3 (128K of flash, which a program on it can rewrite) or the ZXC4 "
               "(4M of flash, with Interface 1 and cassette traps for shadow ROMs). Fits the 16K, 48K, 128 and +2.",
               "Sinclair",
               {{"Sinclair", "Sinclair (8K or 16K ROM)"}, {"ZXC2", "ZXC2"}, {"ZXC3", "ZXC3"}, {"ZXC4", "ZXC4"}});
    s.add_int("microdrives", "Microdrives",
              "How many Microdrives are chained to the Interface 1: up to eight, each with its own cartridge slot.",
              2, 1, 8);
    s.add_enum("sound_chip", "Sound chip",
               "The 128 models', +2's, +3's, Pentagon's and Scorpion's sound chip: General Instrument's AY-3-8912, "
               "or Yamaha's YM2149F, which many Pentagons and clones had and much scene music (Vortex Tracker II, "
               "zxart.ee's) was written for. The YM's volume steps differ (its quiet ones quieter), and its "
               "registers read back all the bits written. The 16K and 48K have none, unless an AY interface is fitted.",
               "AY", {{"AY", "AY-3-8912"}, {"YM", "YM2149F"}});
    s.add_bool("turbosound", "TurboSound",
               "NedoPC's TurboSound on the 128 models, the Pentagon and the Scorpion: a second AY (or YM), the one the "
               "ports reach chosen by writing &FF (the first) or &FE (the second) to &FFFD, for the scene music "
               "written for two chips (TurboSound PT3 modules).",
               false);
    s.add_enum("ay_interface", "AY interface",
               "An AY sound chip on the 16K's or 48K's expansion port, for the 48K games with AY music: the Melodik "
               "(and the other 128-compatible ones, at the 128's ports &FFFD and &BFFD) or the Fuller Box (ports &3F "
               "and &5F). The 128 models have their own.",
               "None", {{"None", "None"}, {"Melodik", "Melodik (128 ports)"}, {"Fuller", "Fuller Box"}});
    s.add_enum("cpu", "Z80",
               "The Spectrum's CPU. Nearly every Spectrum has an NMOS Z80. A CMOS one (in some later and "
               "replacement boards) differs in a few details: OUT (C),0 sends &FF, SCF and CCF set bits 3 and 5 "
               "from A alone, and LD A,I and LD A,R have no interrupt quirk. A few programs tell them apart.",
               "NMOS", {{"NMOS", "NMOS (as nearly every Spectrum)"}, {"CMOS", "CMOS"}});
    s.add_bool("kempston_mouse", "Kempston mouse",
               "A Kempston mouse interface (ports &FADF, &FBDF, &FFDF), for the art and music programs that use it. A "
               "click on the running picture gives it the host's mouse.",
               false);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While a tape loads, the loader's wait for each edge of the signal is cut short, as Fuse does: "
               "the ROM's loader and the protected ones (Speedlock, Alkatraz...) still read every bit, much "
               "sooner. The loading takes far fewer frames than on the machine. Off, it loads in real time.",
               true);
    s.add_bool("flash_load", "Flash loading",
               "Tape blocks the ROM loads (standard speed) go straight into memory, without playing them: a "
               "BASIC loader and its code load at once, while the game's own loaders (turbo, Speedlock...) "
               "still play for real. As Fuse's tape traps. Off, every block plays as on the machine.",
               false);
    s.add_enum("board_issue", "Board issue (16K/48K)",
               "With no tape playing, the EAR bit of port &FE reads back the machine's own output. On an "
               "Issue 3 board (and every later model) only the speaker bit does; on an Issue 2 board the MIC "
               "bit does too. A few programs read the EAR bit and behave differently on the two (some "
               "keyboard routines, for example). Most Issue 2 boards were also given the \"spider\" mod, a "
               "transistor that Issue 3 boards have built in (TR6): without it, the ULA delays the CPU for "
               "every I/O access, odd ports too, which changes the timing of some programs. The 128K models "
               "and later are always as Issue 3.",
               "Issue3",
               {{"Issue3", "Issue 3 (and later)"}, {"Issue2", "Issue 2"}, {"Issue2NoMod", "Issue 2, no spider mod"}});
    s.add_enum("tk_television", "Television (TK90X and TK95)",
               "Microdigital's machines were strapped for the country's television: 262 lines at 60 Hz for Brazil "
               "(PAL-M), or 312 at 50 Hz for Argentina, Uruguay and Paraguay (PAL-N). A European Spectrum's game runs "
               "a fifth faster at 60 Hz.",
               "60Hz",
               {{"60Hz", "60 Hz (Brazil)"}, {"50Hz", "50 Hz (Argentina and Uruguay)"}});
    s.add_bool("ulaplus", "ULAplus",
               "A ULAplus (a replacement ULA, or the ZX-HD and SLAM+ boards): a 64-colour palette software can set, "
               "through ports &BF3B and &FF3B. Games and demos written for it use it; others look and behave as "
               "usual (it is off until software turns it on).",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the 128's and +2's RS232 port (9600 baud, as the ROM starts), or the +2A's and +3's "
               "Centronics port (and RS232): what LPRINT, LLIST or COPY sends to it is written to a file, as the "
               "bytes sent. A sync setting: the ROM waits on the printer's BUSY or DTR line. The 16K and 48K have "
               "no such port, but with the Interface 1 the printer is on its RS232 port, on every model that takes "
               "it (the +D's and DISCiPLE's printer ports always print). On the ATM Turbos it is on their Centronics "
               "port.",
               false);
    s.add_bool("atm_turbo", "Turbo switch (ATM Turbo)",
               "The first ATM Turbo's front panel switch, which runs its Z80 at 7 MHz in place of 3.5. The Turbo 2 and "
               "2+ have none: their programs change the speed themselves.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("ay_pan", "AY panning", "How the AY's three channels are placed in stereo.", "ABC",
               {{"MONO", "Mono"}, {"ABC", "ABC"}, {"ACB", "ACB"}, {"BAC", "BAC"}, {"BCA", "BCA"}, {"CAB", "CAB"}, {"CBA", "CBA"}});
    s.add_int("tape_volume", "Tape volume", "The tape's sound while loading.", 50, 0, 100);
    s.add_int("ear_volume", "Beeper volume", "The Spectrum's own beeper.", 90, 0, 100);
    s.add_int("ay_volume", "AY volume", "The AY-3-8912 sound chip.", 75, 0, 100);
    s.add_bool("specdrum", "SpecDrum",
               "Cheetah's SpecDrum, an 8-bit sample player on the expansion port (port &DF), for its drum machine "
               "software and the games that play samples through it.",
               false);
    s.add_int("specdrum_volume", "SpecDrum volume", "The SpecDrum's volume, when one is fitted.", 75, 0, 100);
    s.add_enum("covox", "Covox",
               "A Russian clone's sample DAC, for the Pentagon's MOD players and demos: the Covox (mono, port #FB) or "
               "the Soundrive (four channels: #0F and #1F left, #4F and #5F right).",
               "None", {{"None", "None"}, {"Covox", "Covox (#FB)"}, {"Soundrive", "Soundrive (4 channels)"}});
    s.add_int("covox_volume", "Covox volume", "The Covox's or Soundrive's volume, when one is fitted.", 75, 0, 100);
    s.add_bool("gigascreen_blend", "Gigascreen frame blending",
               "Average each frame with the one before, as a TV's persistence does. Programs that alternate two "
               "pictures every frame for extra colours (gigascreen) then look as intended. Display only.",
               true);
    s.add_bool("ula_snow", "ULA snow",
               "With the I register pointing at contended memory (some games and demos set it so), the ULA reads "
               "wrong screen bytes and the picture shows \"snow\", as on a real 16K, 48K, 128K or grey +2. Off, "
               "the picture stays clean. Display only.",
               true);
    s.add_enum("osd", "Messages", "Which of the machine's messages to show.", "Medium",
               {{"Full", "All"}, {"Medium", "Device messages"}, {"None", "None"}});
    s.add_enum("keyboard", "Keyboard",
               "The keyboard the on-screen keyboard shows. Each model has its own; a 48K with the Spectrum+ "
               "keyboard is the 48K+. Display only.",
               "auto",
               {{"auto", "The model's own"},
                {"48k", "16K / 48K (rubber keys)"},
                {"plus", "Spectrum+ / 128K"},
                {"plus2", "+2 (grey)"},
                {"plus3", "+2A / +3 (black)"},
                {"timex2068", "Timex 2068"},
                {"timex2048", "Timex Computer 2048"},
                {"tk90x", "Microdigital TK90X"},
                {"tk95", "Microdigital TK95"},
                {"inves", "Inves Spectrum+"},
                {"gama", "Didaktik Gama"},
                {"didaktikm", "Didaktik M"},
                {"hobbit", "Hobbit"},
                {"pc", "PC (ATM Turbo 2)"},
                {"elwro", "Elwro 800 Junior"},
                {"byte", "Byte"},
                {"profi", "PC (Profi)"}});
    return s;
  }();
  return schema;
}

// The Spectrum+'s keys that a PC's keyboard hasn't, nor an Elwro's.
constexpr std::string_view kNotOnAPc[] = {"Key True Video", "Key Inv Video",   "Key Break",
                                          "Key Graph",      "Key Extend Mode", "Key Edit"};

// ZXHawk's controller, in its order and with its names (movies and Lua refer to these).
ControllerDefinition make_controller(const SettingsValues& sync) {
  ControllerDefinition def("ZXSpectrum Controller");
  for (int p = 1; p <= 3; ++p) {
    const auto cat = "J" + std::to_string(p) + " (" + sync.get_string("joystick" + std::to_string(p)) + ")";
    for (const char* b : {"Up", "Down", "Left", "Right", "Button"}) {
      def.add_button("P" + std::to_string(p) + " " + b, cat);
    }
  }
  const auto type = model_info(sync.get_string("machine")).type;
  for (const std::string_view k :
       {"Key True Video", "Key Inv Video", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0",
        "Key Break", "Key Delete", "Key Graph", "Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O",
        "Key P", "Key Extend Mode", "Key Edit", "Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L",
        "Key Return", "Key Caps Shift", "Key Caps Lock", "Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M",
        "Key Period", "Key Symbol Shift", "Key Semi-Colon", "Key Quote", "Key Left Cursor", "Key Right Cursor", "Key Space",
        "Key Up Cursor", "Key Down Cursor", "Key Comma"}) {
    if ((is_atm2(type) || type == MachineType::Elwro800) &&
        std::ranges::find(kNotOnAPc, k) != std::end(kNotOnAPc)) {
      continue;
    }
    if (type == MachineType::Elwro800 && k == "Key Quote") {
      continue; // (ALT and P in BASIC, SHIFT and 2 in CP/J)
    }
    def.add_button(std::string(k), "Keyboard");
  }
  if (type == MachineType::Hobbit) {
    for (const char* k :
         {"Key Paper", "Key Bright", "Key Over", "Key Verify", "Key LPrint", "Key Move", "Key Open", "Key Cat",
          "Key Shadow", "Key Colon", "Key Left Paren", "Key Right Paren", "Key Plus", "Key Minus", "Key Asterisk",
          "Key Out", "Key Left Bracket", "Key Right Bracket", "Key Slash", "Key Caret", "Key Rus Lat", "Key Beep",
          "Key Ampersand", "Key Equals", "Key Greater", "Key Register", "Key Pound", "Key At", "Key Apostrophe",
          "Key Less", "Key Greater Equal", "Key Less Equal", "Key Not Equal", "Key Dollar", "Key Hash"}) {
      def.add_button(k, "Keyboard");
    }
  } else if (type == MachineType::Elwro800) {
    for (const auto& k : zx::Elwro800::extra_keys()) {
      if (!def.find_button(k.control)) {
        def.add_button(std::string(k.control), "Keyboard");
      }
    }
  } else if (type == MachineType::PevmByte) {
    for (const auto& k : zx::PevmByte::extra_keys()) {
      def.add_button(std::string(k.control), "Keyboard");
    }
    def.add_button("Key Colon", "Keyboard");
  } else if (type == MachineType::Profi) {
    for (const auto& k : zx::Profi::pc_keys()) {
      def.add_button(std::string(k.control), "Keyboard");
    }
  } else if (is_atm2(type)) {
    for (const char* k : {"Key Escape", "Key Tab", "Key Minus", "Key Equals", "Key Left Bracket", "Key Right Bracket",
                          "Key Backslash", "Key Slash", "Key Control", "Key Alt", "Key Page Up", "Key Page Down",
                          "Key F1", "Key F2", "Key F3", "Key F4", "Key F5", "Key F6", "Key F7", "Key F8", "Key F9",
                          "Key F10"}) {
      def.add_button(k, "Keyboard");
    }
  }
  def.add_button("Reset", "Power");
  def.add_button("Power", "Power");
  for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Record Tape", "Insert Next Tape", "Insert Previous Tape",
                        "Next Tape Block", "Prev Tape Block", "Get Tape Status"}) {
    def.add_button(t, "Datacorder");
  }
  for (const char* d : {"Insert Next Disk", "Insert Previous Disk", "Get Disk Status"}) {
    def.add_button(d, "+3 Disk Drive");
  }
  // the disk interface's snapshot button (the Beta 128's "magic" button; the Pentagon's and the Scorpion's own)
  if (const auto d = disk_interface_of(sync); (d != "None" && d != "Opus") || type == MachineType::Pentagon128 ||
                                              type == MachineType::Scorpion256 || type == MachineType::Kay1024 ||
                                              type == MachineType::Profi ||
                                              zx::is_atm(type)) {
    def.add_button("Snapshot Button", "Disk Interface");
  }
  // The DISCiPLE's inhibit button (open question 6, MAME's way): held, the interface stays out while control bit 4 is set
  if (const auto& d = sync.get_string("disk_interface");
      d.starts_with("Disciple") && takes_mgt_interface(model_info(sync.get_string("machine")).type)) {
    def.add_button("Inhibit Button", "Disk Interface");
  }
  if (takes_multiface(sync.get_string("multiface"), model_info(sync.get_string("machine")).type)) {
    def.add_button("Red Button", "Multiface");
  }
  if (sync.get_bool("kempston_mouse")) {
    // relative: the movement a frame, in the mouse's counts
    def.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
    def.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
    for (const char* b : {"Mouse Left", "Mouse Right", "Mouse Middle"}) {
      def.add_button(b, "Mouse");
    }
  }
  return def;
}

// A memory domain over the system bus, as the CPU sees it (paging included).
class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(zx::SpectrumBase& m) : m_(m) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
    const auto addr = static_cast<std::uint16_t>(a);
    if (const auto* mgt = m_.mgt(); mgt != nullptr && mgt->paged() && addr < 0x4000) {
      return mgt->peek(addr);
    }
    return m_.read_bus(addr);
  }
  void poke(std::uint64_t a, std::uint8_t v) override {
    const auto addr = static_cast<std::uint16_t>(a);
    if (auto* mgt = m_.mgt(); mgt != nullptr && mgt->paged() && addr < 0x4000) {
      mgt->write(addr, v);
      return;
    }
    m_.write_bus(addr, v);
  }

private:
  zx::SpectrumBase& m_;
};

class ZxSpectrum final : public Core,
                         private MemoryDomains,
                         private Debuggable,
                         private MediaBay,
                         private TapeDeckStatus,
                         private DriveLight,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks,
                         private OnScreenKeyboard,
                         private DriveActivity,
                         private DiskInfo,
                         private SnapshotExport,
                         private InputRecording,
                         private SoundChipLog,
                         private emu::Printer {
public:
  explicit ZxSpectrum(const CoreCreateParams& params) : controller_def_(make_controller(params.sync_settings)) {
    const auto& sync = params.sync_settings;
    const auto& model = model_info(sync.get_string("machine"));
    zx::MachineConfig config;
    config.type = model.type;
    const auto& border = sync.get_string("border");
    config.border = border == "Medium"       ? zx::BorderType::Medium
                    : border == "Small"      ? zx::BorderType::Small
                    : border == "None"       ? zx::BorderType::None
                    : border == "Widescreen" ? zx::BorderType::Widescreen
                                             : zx::BorderType::Full;
    for (int j = 0; j < 3; ++j) {
      config.joysticks[static_cast<std::size_t>(j)] = joystick_type(sync.get_string("joystick" + std::to_string(j + 1)));
    }
    config.auto_load_tape = sync.get_bool("auto_load_tape");
    config.pentagon_525_drive = sync.get_string("pentagon_drive") == "Drive525Inch";
    config.plus3_35_drive = sync.get_string("plus3_drive") == "Drive35Inch";
    // (in the socket of Sinclair's ULA: the SCLD, Microdigital's and Investronica's chips are others)
    config.ulaplus = sync.get_bool("ulaplus") && !zx::is_microdigital(config.type) &&
                     config.type != MachineType::InvesPlus && !zx::is_didaktik_m(config.type) &&
                     config.type != MachineType::Hobbit && config.type != MachineType::Elwro800 &&
                     !zx::is_hc(config.type) && config.type != MachineType::HC128 &&
                     config.type != MachineType::Cobra && config.type != MachineType::Profi && !zx::is_atm(config.type);
    config.printer = sync.get_bool("printer") &&
                     (config.type == MachineType::ZX128 || config.type == MachineType::ZX128Plus2 ||
                      config.type == MachineType::ZX128Plus2a || config.type == MachineType::ZX128Plus3 ||
                      config.type == MachineType::Elwro800 || zx::is_atm(config.type) || has_hc_interface(sync) ||
                      (sync.get_string("interface1") != "None" && takes_interface1(config.type)));
    config.turbo = sync.get_bool("atm_turbo");
    config.compatible = sync.get_bool("byte_compatible");
    config.later_board = sync.get_string("profi_rom") == "PQ-DOS";
    config.flash_load = sync.get_bool("flash_load");
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.cmos = sync.get_string("cpu") == "CMOS";
    config.ym = sync.get_string("sound_chip") == "YM";
    config.turbosound =
        sync.get_bool("turbosound") && !is_timex_2068(config.type); // (its second chip is chosen at &FFFD)
    if (const auto& iface = sync.get_string("ay_interface"); iface == "Melodik") {
      config.ay_interface = zx::AyInterface::Melodik;
    } else if (iface == "Fuller" && config.type != MachineType::DidaktikGama &&
               config.type != MachineType::DidaktikKompakt && config.type != MachineType::Hobbit) {
      // (their 8255 and disk controller have the same ports)
      config.ay_interface = zx::AyInterface::Fuller;
    }
    config.sixty_hertz = zx::is_microdigital(config.type) && sync.get_string("tk_television") == "60Hz";
    const std::string issue = zx::is_clone48(config.type) ? "Issue3" : sync.get_string("board_issue");
    config.issue2 = issue == "Issue2" || issue == "Issue2NoMod";
    config.no_spider_mod = issue == "Issue2NoMod";
    if (const auto iface = disk_interface_of(sync); iface != "None") {
      // (UNI-DOS replaces the interface's ROM; the hardware is the same)
      if (iface == "PlusD" || iface == "PlusDUniDos") {
        config.disk_interface = zx::DiskInterface::PlusD;
        config.disk_interface_rom = need(params, iface == "PlusD" ? "zx.plusd" : "zx.plusd.unidos");
      } else if (iface == "Disciple" || iface == "DiscipleUniDos") {
        config.disk_interface = zx::DiskInterface::Disciple;
        config.disk_interface_rom = need(params, iface == "Disciple" ? "zx.disciple" : "zx.disciple.unidos");
      } else if (iface == "Beta128") {
        config.beta128_rom = need(params, "zx.romtrdos");
      } else if (iface == "Opus") {
        config.disk_interface = zx::DiskInterface::Opus;
        config.disk_interface_rom = need(params, "zx.opus");
      } else if (iface == "Didaktik80") {
        config.disk_interface = zx::DiskInterface::Didaktik80;
        config.disk_interface_rom = need(params, "zx.d80");
      } else if (iface == "Didaktik80Mdos2") {
        config.disk_interface = zx::DiskInterface::Didaktik80Mdos2;
        config.disk_interface_rom = need(params, "zx.d80mdos2");
      }
    }
    if (const auto& if1 = sync.get_string("interface1"); if1 != "None" && takes_interface1(model.type)) {
      if (config.disk_interface != zx::DiskInterface::None) {
        throw std::runtime_error("the Interface 1 and a disk interface can't both be fitted: both page their ROMs in "
                                 "at RST 8");
      }
      config.interface1_rom = need(params, if1 == "Edition1" ? "zx.if1.ed1" : "zx.if1");
    }
    if (has_hc_interface(sync)) {
      config.hc_interface = true;
      config.interface1_rom = need(params, "zx.hcif1");
    }
    if (const auto& mf = sync.get_string("multiface"); takes_multiface(mf, model.type)) {
      config.multiface = mf == "One" ? zx::Multiface::Kind::One : mf == "M128" ? zx::Multiface::Kind::M128 : zx::Multiface::Kind::M3;
      config.multiface_rom = need(params, mf == "One" ? "zx.mf1" : mf == "M128" ? "zx.mf128" : "zx.mf3");
      config.multiface_switch = sync.get_bool("multiface_switch");
    }
    if (sync.get_bool("currah_speech") && takes_interface1(model.type)) {
      config.currah_rom = need(params, "zx.currah");
      config.sp0256_rom = need(params, "zx.sp0256al2");
    }
    if (sync.get_bool("zx_printer") && (takes_interface1(model.type) || zx::is_timex(model.type) || zx::is_clone48(model.type))) {
      if (config.disk_interface != zx::DiskInterface::None && config.disk_interface != zx::DiskInterface::Opus) {
        throw std::runtime_error("the ZX Printer can't be fitted with the +D, DISCiPLE or Didaktik 80: it answers "
                                 "every port with A2 low, as their disk controllers' ports are");
      }
      config.zx_printer = true;
    }
    config.message = [this](std::string_view m) {
      if (osd_ != "None" && message_) {
        message_(m);
      }
    };
    message_ = params.message;

    // Firmware first, so a missing ROM fails before anything else is built.
    std::vector<std::uint8_t> rom = need(params, config.later_board ? "zx.rompqdos" : model.firmware);
    if (model.type == MachineType::Pentagon128) {
      const auto trdos = need(params, "zx.romtrdos");
      rom.insert(rom.end(), trdos.begin(), trdos.end());
    } else if (is_timex_2068(model.type)) {
      const auto exrom = need(params, "zx.romts2068exrom");
      rom.insert(rom.end(), exrom.begin(), exrom.end());
    } else if (is_atm2(model.type)) {
      const auto characters = need(params, "zx.atmfont");
      rom.insert(rom.end(), characters.begin(), characters.end());
    }

    if (model.type == MachineType::HC128) {
      // Sinclair's editor, and the maker's own BASIC
      const auto editor = need(params, "zx.rom128");
      rom.insert(rom.begin(), editor.begin(), editor.begin() + 0x4000);
    }

    if (model.type == MachineType::PevmByte && params.firmware) {
      // (without the two PROMs nothing is corrected)
      const auto places = params.firmware("zx.bytedd66");
      const auto bytes = params.firmware("zx.bytedd71");
      if (places && bytes) {
        rom.insert(rom.end(), places->begin(), places->end());
        rom.insert(rom.end(), bytes->begin(), bytes->end());
      }
    }

    if (model.type == MachineType::Cobra) {
      const auto& kind = sync.get_string("cobra_rom");
      const auto second = need(params, kind == "OPUS" ? "zx.cobraopus" : kind == "Sinclair" ? "zx.rom48" : "zx.romcobra");
      rom.resize(0x800, 0xFF);
      rom.insert(rom.end(), second.begin(), second.end());
    }

    if (model.type == MachineType::HC2000) {
      const auto cpm = need(params, "zx.romhc2000cpm");
      rom.insert(rom.end(), cpm.begin(), cpm.end());
    } else if (model.type == MachineType::HC91 && params.firmware) {
      // (BASIC and its games do without)
      if (const auto cpm = params.firmware("zx.romhc91cpm")) {
        rom.insert(rom.end(), cpm->begin(), cpm->end());
      }
    }

    machine_ = zx::make_machine(config);
    machine_->kempston_mouse = sync.get_bool("kempston_mouse");
    machine_->init_rom(rom);
    rom_ = rom;  // (kept for when an Interface 2 cartridge comes out)
    if2_board_ = sync.get_string("if2_cartridge");
    resolve_controls();
    put_settings(params.settings);
    machine_->hard_reset();
    mgt_ = machine_->mgt();
    beta_ = is_beta(model.type) || !machine_->config().beta128_rom.empty();
    const bool cobra = model.type == MachineType::Cobra;
    has_disk_ = model.type == MachineType::ZX128Plus3 || model.type == MachineType::Elwro800 || cobra || config.hc_interface ||
                beta_ ||
                mgt_ != nullptr;
    media_slots_.push_back({"tape", "Tape", {"tzx", "tap", "pzx", "csw", "wav", "cdt"}});
    if (mgt_ != nullptr) {
      media_slots_.push_back({"disk", "Disk (D1)", interface_disk_extensions()});
    } else if (model.type == MachineType::ZX128Plus3) {
      media_slots_.push_back({"disk", "Disk", {"dsk", "udi", "fdi", "ipf", "scp", "mfi", "hfe", "raw", "hxcstream", "ctr"}});
    } else if (cobra) {
      media_slots_.push_back({"disk", "Disk (A)", cobra_disk_extensions()});
    } else if (model.type == MachineType::Elwro800) {
      media_slots_.push_back({"disk", "Disk (A)", elwro_disk_extensions()});
    } else if (config.hc_interface) {
      media_slots_.push_back({"disk", "Disk (drive 1)", elwro_disk_extensions()});
    } else if (beta_) {
      media_slots_.push_back({"disk", "Disk", {"trd", "scl", "udi", "fdi", "ipf", "scp", "mfi", "hfe", "raw", "hxcstream", "ctr"}});
      if (has_cpm()) {
        media_slots_.back().extensions.push_back("img");  // (CP/M's 800K disks)
        if (machine_->type() == MachineType::Profi) {
          media_slots_.back().extensions.push_back("pro"); // (the same, as other emulators name them)
        }
      }
    }
    media_slots_.push_back({"snapshot", "Snapshot", {"sna", "z80", "szx", "scr"}, false});
    snapshot_slot_ = media_slots_.size() - 1;
    media_slots_.push_back({"rzx", "RZX recording", {"rzx"}, false});
    rzx_slot_ = media_slots_.size() - 1;
    if (mgt_ != nullptr) {
      // the +D's and the DISCiPLE's second drive (after the other slots, so their numbers stay as they were)
      media_slots_.push_back({"disk2", "Disk (D2)", interface_disk_extensions()});
      d2_slot_ = media_slots_.size() - 1;
    } else if (cobra) {
      media_slots_.push_back({"disk2", "Disk (D)", cobra_disk_extensions()}); // (CP/M's name for it)
      d2_slot_ = media_slots_.size() - 1;
    } else if (model.type == MachineType::Elwro800 || config.hc_interface) {
      media_slots_.push_back({"disk2", config.hc_interface ? "Disk (drive 2)" : "Disk (B)", elwro_disk_extensions()});
      d2_slot_ = media_slots_.size() - 1;
    }
    if (model.type == MachineType::ZX16 || model.type == MachineType::ZX48 || model.type == MachineType::ZX128 ||
        model.type == MachineType::ZX128Plus2) {
      // Sinclair's ZX Interface 2: a ROM cartridge (its ROMCS holds the machine's ROMs off; the +2A's and +3's port
      // doesn't let it), after the other slots so their numbers stay as they were
      media_slots_.push_back({"cartridge", "Interface 2 cartridge", {"rom", "bin"}});
      cart_slot_ = media_slots_.size() - 1;
    } else if (machine_->dock() != nullptr) {
      media_slots_.push_back({"cartridge", "Timex Command Cartridge", {"dck"}});
      cart_slot_ = media_slots_.size() - 1;
    }
    if (machine_->ata() != nullptr) {
      media_slots_.push_back({"hdd", "Hard disk", {"hdf", "img", "hdd"}, false});
      hdd_slot_ = media_slots_.size() - 1;
    }
    if1_ = machine_->interface1();
    if (if1_ != nullptr && !config.hc_interface) {
      // the Interface 1's Microdrives (after the other slots, so their numbers stay as they were)
      mdr_count_ = static_cast<std::size_t>(sync.get_int("microdrives"));
      for (std::size_t i = 0; i < mdr_count_; ++i) {
        media_slots_.push_back({"mdr" + std::to_string(i + 1), "Microdrive " + std::to_string(i + 1), {"mdr"}});
        mdr_slot_[i] = media_slots_.size() - 1;
      }
    }
    clock_ = machine_->ula().clock_speed;
    frame_length_ = machine_->ula().frame_length();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    // The machine always renders and always makes its sound (as ZXHawk under deterministic
    // emulation): both are part of its state, so they must not depend on the host's flags.
    const auto before = machine_->cpu().TotalExecutedCycles;
    const bool playing = rzx_play_frame();
    if (!playing) {
      media_buttons(input);  // (a recording playing ignores the controller)
      if (snapshot_button_ >= 0) {
        machine_->set_snapshot_button(input.pressed(static_cast<std::size_t>(snapshot_button_)));
      }
      if (red_button_ >= 0) {
        machine_->set_multiface_button(input.pressed(static_cast<std::size_t>(red_button_)));
      }
      if (inhibit_button_ >= 0 && machine_->mgt() != nullptr) {
        machine_->mgt()->set_inhibit_button(input.pressed(static_cast<std::size_t>(inhibit_button_)));
      }
    }
    machine_->execute_frame(input, controls_);
    if (playing) {
      rzx_played_frame();
    }
    if (machine_->tape().loaded()) {
      tape_frame();
    }
    machine_->ula().produce_output(blend_);
    counters_.is_lag = !machine_->input_read();
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    ++counters_.frame;
    return {counters_.is_lag, static_cast<std::uint64_t>(machine_->cpu().TotalExecutedCycles - before)};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& u = machine_->ula();
    // (the Timex picture has two pixels for each of the Spectrum's)
    int shown_width = u.output_width() / u.pixel_scale();
    if (machine_->type() == MachineType::TimexTS2068 || machine_->config().sixty_hertz) {
      // an NTSC picture's 240 lines fill the screen that a PAL one's 288 do: a pixel of the 7.056 MHz dot clock is
      // 12.2727 / 2 / 7.056 = 0.87 as wide as it is high
      shown_width = shown_width * (machine_->config().sixty_hertz ? 86 : 87) / 100;  // (0.86 at the TKs' 7.16 MHz)
    }
    if (zx::is_didaktik_m(machine_->type())) {
      shown_width = shown_width * 7 / 8;  // (its pixel clock is 8 MHz, the Spectrum's 7)
    }
    return {u.output().data(), u.output_width(), u.output_height(), u.output_width(), shown_width, u.output_height()};
  }
  [[nodiscard]] AudioView audio() const override { return {machine_->audio()}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(clock_), static_cast<std::uint64_t>(frame_length_)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override {
    counters_ = {};
    machine_->frame_count = 0;
  }

  void sync_state(StateArchive& ar) override {
    ar.section("ZXSpectrum", 3, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      if (ar.is_reading() && rec_) {
        rzx_rewind_recording();
      }
      // The media are not in the state; which media were queued and which was in is. The drives
      // are loaded with the state's choice before the machine's own state is read over them.
      ar.section("media", 5, [&] {
        ar.section("tapes", 1, [&] { tapes_.sync_state(ar, "zxspectrum/tape"); });
        ar.section("disks", 1, [&] { disks_.sync_state(ar, "zxspectrum/disk"); });
        if (ar.section_version() >= 3) {
          ar.section("disks2", 1, [&] { disks2_.sync_state(ar, "zxspectrum/disk2"); });
        }
        if (ar.section_version() >= 4) {
          ar.section("carts", 1, [&] { carts_.sync_state(ar, "zxspectrum/cartridge"); });
        }
        if (ar.section_version() >= 5) {
          ar.section("microdrives", 1, [&] {
            // (as many as the sync setting chains: two before it existed)
            for (std::size_t m = 0; m < (if1_ != nullptr ? mdr_count_ : 2); ++m) {
              mdrs_[m].sync_state(ar, "zxspectrum/mdr" + std::to_string(m + 1));
            }
          });
        }
        ar.sync_array("media_buttons", std::span(media_buttons_));
        if (ar.is_reading()) {
          if (tapes_.current() != tape_in_drive_) {
            load_tape_drive();
          }
          if (disks_.current() != disk_in_drive_) {
            load_disk_drive();
          }
          if (disks2_.current() != disk2_in_drive_) {
            load_disk2_drive();
          }
          if (carts_.current() != cart_in_port_) {
            load_cartridge(false);  // (the ROM only: the machine's state follows)
          }
          for (std::size_t m = 0; m < mdr_count_; ++m) {
            if (mdrs_[m].current() != mdr_in_drive_[m]) {
              load_microdrive(m);
            }
          }
        }
      });
      if (ar.section_version() >= 2) {
        rzx_sync_state(ar);
      }
      if (machine_->ata() != nullptr) {
        sync_hard_disk(ar);
      }
      machine_->cpu().sync_state(ar);
      machine_->sync_state(ar);
      // what the machine wrote to every disk in the queue, not only the one in the drive
      for (auto& e : disks_.entries()) {
        e.value->sync_writes(ar);
      }
      for (auto& e : disks2_.entries()) {
        e.value->sync_writes(ar);
      }
      if (ar.section_version() >= 3) {
        for (auto& q : mdrs_) {
          for (auto& e : q.entries()) {
            e.value->sync_writes(ar);
          }
        }
      }
    });
  }

  void put_settings(const SettingsValues& s) override {
    machine_->specdrum = s.get_bool("specdrum");
    const auto& covox = s.get_string("covox");
    machine_->covox = covox == "Covox"       ? zx::SpectrumBase::Covox::Mono
                      : covox == "Soundrive" ? zx::SpectrumBase::Covox::Soundrive
                      : zx::is_atm(machine_->type()) ? zx::SpectrumBase::Covox::Mono  // (built in)
                                                     : zx::SpectrumBase::Covox::None;
    machine_->set_covox_volume(static_cast<int>(s.get_int("covox_volume")));
    machine_->set_specdrum_volume(static_cast<int>(s.get_int("specdrum_volume")));
    machine_->set_volumes(static_cast<int>(s.get_int("ear_volume")), static_cast<int>(s.get_int("tape_volume")),
                          static_cast<int>(s.get_int("ay_volume")));
    const auto& pan = s.get_string("ay_pan");
    using P = devices::Ay3891x::Pan;
    machine_->set_ay_pan(pan == "MONO"  ? P::Mono
                         : pan == "ACB" ? P::ACB
                         : pan == "BAC" ? P::BAC
                         : pan == "BCA" ? P::BCA
                         : pan == "CAB" ? P::CAB
                         : pan == "CBA" ? P::CBA
                                        : P::ABC);
    blend_ = s.get_bool("gigascreen_blend");
    machine_->ula().snow = s.get_bool("ula_snow");
    osd_ = s.get_string("osd");
    keyboard_ = s.get_string("keyboard");
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo: return has_disk_ || if1_ != nullptr ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::SnapshotExport: return static_cast<SnapshotExport*>(this);
    case ServiceId::InputRecording: return static_cast<InputRecording*>(this);
    case ServiceId::SoundChipLog: return static_cast<SoundChipLog*>(this);
    case ServiceId::Printer:
      return machine_->mgt() != nullptr || machine_->config().printer || machine_->zx_printer() != nullptr
                 ? static_cast<emu::Printer*>(this)
                 : nullptr;
    default: break;
    }
    return nullptr;
  }

  // ---- Printer: the +2A/+3's Centronics port, the +D's or DISCiPLE's printer port ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override {
    return machine_->printed();
  }
  // the ZX Printer's rows of dots
  [[nodiscard]] int dot_width() const override { return machine_->zx_printer() != nullptr ? devices::ZxPrinter::kWidth : 0; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override {
    return machine_->zx_printer() != nullptr ? machine_->zx_printer()->printed() : std::span<const std::uint8_t>{};
  }
  [[nodiscard]] std::span<const char> printed_text() const override {
    return machine_->zx_printer() != nullptr ? machine_->zx_printer()->printed_text() : std::span<const char>{};
  }

  // ---- SoundChipLog: the AY (128K models and the AY interface) ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    if (machine_->ay() == nullptr) {
      return {};
    }
    // VGM's AY type: 1 the AY-3-8912, &10 the YM2149
    const auto* ay = machine_->ay();
    const bool ym = ay != nullptr && ay->variant() == devices::Ay3891x::Variant::YM2149;
    return {{SoundChipLog::Kind::Ay, static_cast<std::uint32_t>(machine_->ay_clock_hz()), static_cast<std::uint8_t>(ym ? 0x10 : 1)}};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return static_cast<std::uint32_t>(clock_); }
  void set_chip_logging(bool on) override {
    machine_->chip_logging = on;
    machine_->chip_log.clear();
    if (on) {
      machine_->chip_log.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return machine_->chip_log; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return machine_->chip_log_frame_cycles; }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    const auto* ay = static_cast<const zx::SpectrumBase&>(*machine_).ay();
    if (chip != SoundChipLog::Kind::Ay || ay == nullptr) {
      return {};
    }
    std::vector<std::uint8_t> r;
    for (const int v : ay->registers()) {
      r.push_back(static_cast<std::uint8_t>(v));
    }
    return r;
  }

private:
  // The hard disk's image isn't in the state; which it was, and what the machine wrote to it, are.
  void sync_hard_disk(StateArchive& ar) {
    ar.section("hard_disk", 1, [&] {
      const std::uint64_t fitted = hdd_ ? hdd_hash_ : 0;
      std::uint64_t hash = fitted;
      ar.sync("image", hash);
      if (ar.is_reading() && hash != fitted) {
        throw StateError("this state was made with another hard disk image, or none");
      }
      if (hdd_) {
        hdd_->sync_state(ar);
      }
    });
  }

  static std::vector<std::uint8_t> need(const CoreCreateParams& params, const char* id) {
    std::optional<std::vector<std::uint8_t>> rom;
    if (params.firmware) {
      rom = params.firmware(id);
    }
    if (!rom) {
      throw std::runtime_error(std::string("the firmware ") + id + " is missing");
    }
    return std::move(*rom);
  }

  void resolve_controls() {
    auto index = [&](std::string_view name) -> int {
      const auto buttons = controller_def_.buttons();
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].name == name) {
          return static_cast<int>(i);
        }
      }
      return -1;
    };
    for (std::size_t i = 0; i < zx::Keyboard::kMatrix.size(); ++i) {
      controls_.matrix[i] = index(zx::Keyboard::kMatrix[i]);
    }
    for (const auto& b : controller_def_.buttons()) {
      if (b.name.starts_with("Key ") && zx::Keyboard::matrix_index(b.name) < 0) {
        controls_.extended.emplace_back(index(b.name), b.name);
      }
    }
    const auto joys = machine_->joysticks();
    for (std::size_t j = 0; j < joys.size(); ++j) {
      const auto& names = joys[j].buttons();
      for (std::size_t b = 0; b < names.size(); ++b) {
        controls_.joystick[j][b] = index(names[b]);
      }
    }
    media_controls_ = {index("Insert Next Tape"), index("Insert Previous Tape"), index("Insert Next Disk"),
                       index("Insert Previous Disk")};
    controls_.play = index("Play Tape");
    controls_.stop = index("Stop Tape");
    controls_.rtz = index("RTZ Tape");
    controls_.record = index("Record Tape");
    controls_.next_block = index("Next Tape Block");
    controls_.prev_block = index("Prev Tape Block");
    controls_.tape_status = index("Get Tape Status");
    controls_.power = index("Power");
    controls_.reset = index("Reset");
    controls_.disk_status = index("Get Disk Status");
    snapshot_button_ = index("Snapshot Button");
    red_button_ = index("Red Button");
    inhibit_button_ = index("Inhibit Button");
    const auto axis = [&](std::string_view name) {
      const auto a = controller_def_.find_axis(name);
      return a ? static_cast<int>(*a) : -1;
    };
    controls_.mouse_x = axis("Mouse X");
    controls_.mouse_y = axis("Mouse Y");
    controls_.mouse_buttons = {index("Mouse Left"), index("Mouse Right"), index("Mouse Middle")};
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      auto& m = *machine_;
      auto add = [&](std::string name, std::span<std::uint8_t> bytes, bool writable = true) {
        owned_.push_back(std::make_unique<ByteSpanDomain>(std::move(name), bytes, writable));
      };
      switch (m.type()) {
      case MachineType::ZX16:
        add("ROM - 48K BASIC", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        break;
      case MachineType::ZX48:
        add("ROM - 48K BASIC", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 2", m.ram[2]);
        break;
      case MachineType::TK90X:
      case MachineType::TK95:
      case MachineType::InvesPlus:
      case MachineType::DidaktikGama:
        add("ROM", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 2", m.ram[2]);
        if (m.type() == MachineType::InvesPlus) {
          add("RAM - Under the ROM", m.ram[3]);
        } else if (m.type() == MachineType::DidaktikGama) {
          add("RAM - BANK 3 (second 8000-BFFF)", m.ram[3]);
          add("RAM - BANK 4 (second C000-FFFF)", m.ram[4]);
        }
        break;
      case MachineType::DidaktikM:
      case MachineType::DidaktikKompakt:
        add("ROM", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 2", m.ram[2]);
        break;
      case MachineType::Hobbit:
        add("ROM - BASIC", m.rom[0], false);
        add("ROM - DOS", m.rom[1], false);
        add("ROM - Forth or LOGO", m.rom[2], false);
        add("ROM - Shadow system", m.rom[3], false);
        add("RAM - 4000-7FFF (Screen)", m.ram[0]);
        add("RAM - 8000-BFFF", m.ram[1]);
        add("RAM - C000-FFFF (CP/M's screen at E000)", m.ram[2]);
        add("RAM - 0000-3FFF", m.ram[zx::Hobbit::kLowBank]);
        break;
      case MachineType::Elwro800:
        add("ROM - BASIC", m.rom[0], false);
        add("ROM - Boot, disk and network", m.rom[1], false);
        add("RAM - 0000-3FFF", m.ram[zx::Elwro800::kLowBank]);
        add("RAM - 4000-7FFF (Screen)", m.ram[0]);
        add("RAM - 8000-BFFF", m.ram[1]);
        add("RAM - C000-FFFF (CP/J's screen at E000)", m.ram[2]);
        break;
      case MachineType::Cobra:
        add("ROM - Boot", m.rom[0], false);
        add("ROM - BASIC", m.rom[1], false);
        add("RAM - 0000-3FFF", m.ram[zx::Cobra::kLowBank]);
        add("RAM - 4000-7FFF (Screen)", m.ram[0]);
        add("RAM - 8000-BFFF", m.ram[1]);
        add("RAM - C000-FFFF", m.ram[2]);
        add("RAM - 4000-7FFF (behind the screen's)", m.ram[zx::Cobra::kSpareBank]);
        break;
      case MachineType::PevmByte:
      case MachineType::Leningrad:
      case MachineType::HC85:
      case MachineType::HC90:
      case MachineType::HC91:
      case MachineType::HC2000:
        add("ROM - BASIC", m.rom[0], false);
        add("RAM - 4000-7FFF (Screen)", m.ram[0]);
        add("RAM - 8000-BFFF", m.ram[1]);
        add("RAM - C000-FFFF", m.ram[2]);
        if (m.type() == MachineType::HC91 || m.type() == MachineType::HC2000) {
          add("ROM - CP/M", m.rom[1], false);
          add("RAM - 0000-3FFF", m.ram[zx::HcMachine::kLowBank]);
        }
        break;
      case MachineType::AtmTurbo1:
      case MachineType::AtmTurbo2:
      case MachineType::AtmTurbo2Plus:
        if (m.type() == MachineType::AtmTurbo1) {
          add("ROM - CP/M", m.rom[0], false);
          add("ROM - TR-DOS", m.rom[1], false);
          add("ROM - 128K Editor & Menu", m.rom[2], false);
          add("ROM - 48K BASIC", m.rom[3], false);
        } else {
          add("ROM - 48K BASIC", m.rom[0], false);
          add("ROM - TR-DOS", m.rom[1], false);
          add("ROM - 128K Editor & Menu", m.rom[2], false);
          add("ROM - CP/M BIOS", m.rom[3], false);
        }
        for (int page = 0; page < m.ram_pages(); ++page) {
          add("RAM - BANK " + std::to_string(page) + (page == 5 ? " (Screen)" : ""), m.ram_page(page));
        }
        break;
      case MachineType::TimexTC2048:
      case MachineType::TimexTC2068:
      case MachineType::TimexTS2068:
        add("ROM - HOME", m.rom[0], false);
        if (m.dock() != nullptr) {
          add("ROM - EXROM", std::span(m.rom[1]).first(zx::TimexDock::kChunkBytes), false);
        }
        add("RAM - 4000-7FFF (Screens)", m.ram[0]);
        add("RAM - 8000-BFFF", m.ram[1]);
        add("RAM - C000-FFFF", m.ram[2]);
        break;
      default: {
        const bool plus3 = m.type() == MachineType::ZX128Plus2a || m.type() == MachineType::ZX128Plus3;
        if (m.type() == MachineType::Profi) {
          add("ROM - System", m.rom[0], false);
          add("ROM - TR-DOS", m.rom[1], false);
          add("ROM - 128K Editor & Menu", m.rom[2], false);
          add("ROM - 48K BASIC", m.rom[3], false);
        } else {
          add("ROM - 128K Editor & Menu", m.rom[0], false);
        }
        if (plus3) {
          add("ROM - 128K Syntax Checker", m.rom[1], false);
          add("ROM - +3DOS", m.rom[2], false);
          add("ROM - 48K BASIC", m.rom[3], false);
        } else if (m.type() != MachineType::Profi) {
          add("ROM - 48K BASIC", m.rom[1], false);
          if (m.type() == MachineType::Pentagon128) {
            add("ROM - TR-DOS", m.rom[2], false);
          } else if (m.type() == MachineType::Scorpion256) {
            add("ROM - Service Monitor", m.rom[2], false);
            add("ROM - TR-DOS", m.rom[3], false);
          } else if (m.type() == MachineType::Kay1024) {
            add("ROM - Menu", m.rom[2], false);
            add("ROM - TR-DOS", m.rom[3], false);
          }
        }
        add("RAM - BANK 5 (Screen)", m.ram[5]);
        add("RAM - BANK 2", m.ram[2]);
        add("RAM - BANK 0", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 3", m.ram[3]);
        add("RAM - BANK 4", m.ram[4]);
        add("RAM - BANK 6", m.ram[6]);
        add("RAM - BANK 7 (Shadow Screen)", m.ram[7]);
        if (m.type() == MachineType::Scorpion256 || m.type() == MachineType::Kay1024 ||
            m.type() == MachineType::Profi) {
          for (int b = 8; b < m.ram_pages(); ++b) {
            add("RAM - BANK " + std::to_string(b), m.ram_page(b));
          }
        }
        break;
      }
      }
      if (auto* mgt = m.mgt()) {
        // the interface's own ROM and RAM (G+DOS or GDOS runs from the RAM, loaded from disk or tape)
        const std::string name = mgt->kind() == zx::MgtInterface::Kind::PlusD      ? "+D"
                                 : mgt->kind() == zx::MgtInterface::Kind::Disciple ? "DISCiPLE"
                                 : mgt->kind() == zx::MgtInterface::Kind::Didaktik ? "Didaktik"
                                                                                   : "Opus";
        add(name + " ROM", mgt->rom(), false);
        add(name + " RAM", mgt->ram());
      }
      owned_.push_back(std::make_unique<BusDomain>(m));
      for (auto& d : owned_) {
        domain_ptrs_.push_back(d.get());
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains().back(); }  // the system bus

  // ---- Debuggable ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu();
    using C = zx::Cpu;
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
    auto& c = machine_->cpu();
    using C = zx::Cpu;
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
    return static_cast<std::uint64_t>(machine_->cpu().TotalExecutedCycles);
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= media_slots_.size()) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == rzx_slot_) {
      load_rzx(image, std::move(name), hash);
      return 0;
    }
    if (const auto m = mdr_index(slot)) {
      std::shared_ptr<zx::MicrodriveCartridge> cartridge;
      cartridge = std::make_shared<zx::MicrodriveCartridge>(zx::MicrodriveCartridge::from_mdr(image));
      auto& queue = mdrs_[*m];
      const auto index = queue.add(std::move(name), hash, std::move(cartridge));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == cart_slot_) {
      if (machine_->dock() != nullptr) {
        zx::TimexDock().insert(image);  // (throws if it isn't one)
      } else if (const auto board = zxc_board()) {
        if (image.empty() || image.size() > zx::ZxcCartridge::capacity(*board)) {
          throw std::runtime_error("A " + if2_board_ + " cartridge's image is at most " +
                                   std::to_string(zx::ZxcCartridge::capacity(*board) / 1024) + "K");
        }
      } else if (image.size() != 0x4000 && image.size() != 0x2000) {
        throw std::runtime_error("An Interface 2 cartridge is an 8K or 16K ROM image (a larger one may be for one of "
                                 "Paul Farrow's ZXC boards: the \"Interface 2 cartridge board\" setting)");
      }
      const auto index = carts_.add(std::move(name), hash, std::move(image));
      select(slot, index);  // (in at once, with the power off and on)
      return index;
    }
    if (slot == hdd_slot_) {
      std::string error;
      auto opened = devices::AtaImage::open(std::move(image), &error);
      if (!opened) {
        throw std::runtime_error(error);
      }
      machine_->ata()->attach(nullptr);
      hdd_ = std::make_unique<devices::AtaImage>(std::move(*opened));
      hdd_hash_ = hash;
      hdd_name_ = std::move(name);
      machine_->ata()->attach(hdd_.get());
      machine_->message("Hard disk: " + hdd_name_);
      return 0;
    }
    if (slot == snapshot_slot_) {
      // Applied at once: the machine's state is the snapshot's from here on, so (unlike a tape)
      // nothing of it needs checking in later savestates.
      std::string ext = name.size() >= 4 ? name.substr(name.size() - 4) : "";
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext == ".scr") {
        // A screen (6912 bytes), or a screen and its ULAplus palette (6976), into the screen shown, as Fuse opens one
        constexpr std::size_t kScreenBytes = 6912;
        if (image.size() != kScreenBytes && image.size() != kScreenBytes + 64) {
          throw std::runtime_error("A .scr file is a 6912-byte screen, or 6976 bytes with a ULAplus palette");
        }
        const bool palette = image.size() == kScreenBytes + 64;
        machine_->load_screen(std::span(image).first(kScreenBytes));
        std::string note;
        if (palette && machine_->ula().ulaplus) {
          std::array<std::uint8_t, 64> entries{};
          std::copy_n(image.begin() + kScreenBytes, 64, entries.begin());
          machine_->ula().ulaplus_restore(entries, machine_->ula().ulaplus_register(),
                                          static_cast<std::uint8_t>(machine_->ula().ulaplus_mode() | 1));
          note = " (with its ULAplus palette)";
        } else if (palette) {
          note = " (its ULAplus palette is ignored: ULAplus is off in the machine's settings)";
        }
        snapshot_name_ = std::move(name);
        machine_->message("Screen loaded: " + *snapshot_name_ + note);
        return 0;
      }
      try {
        machine_->apply_snapshot(zx::is_szx(image) ? zx::read_szx(image)
                                 : ext == ".sna"     ? zx::read_sna(image)
                                                     : zx::read_z80(image));
      } catch (const zx::SnapshotError& e) {
        throw std::runtime_error(e.what());
      }
      snapshot_name_ = std::move(name);
      machine_->message("Snapshot loaded: " + *snapshot_name_);
      return 0;
    }
    std::size_t first = 0;
    if (slot == 0) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = devices::read_tape(image);
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
      first = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, first);
      }
      return first;
    }
    if (mgt_ != nullptr) {
      devices::FluxDisk flux;
      std::string lower = name;
      std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      try {
        if (mgt_->kind() == zx::MgtInterface::Kind::Opus && devices::is_opd_size(image) &&
            !devices::is_known_disk_image(image)) {
          flux = devices::flux_from_opd(image);
        } else if (mgt_->kind() == zx::MgtInterface::Kind::Didaktik && devices::is_d80_image(image) &&
                   !devices::is_known_disk_image(image)) {
          flux = devices::flux_from_d80(image);
        } else if (devices::is_mgt_size(image) && !devices::is_known_disk_image(image)) {
          flux = devices::flux_from_mgt(image, lower.ends_with(".img"));  // .mgt, or .img's side-by-side order
        } else {
          const auto geometry = devices::DiskGeometry::mgt();
          flux = devices::load_disk_image(image, &geometry);
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = slot == d2_slot_ ? disks2_ : disks_;
      first = queue.add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!queue.current()) {
        select(slot, first);
      }
      return first;
    }
    const bool trdos = devices::is_trd(image) || devices::is_scl(image);
    if (trdos && !beta_) {
      throw std::runtime_error("this is a TR-DOS disk: choose the Pentagon 128 or Scorpion ZS-256 model, or fit the "
                               "Beta 128 disk interface");
    }
    if (!trdos && beta_ && devices::is_cpc_dsk(image)) {
      throw std::runtime_error("this is a +3 disk: choose the ZX Spectrum +3 model");
    }
    devices::FluxDisk flux;
    try {
      auto geometry = beta_ ? devices::DiskGeometry::trdos() : devices::DiskGeometry::plus3();
      if (constexpr devices::DiskGeometry kCpm800{80, 2, 5, 1024, 1, 80};
          has_cpm() && image.size() == std::size_t{80} * 2 * 5 * 1024) {
        geometry = kCpm800;
      }
      if (constexpr devices::DiskGeometry kCpj720{80, 2, 9, 512, 1, 80};
          (machine_->type() == MachineType::Elwro800 || machine_->type() == MachineType::Cobra) &&
          image.size() == std::size_t{80} * 2 * 9 * 512) {
        geometry = kCpj720;
      }
      if (const auto& profi = devices::cpm_disk_format("profi");
          machine_->type() == MachineType::Profi && image.size() == profi.image_bytes()) {
        flux = devices::flux_from_cpm_sectors(image, profi);
      } else {
        flux = devices::load_disk_image(image, &geometry);
      }
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    if (machine_->type() == MachineType::ZX128Plus3 && flux.sides() > 1 && !machine_->config().plus3_35_drive &&
        !needs_three_and_a_half(flux)) {
      // The +3's own drive has one head: each side of a double-sided image is a disk of its own (the
      // 3.5" drive option reads both).
      first = disks_.add(name + " (side A)", hash, std::make_shared<devices::FluxDisk>(flux.extract_side(0)));
      disks_.add(name + " (side B)", hash ^ 0x5B5B5B5B5B5B5B5Bull, std::make_shared<devices::FluxDisk>(flux.extract_side(1)));
    } else {
      auto& queue = slot == d2_slot_ ? disks2_ : disks_;
      first = queue.add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (slot == d2_slot_) {
        if (!queue.current()) {
          select(slot, first);
        }
        return first;
      }
    }
    if (!disks_.current()) {
      select(slot, first);
    }
    return first;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      tapes_.set_current(index);
      load_tape_drive();
      if (const auto* e = tapes_.current_entry()) {
        machine_->message("Tape inserted: " + e->name);
      }
    } else if (slot == 1 && has_disk_) {
      disks_.set_current(index);
      load_disk_drive();
      if (const auto* e = disks_.current_entry()) {
        machine_->message("Disk inserted: " + e->name);
      }
    } else if (slot == d2_slot_) {
      disks2_.set_current(index);
      load_disk2_drive();
      if (const auto* e = disks2_.current_entry()) {
        machine_->message("Disk inserted in drive 2: " + e->name);
      }
    } else if (const auto m = mdr_index(slot)) {
      mdrs_[*m].set_current(index);
      load_microdrive(*m);
      if (const auto* e = mdrs_[*m].current_entry()) {
        machine_->message("Cartridge in Microdrive " + std::to_string(*m + 1) + ": " + e->name);
      }
    } else if (slot == cart_slot_) {
      carts_.set_current(index);
      load_cartridge(true);
      if (const auto* e = carts_.current_entry()) {
        machine_->message("Cartridge inserted: " + e->name);
      }
    } else if (slot == snapshot_slot_ && !index) {
      snapshot_name_.reset();
    } else if (slot == hdd_slot_ && !index) {
      remove_hard_disk();
    } else if (slot == rzx_slot_ && !index) {
      unload_rzx();
    }
  }

  // The disk's write-protect tab: on the medium in the drive (each side of a split image has its own).
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* queue = disk_queue(slot);
    if (queue == nullptr) {
      return std::nullopt;
    }
    const auto* e = queue->current_entry();
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  // A disk the machine wrote to, back as a file (decision 20): its own format, or the drive's (+3 DSK, TR-DOS TRD,
  // the +D's MGT).
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const auto m = mdr_index(slot)) {
      // a Microdrive cartridge written to: an MDR again
      const auto& entries = mdrs_[*m].entries();
      if (index >= entries.size() || !entries[index].value->dirty()) {
        return std::nullopt;
      }
      return Written{entries[index].value->to_mdr(), "mdr"};
    }
    if (slot == hdd_slot_) {
      if (!hdd_ || index != 0 || hdd_->written_sectors() == 0) {
        return std::nullopt;
      }
      const auto dot = hdd_name_.rfind('.');
      return Written{hdd_->contents(), dot == std::string::npos ? std::string("hdf") : hdd_name_.substr(dot + 1)};
    }
    if (slot == 0) {
      // the tape in the deck, recorded on: its whole signal as a CSW
      const auto& deck = machine_->tape().deck();
      if (tapes_.current() != index || !deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(deck.blocks()), "csw"};
    }
    const auto* queue = disk_queue(slot);
    if (queue == nullptr || index >= queue->entries().size()) {
      return std::nullopt;
    }
    const auto& e = queue->entries()[index];
    if (!e.value || !e.value->has_writes()) {
      return std::nullopt;
    }
    const char* native = mgt_ != nullptr ? (mgt_->kind() == zx::MgtInterface::Kind::Opus       ? "opd"
                                            : mgt_->kind() == zx::MgtInterface::Kind::Didaktik ? "d80"
                                                                                               : "mgt")
                         : beta_         ? "trd"
                                         : "dsk";
    if (machine_->type() == MachineType::Profi) {
      if (auto file = devices::write_cpm_disk(*e.value, e.name, "profi", "pro img")) {
        return file;
      }
    }
    return devices::write_disk_image(*e.value, e.name, native);
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* queue = disk_queue(slot);
    if (queue == nullptr) {
      return false;
    }
    const auto* e = queue->current_entry();
    if (e == nullptr) {
      return false;
    }
    if (e->value->write_protected != on) {
      e->value->write_protected = on;
      machine_->message(on ? "Disk write-protected" : "Disk writable");
    }
    return true;
  }

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || !machine_->tape().loaded() || position >= machine_->tape().deck().blocks().size()) {
      return false;
    }
    machine_->tape().seek_block(static_cast<int>(position));
    machine_->message("Tape: block " + std::to_string(position + 1) + " of " +
                      std::to_string(machine_->tape().deck().blocks().size()));
    return true;
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      tape_in_drive_ = tapes_.current();
    } else if (slot == 1 && has_disk_) {
      if (disks_.current() == index) {
        select(slot, std::nullopt);
      }
      disks_.remove(index);
      disk_in_drive_ = disks_.current();
    } else if (slot == d2_slot_) {
      if (disks2_.current() == index) {
        select(slot, std::nullopt);
      }
      disks2_.remove(index);
      disk2_in_drive_ = disks2_.current();
    } else if (const auto m = mdr_index(slot)) {
      if (mdrs_[*m].current() == index) {
        select(slot, std::nullopt);
      }
      mdrs_[*m].remove(index);
      mdr_in_drive_[*m] = mdrs_[*m].current();
    } else if (slot == cart_slot_) {
      if (carts_.current() == index) {
        select(slot, std::nullopt);
      }
      carts_.remove(index);
      cart_in_port_ = carts_.current();
    } else if (slot == snapshot_slot_) {
      snapshot_name_.reset();
    } else if (slot == hdd_slot_) {
      remove_hard_disk();
    } else if (slot == rzx_slot_) {
      unload_rzx();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const auto m = mdr_index(slot)) {
      return mdrs_[*m].names();
    }
    if (slot == cart_slot_) {
      return carts_.names();
    }
    if (slot == snapshot_slot_) {
      return snapshot_name_ ? std::vector<std::string>{*snapshot_name_} : std::vector<std::string>{};
    }
    if (slot == hdd_slot_) {
      return hdd_ ? std::vector<std::string>{hdd_name_} : std::vector<std::string>{};
    }
    if (slot == rzx_slot_) {
      return rzx_ ? std::vector<std::string>{rzx_->name} : std::vector<std::string>{};
    }
    if (const auto* q = disk_queue(slot)) {
      return q->names();
    }
    return slot == 0 ? tapes_.names() : std::vector<std::string>{};
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const auto m = mdr_index(slot)) {
      return mdrs_[*m].current();
    }
    if (slot == cart_slot_) {
      return carts_.current();
    }
    if (slot == snapshot_slot_) {
      return snapshot_name_ ? std::optional<std::size_t>(0) : std::nullopt;
    }
    if (slot == hdd_slot_) {
      return hdd_ ? std::optional<std::size_t>(0) : std::nullopt;
    }
    if (slot == rzx_slot_) {
      return rzx_ ? std::optional<std::size_t>(0) : std::nullopt;
    }
    if (const auto* q = disk_queue(slot)) {
      return q->current();
    }
    return slot == 0 ? tapes_.current() : std::nullopt;
  }

  // A KryoFlux or HxC dump's per-track files make one disk.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (disk_queue(slot) == nullptr) {
      return std::nullopt;
    }
    return devices::merge_flux_streams(files);
  }

  // The machines that run CP/M from 800K disks as well as TR-DOS from 640K ones.
  [[nodiscard]] bool has_cpm() const {
    return machine_->type() == MachineType::Hobbit || machine_->type() == MachineType::Profi ||
           zx::is_atm(machine_->type());
  }

  void remove_hard_disk() {
    machine_->ata()->attach(nullptr);
    hdd_.reset();
    hdd_hash_ = 0;
    hdd_name_.clear();
  }

  // The drives hold the queues' current entries.
  void load_tape_drive() {
    tape_in_drive_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->insert_tape(e->value);
    } else {
      machine_->eject_tape();
    }
  }
  // An image no 3" drive could read (80 tracks) goes into a 3.5" drive, whatever drive A is set to: the
  // +3's drive A becomes a 3.5" drive while it is in, and the setting's drive comes back with the next
  // disk. Told from the image, so a movie replays it the same way.
  static bool needs_three_and_a_half(const devices::FluxDisk& disk) { return disk.cylinders() > 50; }

  // The +D's and DISCiPLE's disks (MGT, IMG), the Opus's (OPD) or the Didaktik's (D80, D40), and the formats every
  // drive takes.
  [[nodiscard]] static std::vector<std::string> elwro_disk_extensions() {
    return {"dsk", "img", "ima", "udi", "fdi", "ipf", "scp", "mfi", "hfe", "raw", "hxcstream", "ctr"};
  }
  // (most of the CoBra's disks were kept as TeleDisk's)
  [[nodiscard]] static std::vector<std::string> cobra_disk_extensions() {
    auto extensions = elwro_disk_extensions();
    extensions.push_back("td0");
    return extensions;
  }
  // The Elwro's second drive, or null.
  [[nodiscard]] devices::FloppyDrive* second_drive() const {
    return machine_->disk() != nullptr ? machine_->disk()->second_drive() : nullptr;
  }

  [[nodiscard]] std::vector<std::string> interface_disk_extensions() const {
    if (mgt_ != nullptr && mgt_->kind() == zx::MgtInterface::Kind::Opus) {
      return devices::with_flux_extensions({"opd", "opu", "dsk", "hfe", "scp", "ipf", "udi", "fdi"});
    }
    if (mgt_ != nullptr && mgt_->kind() == zx::MgtInterface::Kind::Didaktik) {
      return devices::with_flux_extensions({"d80", "d40", "dsk", "hfe", "scp", "ipf", "udi", "fdi"});
    }
    return devices::with_flux_extensions({"mgt", "img", "dsk", "hfe", "scp", "ipf", "udi", "fdi"});
  }

  // The Microdrive slot's drive (0 or 1), if `slot` is one.
  [[nodiscard]] std::optional<std::size_t> mdr_index(std::size_t slot) const {
    for (std::size_t i = 0; i < mdr_count_; ++i) {
      if (slot == mdr_slot_[i]) {
        return i;
      }
    }
    return std::nullopt;
  }
  void load_microdrive(std::size_t m) {
    mdr_in_drive_[m] = mdrs_[m].current();
    if (if1_ == nullptr) {
      return;
    }
    const auto* e = mdrs_[m].current_entry();
    if1_->insert(static_cast<int>(m), e != nullptr ? e->value : nullptr);
  }

  // The +D's and DISCiPLE's second drive.
  void load_disk2_drive() {
    disk2_in_drive_ = disks2_.current();
    if (auto* drive = second_drive()) {
      const auto* e = disks2_.current_entry();
      drive->disk = e != nullptr ? e->value : nullptr;
      return;
    }
    if (mgt_ == nullptr) {
      return;
    }
    if (const auto* e = disks2_.current_entry()) {
      mgt_->insert(1, e->value);
    } else {
      mgt_->eject(1);
    }
  }

  // The Interface 2 cartridge in the port, or none: its ROM in place of the machine's (in each ROM bank: its ROMCS
  // holds them all off; an 8K one shows twice), and with `power` the machine switched off and on. On a ZXC board the
  // machine keeps its ROM, and the cartridge pages its banks over it.
  void load_cartridge(bool power) {
    cart_in_port_ = carts_.current();
    if (auto* dock = machine_->dock()) {
      load_dock(*dock, power);
      return;
    }
    std::vector<std::uint8_t> image = rom_;
    std::unique_ptr<zx::ZxcCartridge> zxc;
    if (const auto* e = carts_.current_entry()) {
      if (const auto board = zxc_board()) {
        zxc = std::make_unique<zx::ZxcCartridge>(*board, e->value,
                                                 static_cast<std::uint32_t>(machine_->ula().clock_speed));
      } else {
        std::vector<std::uint8_t> bank(0x4000);
        for (std::size_t i = 0; i < bank.size(); ++i) {
          bank[i] = e->value[i % e->value.size()];
        }
        image.clear();
        for (std::size_t b = 0; b < std::max<std::size_t>(1, rom_.size() / 0x4000); ++b) {
          image.insert(image.end(), bank.begin(), bank.end());
        }
      }
    }
    machine_->init_rom(image);
    machine_->set_zxc(std::move(zxc));
    if (power) {
      machine_->reset_line();  // (as the Power button: the Z80 itself, then the machine)
      machine_->hard_reset();
    }
  }

  // A Timex cartridge in the 2068s' connector, or none, and with `power` the machine switched off and on.
  void load_dock(zx::TimexDock& dock, bool power) {
    dock.remove();
    if (const auto* e = carts_.current_entry()) {
      dock.insert(e->value);
    }
    machine_->rebuild_memory_map();
    if (power) {
      machine_->reset_line();
      machine_->hard_reset();
    }
  }

  // The queue a disk slot holds: drive 1's (slot 1), or the second drive's.
  [[nodiscard]] const emu::MediaQueue<std::shared_ptr<devices::FluxDisk>>* disk_queue(std::size_t slot) const {
    if (slot == 1 && has_disk_) {
      return &disks_;
    }
    return slot == d2_slot_ ? &disks2_ : nullptr;
  }

  void load_disk_drive() {
    if (!has_disk_) {
      return;
    }
    disk_in_drive_ = disks_.current();
    const auto* e = disks_.current_entry();
    if (mgt_ != nullptr) {
      if (e != nullptr) {
        mgt_->insert(0, e->value);
      } else {
        mgt_->eject(0);
      }
      return;
    }
    if (auto* plus3 = dynamic_cast<zx::Plus3Disk*>(machine_->disk())) {
      const bool wide = machine_->config().plus3_35_drive || (e != nullptr && needs_three_and_a_half(*e->value));
      if (wide != plus3->three_and_a_half()) {
        plus3->set_three_and_a_half(wide);
        if (!machine_->config().plus3_35_drive) {
          machine_->message(wide ? "An 80-track disk: drive A works as a 3.5\" drive while it is in"
                                 : "Drive A is the 3\" drive again");
        }
      }
    }
    if (e != nullptr) {
      machine_->disk()->insert(e->value);
    } else {
      machine_->disk()->eject();
    }
  }

  // ZXHawk's Insert Next/Previous Tape/Disk: on the press, the neighbouring entry of the queue
  // goes in (wrapping round), at the start of the frame.
  void media_buttons(const InputFrame& input) {
    for (std::size_t i = 0; i < media_controls_.size(); ++i) {
      const int index = media_controls_[i];
      const bool down = index >= 0 && input.pressed(static_cast<std::size_t>(index));
      const bool pressed = down && media_buttons_[i] == 0;
      media_buttons_[i] = down ? 1 : 0;
      if (!pressed) {
        continue;
      }
      const bool next = i % 2 == 0;
      if (i < 2) {
        if (const auto n = tapes_.neighbour(next)) {
          select(0, n);
        }
      } else if (has_disk_) {
        if (const auto n = disks_.neighbour(next)) {
          select(1, n);
        }
      }
    }
  }

  // ---- Disassembler and Tracer ----

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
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
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      machine_->cpu().TraceCallback = nullptr;
      return;
    }
    machine_->cpu().TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto& cpu = machine_->cpu();
      const auto pc = cpu.reg16(zx::Cpu::PCl, zx::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu.reg16(zx::Cpu::SPl, zx::Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  // The CPU's view of memory, without side effects (contention, floating bus).
  // What the CPU would read (a paged-in +D or DISCiPLE included: the code the trace shows is the code that runs),
  // without being a read
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek_memory(a); };
  }

  // ---- OnScreenKeyboard ----

  // The model's own keyboard (hardware/keyboards), or the one chosen in the settings: a 48K with
  // the Spectrum+ keyboard is a "48K+".
  [[nodiscard]] zx::KeyboardModel keyboard() const {
    if (keyboard_ == "48k") {
      return zx::KeyboardModel::Rubber48;
    }
    if (keyboard_ == "plus") {
      return zx::KeyboardModel::Plus;
    }
    if (keyboard_ == "plus2") {
      return zx::KeyboardModel::Plus2;
    }
    if (keyboard_ == "plus3") {
      return zx::KeyboardModel::Plus3;
    }
    if (keyboard_ == "timex2068") {
      return zx::KeyboardModel::Timex2068;
    }
    if (keyboard_ == "timex2048") {
      return zx::KeyboardModel::Timex2048;
    }
    if (keyboard_ == "tk90x") {
      return zx::KeyboardModel::TK90X;
    }
    if (keyboard_ == "tk95") {
      return zx::KeyboardModel::TK95;
    }
    if (keyboard_ == "inves") {
      return zx::KeyboardModel::Inves;
    }
    if (keyboard_ == "gama") {
      return zx::KeyboardModel::DidaktikGama;
    }
    if (keyboard_ == "didaktikm") {
      return zx::KeyboardModel::DidaktikM;
    }
    if (keyboard_ == "hobbit") {
      return zx::KeyboardModel::Hobbit;
    }
    if (keyboard_ == "pc") {
      return zx::KeyboardModel::AtmPc;
    }
    if (keyboard_ == "elwro") {
      return zx::KeyboardModel::Elwro;
    }
    if (keyboard_ == "byte") {
      return zx::KeyboardModel::PevmByte;
    }
    if (keyboard_ == "profi") {
      return zx::KeyboardModel::ProfiPc;
    }
    switch (machine_->type()) {
    case MachineType::Profi: return zx::KeyboardModel::ProfiPc;
    case MachineType::TimexTC2048: return zx::KeyboardModel::Timex2048;
    case MachineType::DidaktikM:
    case MachineType::DidaktikKompakt: return zx::KeyboardModel::DidaktikM;
    case MachineType::Hobbit: return zx::KeyboardModel::Hobbit;
    case MachineType::AtmTurbo2:
    case MachineType::AtmTurbo2Plus: return zx::KeyboardModel::AtmPc;
    case MachineType::Elwro800: return zx::KeyboardModel::Elwro;
    case MachineType::PevmByte:
      return zx::KeyboardModel::PevmByte;
    case MachineType::HC91:
    case MachineType::HC2000:
    case MachineType::HC128: return zx::KeyboardModel::Plus;
    case MachineType::TK90X: return zx::KeyboardModel::TK90X;
    case MachineType::TK95: return zx::KeyboardModel::TK95;
    case MachineType::InvesPlus: return zx::KeyboardModel::Inves;
    case MachineType::DidaktikGama: return zx::KeyboardModel::DidaktikGama;
    case MachineType::TimexTC2068:
    case MachineType::TimexTS2068: return zx::KeyboardModel::Timex2068;
    case MachineType::ZX128: return zx::KeyboardModel::Plus;
    case MachineType::ZX128Plus2: return zx::KeyboardModel::Plus2;
    case MachineType::ZX128Plus2a:
    case MachineType::ZX128Plus3: return zx::KeyboardModel::Plus3;
    default: return zx::KeyboardModel::Rubber48;  // 16K, 48K, the Pentagon and the Scorpion
    }
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return zx::keyboard_rows(keyboard()); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {std::string(zx::keyboard_shape(keyboard()))}; }

  // ---- DriveActivity ----

  // The +3's 3" drive, or the Pentagon's or Scorpion's 3.5" (5.25" set aside: it has no samples of its own).
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    if (!has_disk_) {
      return {};
    }
    if (mgt_ != nullptr) {
      const auto& d = mgt_->drive(0);
      return {{"3.5inch", d.motor_on, d.disk != nullptr, d.steps_taken, 3}};
    }
    const auto& d = machine_->disk()->drive();
    if (const auto* second = second_drive()) {
      return {{"5.25inch", d.motor_on, d.disk != nullptr, d.steps_taken, 6},
              {"5.25inch", second->motor_on, second->disk != nullptr, second->steps_taken, 6}};
    }
    const bool plus3 = machine_->type() == MachineType::ZX128Plus3;
    const auto* plus3_disk = dynamic_cast<const zx::Plus3Disk*>(machine_->disk());
    const bool three_inch = plus3 && plus3_disk != nullptr && !plus3_disk->three_and_a_half();
    return {{three_inch ? "3inch" : "3.5inch", d.motor_on, d.disk != nullptr, d.steps_taken, three_inch ? 12 : 6}};
  }

  // ---- SnapshotExport ----

  [[nodiscard]] std::vector<std::uint8_t> tape_loading_screen() const override {
    return tape_screen_valid_ ? std::vector<std::uint8_t>(tape_screen_.begin(), tape_screen_.end())
                              : std::vector<std::uint8_t>{};
  }
  void arm_load_capture(bool armed) override {
    const int block = load_.block;
    const bool block_done = load_.block_done;
    load_ = {};
    load_.block = block;  // (where the tape watch had got to)
    load_.block_done = block_done;
    if (armed) {
      // the buffers now, outside the frames: a capture, the copy kept, the screen
      load_.armed = true;
      machine_->request_capture();  // allocates the machine's capture, which rearm_capture reuses
      load_.latest = zx::Snapshot{};
      // shaped as the machine's captures are (copy_capture then reuses them)
      for (std::size_t b = 0; b < 8; ++b) {
        load_.latest->banks[b] = std::vector<std::uint8_t>(0x4000, 0);
      }
      load_.latest->ay_registers = std::array<std::uint8_t, 16>{};

      machine_->capture_pending_ = false;  // armed, not asked for yet
    }
  }
  [[nodiscard]] bool load_capture_armed() const override { return load_.armed; }
  [[nodiscard]] std::optional<LoadCapture> take_load_capture() override {
    if (!load_.ready || !load_.latest) {
      return std::nullopt;
    }
    LoadCapture out;
    out.snapshot = zx::write_z80(*load_.latest);
    out.loading_screen = tape_loading_screen();
    out.next_block = load_.latest_next;
    load_.ready = false;
    load_.have_capture = false;
    return out;
  }

  // A .z80, which every emulator reads; SZX with a Multiface or a +D fitted, as a .z80 can't hold their RAM and paging.
  [[nodiscard]] std::string snapshot_extension() const override {
    const auto* mgt = machine_->mgt();
    const bool plus_d = mgt != nullptr && mgt->kind() == zx::MgtInterface::Kind::PlusD;
    return machine_->multiface() != nullptr || plus_d ? "szx" : "z80";
  }
  void request_snapshot() override { machine_->request_capture(); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> take_snapshot() override {
    auto s = machine_->take_capture();
    if (!s) {
      return std::nullopt;
    }
    return snapshot_extension() == "szx" ? zx::write_szx(*s) : zx::write_z80(*s);
  }

  // ---- InputRecording (RZX) ----

  [[nodiscard]] std::string recording_format() const override { return "RZX"; }
  [[nodiscard]] std::string recording_extension() const override { return "rzx"; }
  [[nodiscard]] std::size_t recording_slot() const override { return rzx_slot_; }

  [[nodiscard]] Playback playback() const override {
    Playback out;
    if (!rzx_) {
      return out;
    }
    out.loaded = true;
    out.playing = machine_->rzx_mode == zx::SpectrumBase::RzxMode::Playing;
    out.frame = rzx_->played;
    out.frames = rzx_->total;
    out.out_of_step = rzx_->out_of_step;
    out.creator = rzx_->file.creator;
    if (rzx_->file.creator_major != 0 || rzx_->file.creator_minor != 0) {
      out.creator += " " + std::to_string(rzx_->file.creator_major) + "." + std::to_string(rzx_->file.creator_minor);
    }
    return out;
  }

  void stop_playback() override {
    if (machine_->rzx_mode == zx::SpectrumBase::RzxMode::Playing) {
      rzx_stop("RZX playback stopped: carrying on live");
    }
  }

  bool start_recording() override {
    if (machine_->rzx_mode == zx::SpectrumBase::RzxMode::Playing || load_.armed) {
      return false;
    }
    rec_.emplace();
    rec_->file.creator = "Vitrine";
    rec_->file.creator_minor = 1;
    rec_->awaiting_snapshot = true;
    machine_->start_rzx_recording();
    return true;
  }
  bool take_over_recording() override {
    if (!rzx_ || machine_->rzx_mode != zx::SpectrumBase::RzxMode::Playing) {
      return false;
    }
    // the recording up to here: the segments begun, the frames played of the last
    const auto& r = *rzx_;
    rec_.emplace();
    auto& file = rec_->file;
    file.creator = "Vitrine";
    file.creator_minor = 1;
    std::size_t inputs = 0;
    for (std::uint32_t seg = 0; seg <= r.segment && seg < r.file.segments.size(); ++seg) {
      auto segment = r.file.segments[seg];
      if (seg == r.segment) {
        segment.frames.resize(std::min<std::size_t>(r.frame, segment.frames.size()));
      }
      // the values move: each frame's own, end to end (a repeated frame gets its copy)
      for (auto& frame : segment.frames) {
        const auto from = r.file.inputs.begin() + frame.in_offset;
        frame.in_offset = static_cast<std::uint32_t>(file.inputs.size());
        file.inputs.insert(file.inputs.end(), from, from + frame.in_count);
      }
      inputs = file.inputs.size();
      file.segments.push_back(std::move(segment));
    }
    rec_->pending_start = inputs;
    rec_->marks.push_back({counters_.frame, file.inputs.size(), rec_->pending_start,
                           file.segments.empty() ? 0 : file.segments.back().frames.size(), file.segments.size()});
    if (file.segments.empty()) {
      rec_.reset();
      return false;
    }
    machine_->continue_rzx_recording();
    machine_->message("RZX: recording on from frame " + std::to_string(r.played));
    return true;
  }
  [[nodiscard]] bool recording() const override { return rec_.has_value(); }
  [[nodiscard]] std::uint64_t recorded_frames() const override { return rec_ ? rec_->file.frame_count() : 0; }

  void collect_recorded_frame() override {
    if (!rec_) {
      return;
    }
    auto& m = *machine_;
    if (rec_->awaiting_snapshot && m.capture_ready()) {
      // a segment starts: at the recording's start, or after a reset
      zx::Snapshot snap;
      m.copy_capture(snap);
      zx::RzxSegment segment;
      if (snap.ulaplus || snap.multiface || snap.plus_d) {
        // a .z80 can't hold the ULAplus palette, the Multiface or the +D; SZX (PLTT, MFCE, PLSD) can, and RZX players
        // read it
        segment.snapshot_ext = "szx";
        segment.snapshot = zx::write_szx(snap);
      } else {
        segment.snapshot_ext = "z80";
        segment.snapshot = zx::write_z80(snap);
      }
      // a restart after a reset drops the last segment's unfinished frame
      rec_->file.inputs.resize(rec_->pending_start);
      rec_->file.segments.push_back(std::move(segment));
      rec_->pending_start = rec_->file.inputs.size();
      rec_->awaiting_snapshot = false;
    }
    auto& r = *rec_;
    if (!r.file.segments.empty()) {
      // an RZX frame ends at the first instruction boundary after the interrupt, early in the next
      // of the machine's frames: its port values are what was pending, and this frame's up to there
      const auto base = r.file.inputs.size();
      r.file.inputs.insert(r.file.inputs.end(), m.rzx_rec.begin(), m.rzx_rec.begin() + static_cast<std::ptrdiff_t>(m.rzx_rec_count));
      for (std::size_t k = 0; k < m.rzx_rec_splits; ++k) {
        const auto end = base + m.rzx_rec_ends[k].values;
        if (end - r.pending_start > 0xFFFE) {
          r.overflow = true;
        }
        zx::RzxFrame frame;
        frame.fetches = m.rzx_rec_ends[k].fetches;
        frame.in_offset = static_cast<std::uint32_t>(r.pending_start);
        frame.in_count = static_cast<std::uint16_t>(std::min<std::size_t>(end - r.pending_start, 0xFFFE));
        r.file.segments.back().frames.push_back(frame);
        r.pending_start = end;
      }
      m.rzx_rec_splits = 0;
      r.marks.push_back({counters_.frame, r.file.inputs.size(), r.pending_start, r.file.segments.back().frames.size(),
                         r.file.segments.size()});
    }
    m.rzx_rec_count = 0;
    if (m.rzx_rec_overflow) {
      rec_->overflow = true;
    }
    if (m.rzx_restart_segment) {
      // the machine was reset: the next segment starts from a snapshot after it
      m.rzx_restart_segment = false;
      rec_->awaiting_snapshot = true;
    }
  }

  Finished finish_recording() override {
    Finished out;
    if (!rec_) {
      out.error = "not recording";
      return out;
    }
    machine_->rzx_mode = zx::SpectrumBase::RzxMode::Off;
    machine_->capture_anywhere_ = false;
    machine_->capture_pending_ = false;
    machine_->rzx_rec = {};
    if (rec_->overflow) {
      out.error = "a frame read more ports than an RZX file can hold";
    } else if (rec_->file.frame_count() == 0) {
      out.error = "nothing was recorded";
    } else {
      out.file = zx::write_rzx(rec_->file);
    }
    rec_.reset();
    return out;
  }

  // ---- DiskInfo ----

  // (the +D and the DISCiPLE have two drives; the Interface 1's two Microdrives with slots follow the disk drives)
  [[nodiscard]] int floppy_drives() const { return !has_disk_ ? 0 : mgt_ != nullptr || second_drive() != nullptr ? 2 : 1; }
  [[nodiscard]] int disk_drives() const override {
    return floppy_drives() + (if1_ != nullptr ? static_cast<int>(mdr_count_) : 0);
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    const int m = drive - floppy_drives();
    return if1_ != nullptr && m >= 0 && m < static_cast<int>(mdr_count_) ? "mdr" + std::to_string(m + 1)
                                                                          : std::string();
  }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (const int m = drive - floppy_drives(); if1_ != nullptr && m >= 0) {
      return {0, if1_->motor(m)};
    }
    if (!has_disk_) {
      return {};
    }
    const auto& d = mgt_ != nullptr                              ? mgt_->drive(drive & 1)
                    : drive == 1 && second_drive() != nullptr ? *second_drive()
                                                                 : machine_->disk()->drive();
    return {d.current_cylinder(), d.motor_on};
  }
  // Analysed once per disk (it reads every track twice); a disk the machine writes to keeps its first
  // report until it goes back in.
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (const int m = drive - floppy_drives(); if1_ != nullptr && m >= 0 && m < static_cast<int>(mdr_count_)) {
      // a Microdrive's cartridge: its catalogue, read once while it stays in
      const auto* e = mdrs_[static_cast<std::size_t>(m)].current_entry();
      if (e == nullptr) {
        return std::nullopt;
      }
      auto& cached = mdr_report_[static_cast<std::size_t>(m)];
      if (cached.first != e->value.get()) {
        cached = {e->value.get(), zx::mdr_report(*e->value, e->name)};
      }
      return cached.second;
    }
    const auto d = static_cast<std::size_t>(floppy_drives() > 1 ? drive & 1 : 0);
    const devices::FluxDisk* disk = !has_disk_                              ? nullptr
                                    : mgt_ != nullptr                       ? mgt_->drive(static_cast<int>(d)).disk.get()
                                    : d == 1 && second_drive() != nullptr ? second_drive()->disk.get()
                                                                            : machine_->disk()->disk();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();  // (re-read once the machine has written to it)
      std::string name;
      const auto& queue = d == 0 ? disks_ : disks2_;
      if (queue.current() && *queue.current() < queue.entries().size()) {
        name = queue.entries()[*queue.current()].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override {
    auto* disk = machine_->disk();
    return machine_->tape().playing() || (disk != nullptr && disk->drive_light()) || (mgt_ != nullptr && mgt_->motor()) ||
           (if1_ != nullptr && if1_->any_motor());
  }
  [[nodiscard]] std::string light_label() const override {
    auto* disk = machine_->disk();
    if (if1_ != nullptr && if1_->any_motor()) {
      return "Microdrive";
    }
    return (disk != nullptr && disk->drive_light()) || (mgt_ != nullptr && mgt_->motor()) ? "Disk" : "Tape";
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return machine_->tape().loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->tape().playing(); }
  [[nodiscard]] int current_block() const override { return machine_->tape().deck().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    const auto& deck = machine_->tape().deck();
    for (std::size_t i = 0; i < deck.blocks().size(); ++i) {
      const auto& b = deck.blocks()[i];
      out.push_back(describe_block(b));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->tape().deck().elapsed_tstates()) / kTapeClock;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->tape().deck().length_tstates()) / kTapeClock;
  }
  static constexpr double kTapeClock = 3'500'000.0;  // the tape formats' T-states
  // What the ROM would say about a block ("Program: name", "Bytes: name"), else its kind and first
  // descriptive entry.
  static std::string describe_block(const devices::TapeBlock& b) {
    const auto& d = b.data;
    if (d.size() == 19 && d[0] == 0x00) {
      static constexpr const char* kTypes[] = {"Program", "Number array", "Character array", "Bytes"};
      std::string name(reinterpret_cast<const char*>(d.data() + 2), 10);
      while (!name.empty() && name.back() == ' ') {
        name.pop_back();
      }
      return std::string(d[1] < 4 ? kTypes[d[1]] : "Header") + ": " + name;
    }
    if (!d.empty()) {
      const auto bytes = std::to_string(d.size() >= 2 ? d.size() - 2 : d.size());
      return d[0] == 0xFF ? "Data, " + bytes + " bytes" : std::string(devices::tape_block_type_name(b.type)) + ", " + bytes + " bytes";
    }
    std::string text = devices::tape_block_type_name(b.type);
    for (const auto& [kind, value] : b.info) {
      if (kind != devices::TapeInfo::BlockId) {
        text += " - " + value;
        break;
      }
    }
    return text;
  }

  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->tape().deck().recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  [[nodiscard]] std::string loader() const override {
    return devices::tape_protection_name(devices::detect_tape_protection(machine_->tape().deck().blocks()));
  }

  // The tape as programs and blocks, for the tape panel.
  [[nodiscard]] std::vector<TapeDeckStatus::Block> block_details() const override {
    std::vector<TapeDeckStatus::Block> out;
    auto& deck = machine_->tape().deck();
    const auto& blocks = deck.blocks();
    int program = -1;
    std::string program_name;
    std::optional<std::pair<int, int>> pending_screen;  // a Bytes header for the next data block: (length, address)
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const auto& b = blocks[i];
      TapeDeckStatus::Block d;
      d.type = devices::tape_block_type_name(b.type);
      d.title = describe_block(b);
      const auto& data = b.data;
      const bool header = data.size() == 19 && data[0] == 0x00;
      // a new program: a ROM header naming a Program, a TZX group, or the start of the tape
      if (header && data[1] == 0) {
        program_name = d.title.substr(d.title.find(':') + 2);
        d.starts_program = true;
      } else if (b.type == devices::TapeBlockType::GroupStart) {
        program_name = "Group";
        for (const auto& [kind, value] : b.info) {
          if (kind != devices::TapeInfo::BlockId) {
            program_name = value;
          }
        }
        d.starts_program = true;
      } else if (program < 0) {
        program_name = "Start of tape";
        d.starts_program = true;
      }
      if (d.starts_program) {
        ++program;
      }
      d.program = program;
      d.program_name = program_name;
      if (header) {
        const int length = data[12] | (data[13] << 8);
        const int address = data[14] | (data[15] << 8);
        pending_screen = data[1] == 3 ? std::optional<std::pair<int, int>>({length, address}) : std::nullopt;
      } else if (!data.empty() && data[0] == 0xFF) {
        d.screen = pending_screen && pending_screen->first == 6912 && pending_screen->second == 16384;
        pending_screen.reset();
      }
      if (data.size() >= 2 && (header || data[0] == 0xFF)) {
        std::uint8_t x = 0;
        for (const auto v : data) {
          x ^= v;
        }
        d.checksum_ok = x == 0;
      }
      for (const auto& [kind, value] : b.info) {
        if (kind != devices::TapeInfo::BlockId) {
          d.fields.emplace_back(devices::tape_info_name(kind), value);
        }
      }
      const bool pause_listed = std::ranges::any_of(d.fields, [](const auto& f) { return f.first.find("Pause") != std::string::npos; });
      if (b.pause_ms > 0 && !pause_listed) {
        d.fields.emplace_back("Pause after", std::to_string(b.pause_ms) + " ms");
      }
      d.start_seconds = static_cast<double>(deck.block_start_tstates(static_cast<int>(i))) / kTapeClock;
      d.length_seconds =
          static_cast<double>(deck.block_start_tstates(static_cast<int>(i) + 1) - deck.block_start_tstates(static_cast<int>(i))) /
          kTapeClock;
      out.push_back(std::move(d));
    }
    return out;
  }

  ControllerDefinition controller_def_;
  std::unique_ptr<zx::SpectrumBase> machine_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  bool interrupt_taken_ = false;
  zx::SpectrumBase::Controls controls_;
  FrameCounters counters_;
  int clock_ = 0;
  int frame_length_ = 1;
  bool blend_ = true;
  std::string osd_ = "Medium";
  std::string keyboard_ = "auto";  // Settings: which keyboard the on-screen keyboard shows
  MessageSink message_;
  bool has_disk_ = false;
  bool beta_ = false;  // a Beta 128 (the Pentagon's, the Scorpion's, or the interface): TR-DOS disks
  zx::MgtInterface* mgt_ = nullptr;  // the +D or DISCiPLE, when fitted (the machine owns it)
  int red_button_ = -1;  // the Multiface's
  int inhibit_button_ = -1;  // the DISCiPLE's
  int snapshot_button_ = -1;         // its control
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};  // the disk each report_ describes (per drive)
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_;

  std::vector<MediaSlot> media_slots_;

  // The automatic capture as a tape loads (SnapshotExport::arm_load_capture).
  struct LoadCaptureState {
    bool armed = false;
    bool ready = false;
    int block = -1;          // the deck's block, and whether its data had finished, last frame
    bool block_done = false;
    bool pending = false;    // a capture asked for (at a data block's end)
    int pending_next = -1;
    std::optional<zx::Snapshot> latest;  // the last capture made
    bool have_capture = false;
    int latest_next = -1;
    int stopped_frames = 0;
    bool played = false;
    std::uint64_t flash_loads = 0;
  } load_;



  // The loading screen as the tape left it (tape_loading_screen): what is on screen each time a tape
  // block's data ends, if it is a picture (its attributes not all one value). The last of them is
  // complete however the loader drew it (in one go, in parts, line by line) and not yet touched by
  // the game.
  std::array<std::uint8_t, 6912> tape_screen_{};
  bool tape_screen_valid_ = false;

  // Once a frame with a tape in: the loading screen at each block's end; and, armed, a capture each
  // time (at the next instruction in RAM), done when the tape has stopped after playing.
  void tape_frame() {
    auto& l = load_;
    if (l.armed && l.pending && machine_->capture_ready()) {
      machine_->copy_capture(*l.latest);
      l.pending = false;
      l.have_capture = true;
      l.latest_next = l.pending_next;
    }
    auto& tape = machine_->tape();
    auto& deck = tape.deck();
    const auto& blocks = deck.blocks();
    const int index = deck.current_block();
    const bool playing = tape.playing();
    // a flash-loaded block counts as played (the tape moved on without its motor running)
    l.played = l.played || playing || machine_->flash_loads() != l.flash_loads;
    const bool flashed = machine_->flash_loads() != l.flash_loads;
    l.flash_loads = machine_->flash_loads();
    // has this block's data (all but its trailing pause) gone by?
    bool done = false;
    if (index >= 0 && index < static_cast<int>(blocks.size())) {
      const auto& b = blocks[static_cast<std::size_t>(index)];
      const int periods = static_cast<int>(b.periods.size());
      // into its last period, the pause (a block without one ends when the next begins)
      done = b.pause_tstates > 0 && periods > 0 && deck.position() >= periods - 1;
    }
    const auto finished = [&](int which) {
      if (which < 0 || which >= static_cast<int>(blocks.size())) {
        return;
      }
      const auto size = blocks[static_cast<std::size_t>(which)].data.size();
      if (size == 0) {
        return;
      }
      // the screen on show (bank 5, or 7 when a 128 shows its shadow screen; a 48K's first)
      const auto t = machine_->type();
      const bool is48 = zx::is_48k_layout(t);
      const auto& bank = is48 ? machine_->ram[0] : machine_->shadow_paged ? machine_->ram[7] : machine_->ram[5];
      const auto attributes = bank.begin() + 6144;
      if (std::any_of(attributes, bank.begin() + 6912, [&](std::uint8_t a) { return a != *attributes; })) {
        std::copy_n(bank.begin(), 6912, tape_screen_.begin());
        tape_screen_valid_ = true;
      }
      if (l.armed) {
        machine_->rearm_capture();
        l.pending = true;
        l.pending_next = which + 1;
      }
    };
    if (index != l.block) {
      if (!l.block_done) {
        // it ended between frames; flash-loaded, perhaps several blocks did: the last of them counts
        finished(flashed ? machine_->last_flash_block() : l.block);
      }
      l.block = index;
      l.block_done = false;
    }
    if (playing && done && !l.block_done) {
      finished(index);
      l.block_done = true;
    }
    // done once the tape has stayed stopped for 10 seconds (a loader may stop it between its parts:
    // Robocop's for nearly 7); still armed, so if it plays again a later capture follows
    l.stopped_frames = l.played && !playing ? l.stopped_frames + 1 : 0;
    if (l.armed && l.stopped_frames >= 500 && l.have_capture && !l.pending) {
      l.ready = true;
    }
  }
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  emu::MediaQueue<std::shared_ptr<devices::FluxDisk>> disks_;
  std::optional<std::string> snapshot_name_;
  std::optional<std::size_t> tape_in_drive_, disk_in_drive_;  // which entries the drives were loaded with
  emu::MediaQueue<std::shared_ptr<devices::FluxDisk>> disks2_;  // the +D's and DISCiPLE's second drive
  std::optional<std::size_t> disk2_in_drive_;
  emu::MediaQueue<std::vector<std::uint8_t>> carts_;  // Interface 2 cartridges
  std::string if2_board_ = "Sinclair";              // what they're built on (the sync setting)
  [[nodiscard]] std::optional<zx::ZxcCartridge::Board> zxc_board() const {
    if (if2_board_ == "ZXC2") {
      return zx::ZxcCartridge::Board::Zxc2;
    }
    if (if2_board_ == "ZXC3") {
      return zx::ZxcCartridge::Board::Zxc3;
    }
    if (if2_board_ == "ZXC4") {
      return zx::ZxcCartridge::Board::Zxc4;
    }
    return std::nullopt;
  }
  std::optional<std::size_t> cart_in_port_;
  std::size_t cart_slot_ = static_cast<std::size_t>(-1);
  std::size_t hdd_slot_ = static_cast<std::size_t>(-1);  // an ATM Turbo 2's
  std::unique_ptr<devices::AtaImage> hdd_;
  std::uint64_t hdd_hash_ = 0;
  std::string hdd_name_;
  std::vector<std::uint8_t> rom_;  // the machine's own ROM (its firmware), for when the cartridge comes out
  std::size_t d2_slot_ = static_cast<std::size_t>(-1);
  // the Interface 1's Microdrives (up to eight, mdr_count_ of them chained): their queues, slots, and which entries
  // the drives hold
  std::size_t mdr_count_ = 0;
  zx::Interface1* if1_ = nullptr;
  std::array<emu::MediaQueue<std::shared_ptr<zx::MicrodriveCartridge>>, 8> mdrs_;
  std::array<std::size_t, 8> mdr_slot_ = [] {
    std::array<std::size_t, 8> a{};
    a.fill(static_cast<std::size_t>(-1));
    return a;
  }();
  std::array<std::optional<std::size_t>, 8> mdr_in_drive_;
  mutable std::array<std::pair<const zx::MicrodriveCartridge*, DiskInfo::Report>, 8> mdr_report_{};
  // Insert Next Tape, Insert Previous Tape, Insert Next Disk, Insert Previous Disk: control index,
  // and whether each was down last frame (in the state, so a held button acts once)
  std::array<int, 4> media_controls_{-1, -1, -1, -1};
  std::array<std::uint8_t, 4> media_buttons_{};
  std::size_t snapshot_slot_ = 0;
  std::size_t rzx_slot_ = 0;

  // An RZX recording in its slot, playing (machine RzxMode::Playing) or played out. Which recording
  // (its hash) and where it is are in the state; the file is not.
  struct RzxPlay {
    zx::Rzx file;
    std::vector<std::optional<zx::Snapshot>> snapshots;  // each segment's, decoded
    std::string name;
    std::uint64_t hash = 0;
    std::uint64_t total = 0;
    std::uint32_t segment = 0, frame = 0;  // the next frame to play
    std::uint64_t played = 0;
    bool out_of_step = false;
    bool spin05 = false;  // made by SPIN 0.5, whose quirks Fuse works around (rzx_played_frame)
    bool spin_saving = false;  // SPIN 0.5 saving to tape: its frames' leftover values are dropped
    bool cmos = false;         // made by Spectaculator before 6.25, with a CMOS Z80
    bool cpu_hint = false;     // Spectaculator 6.25 or later: its CPU was the user's choice
    bool old_fuse = false;     // Fuse before 0.7, which lost R's top bit when loading a snapshot
  };
  std::optional<RzxPlay> rzx_;

  // An RZX recording being made: its frames so far and the port values of the one under way (from
  // pending_start). After each of the machine's frames, a mark of how far it had got: a savestate
  // loaded while recording winds it back to the state's frame.
  struct RzxRecord {
    // (user-provided: optional<RzxRecord>::emplace() is checked while the class is still incomplete, and Clang
    // finds a defaulted constructor's member initialisers unusable there)
    RzxRecord() {}
    zx::Rzx file;
    std::size_t pending_start = 0;
    struct Mark {
      std::uint64_t frame;
      std::size_t inputs, pending_start, frames, segments;  // frames: in the last segment
    };
    std::vector<Mark> marks;
    bool awaiting_snapshot = false;
    bool overflow = false;
  };
  std::optional<RzxRecord> rec_;

  void load_rzx(const std::vector<std::uint8_t>& image, std::string name, std::uint64_t hash) {
    if (rec_) {
      throw std::runtime_error("an RZX recording is being made: finish it first");
    }
    RzxPlay play;
    try {
      play.file = zx::read_rzx(image);
      for (const auto& segment : play.file.segments) {
        play.snapshots.push_back(segment.snapshot.empty() ? std::nullopt
                                                          : std::optional<zx::Snapshot>(zx::read_rzx_snapshot(segment)));
      }
    } catch (const zx::RzxError& e) {
      throw std::runtime_error(e.what());
    } catch (const zx::SnapshotError& e) {
      throw std::runtime_error(std::string("the RZX file's snapshot: ") + e.what());
    }
    // The emulators whose quirks Fuse works around (Fuse's rzx.c), by name and version
    const auto& f = play.file;
    play.spin05 = f.creator == "SPIN 0.5" && f.creator_major == 0 && f.creator_minor == 5;
    const bool spectaculator = f.creator == "Spectaculator";
    // 6.25 brought a choice of CPU; build 550 was its first release, major 62 before it being 6.20
    const bool selectable = f.creator_major > 62 || (f.creator_major == 62 && f.creator_minor >= 550);
    play.cmos = spectaculator && !selectable;
    play.cpu_hint = spectaculator && selectable;
    play.old_fuse = f.creator == "Fuse" && f.creator_major < 7;
    const auto& first = *play.snapshots.front();
    machine_->apply_snapshot(first); // throws if this model can't run it
    if (play.old_fuse) {
      machine_->cpu().Regs[zx::Cpu::R] &= 0x7F;
    }
    // (otherwise the CPU chosen for the machine: a recording of today's Spectaculator doesn't say which it was)
    if (play.cmos) {
      machine_->cpu().Cmos = true;
    }
    // Spectaculator's +D didn't page in at &003A, and its recordings that start at the interrupt show it
    if (machine_->mgt() != nullptr) {
      machine_->mgt()->set_no_irq_paging(spectaculator && first.pc == 0x0038 && first.plus_d && !first.plus_d->paged);
    }
    machine_->draw_screen_now();
    play.name = std::move(name);
    play.hash = hash;
    play.total = play.file.frame_count();
    rzx_ = std::move(play);
    machine_->rzx_mode = zx::SpectrumBase::RzxMode::Playing;
    machine_->rzx_ran_out = false;
    machine_->rzx_carry = false;
    machine_->cpu().FetchCount = 0;
    machine_->message("RZX recording loaded: " + rzx_->name);
  }

  void unload_rzx() {
    if (machine_->rzx_mode == zx::SpectrumBase::RzxMode::Playing) {
      machine_->end_rzx_playback();
    }
    rzx_.reset();
  }

  void rzx_stop(const std::string& why) {
    machine_->end_rzx_playback();
    machine_->message(why);
  }

  // Before a frame: the recording's next frame set up for the machine, or false if none is playing.
  // A segment's snapshot is applied as it starts (the first's was when the recording went in).
  bool rzx_play_frame() {
    if (!rzx_ || machine_->rzx_mode != zx::SpectrumBase::RzxMode::Playing) {
      return false;
    }
    auto& r = *rzx_;
    while (r.segment < r.file.segments.size() && r.frame >= r.file.segments[r.segment].frames.size()) {
      ++r.segment;
      r.frame = 0;
      if (r.segment < r.file.segments.size() && r.snapshots[r.segment]) {
        try {
          machine_->apply_snapshot(*r.snapshots[r.segment]);
          if (r.old_fuse) {
            machine_->cpu().Regs[zx::Cpu::R] &= 0x7F;
          }
        } catch (const std::exception&) {
          rzx_stop("RZX playback stopped: a later snapshot is for another model");
          return false;
        }
        machine_->rzx_mode = zx::SpectrumBase::RzxMode::Playing;
        machine_->cpu().FetchCount = 0;
      }
    }
    if (r.segment >= r.file.segments.size()) {
      rzx_stop("RZX playback finished");
      return false;
    }
    const auto& f = r.file.segments[r.segment].frames[r.frame];
    machine_->rzx_fetches = f.fetches;
    machine_->rzx_in = std::span(r.file.inputs).subspan(f.in_offset, f.in_count);
    machine_->rzx_in_pos = 0;
    machine_->rzx_ran_out = false;
    // the frame after's fetches (for the interrupt just after an EI; see SpectrumBase::rzx_boundary)
    machine_->rzx_next_fetches = 0xFFFFFFFF;
    for (auto seg = r.segment, fr = r.frame + 1; seg < r.file.segments.size(); ++seg, fr = 0) {
      if (fr < r.file.segments[seg].frames.size()) {
        if (seg == r.segment || !r.snapshots[seg]) {
          machine_->rzx_next_fetches = r.file.segments[seg].frames[fr].fetches;
        }
        break;
      }
    }
    return true;
  }

  // After a frame played: every recorded value must have been read, as Fuse (libspectrum) checks,
  // allowing for SPIN 0.5's two quirks as Fuse does. A frame reading more than recorded was caught
  // as it read (rzx_ran_out).
  void rzx_played_frame() {
    auto& r = *rzx_;
    auto& m = *machine_;
    std::size_t left = m.rzx_ran_out ? 0 : m.rzx_in.size() - m.rzx_in_pos;
    if (r.spin05 && !m.rzx_ran_out) {
      // saving to tape through the 48K ROM, SPIN stored values the ROM never reads
      const auto pc = m.cpu().reg16(zx::Cpu::PCl, zx::Cpu::PCh);
      const bool saving = m.type() == MachineType::ZX48 && pc >= 0x04C2 && pc <= 0x053F;
      if (left > 0 && (r.spin_saving || saving)) {
        r.spin_saving = true;
        left = 0;
      }
      if (r.spin_saving && !saving) {
        r.spin_saving = false;
      }
      // a read made just after the frame's boundary, stored in it: the next frame's first
      if (left == 1 && m.rzx_iff1_at_end && !r.spin_saving) {
        m.rzx_carry = true;
        m.rzx_carry_value = m.rzx_in.back();
        left = 0;
      }
    }
    ++r.frame;
    ++r.played;
    if (m.rzx_ran_out || left > 0) {
      r.out_of_step = true;
      std::string why = m.rzx_ran_out ? "read more ports than recorded" : "read fewer ports than recorded";
      if (r.cpu_hint) {
        why += "; it was made with Spectaculator, whose CPU (NMOS or CMOS) was the user's choice";
      }
      rzx_stop("RZX playback is out of step at frame " + std::to_string(r.played) + " (" + why + "): stopped");
    }
  }

  void rzx_sync_state(StateArchive& ar) {
    ar.section("rzx", 2, [&] {
      std::uint64_t hash = rzx_ ? rzx_->hash : 0;
      std::uint32_t segment = rzx_ ? rzx_->segment : 0, frame = rzx_ ? rzx_->frame : 0;
      std::uint64_t played = rzx_ ? rzx_->played : 0;
      bool out_of_step = rzx_ && rzx_->out_of_step;
      ar.sync("hash", hash);
      ar.sync("segment", segment);
      ar.sync("frame", frame);
      ar.sync("played", played);
      ar.sync("out_of_step", out_of_step);
      bool spin_saving = rzx_ && rzx_->spin_saving;
      if (ar.section_version() >= 2) {
        ar.sync("spin_saving", spin_saving);
      }
      if (ar.is_reading()) {
        if (hash != 0 && (!rzx_ || rzx_->hash != hash)) {
          throw StateError("this state is playing an RZX recording that is not loaded");
        }
        if (rzx_) {
          rzx_->segment = segment;
          rzx_->frame = frame;
          rzx_->played = played;
          rzx_->out_of_step = out_of_step;
          rzx_->spin_saving = spin_saving;
        }
      }
    });
  }

  // A savestate loaded while recording: the frames after it go (and the segments begun after it);
  // if the recording's start goes too, it starts again from a snapshot taken now.
  void rzx_rewind_recording() {
    auto& r = *rec_;
    const auto at = counters_.frame;
    while (!r.marks.empty() && r.marks.back().frame > at) {
      r.marks.pop_back();
    }
    machine_->rzx_rec_count = 0;
    machine_->rzx_rec_splits = 0;
    if (r.marks.empty()) {
      // before the recording began: it begins again, from a snapshot taken now
      r = {};
      r.file.creator = "Vitrine";
      r.file.creator_minor = 1;
      r.awaiting_snapshot = true;
      machine_->start_rzx_recording();
      return;
    }
    const auto& m = r.marks.back();
    r.file.segments.resize(m.segments);
    r.file.segments.back().frames.resize(m.frames);
    r.file.inputs.resize(m.inputs);
    r.pending_start = m.pending_start;
    r.awaiting_snapshot = false;
    // the machine goes on with the frame under way (its fetches are in the state)
    machine_->rzx_rec_started = true;
    machine_->rzx_split_pending = true;  // (a frame ended as the state's did)
    machine_->rzx_late_pending = false;
    machine_->capture_pending_ = false;
    machine_->capture_anywhere_ = false;
  }

  std::vector<std::unique_ptr<MemoryDomain>> owned_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

class ZxSpectrumFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "zxspectrum",
        "ZXSpectrum",
        "ZX Spectrum",
        "ZX Spectrum",
        "Asnivor, Alyosha (BizHawk); Vitrine contributors",
        "The ZX Spectrum 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion ZS-256, and "
        "Timex's TC2048, TC2068 and Timex Sinclair 2068. The clones: Microdigital's TK90X and TK95, the Inves "
        "Spectrum+, the Didaktik Gama, M and Kompakt, the Hobbit, MicroART's ATM Turbo, Turbo 2 and 2+, the "
        "Elwro 800 Junior, and ICE Felix's HC-85, HC-90, HC-91 and HC-2000.",
        "Sinclair", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.5 MHz", "Ferranti ULA", "beeper", "48K", "cassette"},
        {"ZXSpectrum16", "", "", "", "16K", ""},
        {"ZXSpectrum128|ZXSpectrum128Plus2", "", "", "beeper, General Instrument AY-3-8912", "128K", ""},
        {"ZXSpectrum128Plus2a", "", "Amstrad gate array", "beeper, General Instrument AY-3-8912", "128K", ""},
        {"ZXSpectrum128Plus3", "", "Amstrad gate array", "beeper, General Instrument AY-3-8912", "128K",
         "cassette, 3-inch disk (NEC uPD765A)"},
        {"Pentagon128", "", "discrete logic", "beeper, Yamaha YM2149F", "128K",
         "cassette, disk (Western Digital WD1793, Beta 128)"},
        {"Scorpion256", "", "discrete logic", "beeper, Yamaha YM2149F", "256K",
         "cassette, disk (Western Digital WD1793, Beta 128)"},
        {"TimexTC2048", "", "Timex SCLD", "", "48K", ""},
        {"TimexTC2068|TimexTS2068", "", "Timex SCLD", "beeper, General Instrument AY-3-8912", "48K",
         "cassette, cartridge"},
        {"MicrodigitalTK90X|MicrodigitalTK95", "Zilog Z80A, 3.58 MHz", "Microdigital ULA", "", "48K", ""},
        {"InvesSpectrumPlus", "Zilog Z80A, 3.55 MHz", "Inves gate array", "", "64K (48K usable)", ""},
        {"DidaktikGama", "", "", "", "80K", "cassette, joystick and printer port (Tesla MHB8255A)"},
        {"DidaktikM", "Zilog Z80A, 4 MHz", "Angstrem T34VG1", "", "48K", ""},
        {"DidaktikKompakt", "Zilog Z80A, 4 MHz", "Angstrem T34VG1", "", "48K",
         "cassette, 3.5-inch disk (Western Digital WD2797), joystick and printer port (Intel 8255)"},
        {"Hobbit", "", "discrete logic", "", "64K", "cassette, 5.25-inch disk (KR1818VG93), network (Intel 8251)"},
        {"AtmTurbo1", "Zilog Z80, 3.5 or 7 MHz", "discrete logic, 64-colour palette",
         "beeper, General Instrument AY-3-8910, DAC", "512K", "cassette, disk (KR1818VG93, Beta 128)"},
        {"AtmTurbo2", "Zilog Z80, 3.5 or 7 MHz", "discrete logic, 64-colour palette",
         "beeper, General Instrument AY-3-8910, DAC", "512K", "cassette, disk (KR1818VG93, Beta 128), IDE hard disk"},
        {"AtmTurbo2Plus", "Zilog Z80, 3.5 or 7 MHz", "discrete logic, 64-colour palette",
         "beeper, General Instrument AY-3-8910, DAC", "1M", "cassette, disk (KR1818VG93, Beta 128), IDE hard disk"},
        {"Elwro800Junior", "", "discrete logic", "", "64K",
         "cassette, two 5.25-inch disks (NEC uPD765A), network (Intel 8251), joystick and printer port (Intel 8255)"},
        {"HC85|HC90", "", "discrete logic", "", "48K", "cassette, disk interface (Intel 8272)"},
        {"HC91", "", "discrete logic", "", "64K", "cassette, disk interface (Intel 8272)"},
        {"HC2000", "", "discrete logic", "", "64K", "cassette, 3.5-inch disk (Intel 8272), serial port"},
        {"Cobra", "", "discrete logic", "", "80K", "cassette, two disks (Intel 8272)"},
        {"Byte", "", "discrete logic", "beeper, KR580VI53", "48K", "cassette"},
        {"Leningrad", "", "discrete logic", "", "48K", "cassette"},
        {"Profi", "", "discrete logic: 512x240 dots, 16 colours from 256", "beeper, Yamaha YM2149F", "1M",
         "cassette, disk (KR1818VG93, Beta 128), hard disk (IDE)"},
        {"Kay1024", "", "discrete logic", "beeper, Yamaha YM2149F", "1M", "cassette, disk (KR1818VG93, Beta 128)"},
        {"HC128", "", "discrete logic", "beeper, General Instrument AY-3-8912", "128K", "cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"zx.rom48",
         "ZX Spectrum 48K ROM",
         true,
         {{"5ea7c2b824672e914525d1d5c419d71b84a426a2", 16384, "48K ROM", KnownDump::Status::Ideal}}},
        {"zx.rom128",
         "ZX Spectrum 128 ROM",
         true,
         {{"16375d42ea109b47edded7a16028de7fdb3013a1", 32768, "128 ROM", KnownDump::Status::Ideal}}},
        {"zx.romplus2",
         "ZX Spectrum +2 ROM",
         true,
         {{"8cafb292af58617907b9e6b9093d3588a75849b8", 32768, "+2 ROM", KnownDump::Status::Ideal}}},
        {"zx.romplus2a",
         "ZX Spectrum +2A/+3 ROM",
         true,
         {{"929bf1a5e5687ebd8d7245f9b513a596c0ec21a4", 65536, "+2A/+3 ROM v4.1", KnownDump::Status::Ideal}}},
        {"zx.rompentagon",
         "Pentagon 128 ROM (for the Pentagon model)",
         false,
         {{"a584272f21dc82c14b7d4f1ed440e23a976e71f0", 32768, "Pentagon 128 ROM", KnownDump::Status::Ideal}}},
        {"zx.romtrdos",
         "TR-DOS ROM (for the Pentagon model and the Beta 128 interface)",
         false,
         {{"282eb7bc819aad2a12fd954e76f7838a4e1a7929", 16384, "TR-DOS ROM", KnownDump::Status::Ideal}}},
        // four 16K banks: 128 editor and menu, 48 BASIC, service monitor, TR-DOS 5.03 (CRC32 99F57CE1)
        {"zx.romscorpion",
         "Scorpion ZS-256 ROM v2.94 (for the Scorpion model)",
         false,
         {{"083bb57ad52cc871b92d3e1794fd9790872c3584", 65536, "Scorpion ZS-256 ROM v2.94", KnownDump::Status::Ideal}}},
        // Timex's machines: the TC2048's 16K ROM (the 48K's with seven bytes changed), and the 24K of the 2068s. The
        // TC2068 has the TS2068's two ROMs unchanged; the Polish Unipolbrit 2086, a TC2068, has its own HOME ROM.
        {"zx.romtc2048",
         "Timex Computer 2048 ROM (for the TC2048 model)",
         false,
         {{"febb2d495b6eda7cdcb4074935d6e9d9f328972d", 16384, "TC2048 ROM", KnownDump::Status::Ideal}}},
        {"zx.romts2068home",
         "Timex 2068 HOME ROM (for the TC2068 and TS2068 models)",
         false,
         {{"1446cb2780a9dedf640404a639fa3ae518b2d8aa", 16384, "TS2068 HOME ROM", KnownDump::Status::Ideal},
          {"1d525fe5cdc82ab46767f665ad735eb5363f1f51", 16384, "Unipolbrit 2086 HOME ROM v1.2",
           KnownDump::Status::Acceptable}}},
        {"zx.romts2068exrom",
         "Timex 2068 EXROM (for the TC2068 and TS2068 models)",
         false,
         {{"7e265a2c1f621ed365ea23bdcafdedbc79c1299c", 8192, "TS2068 EXROM", KnownDump::Status::Ideal}}},
        // the 48K clones
        {"zx.romtk90x",
         "Microdigital TK90X ROM (for the TK90X model)",
         false,
         {{"9a943a008be13194fb006bddffa7d22d2277813f", 16384, "TK90X ROM", KnownDump::Status::Ideal}}},
        {"zx.romtk95",
         "Microdigital TK95 ROM (for the TK95 model)",
         false,
         {{"94edc401d43b0e9a9cdc1d35de4b6462dc414ab3", 16384, "TK95 ROM", KnownDump::Status::Ideal}}},
        {"zx.rominves",
         "Inves Spectrum+ ROM (for the Inves Spectrum+ model)",
         false,
         {{"d020440638aff4d39467128413ef795677be9c23", 16384, "Inves Spectrum+ ROM", KnownDump::Status::Ideal}}},
        {"zx.romdidaktikgama",
         "Didaktik Gama ROM (for the Didaktik Gama model)",
         false,
         {{"8466a9da0169666210ccff5d43376d70bae0ae9b", 16384, "Didaktik Gama 1989 ROM", KnownDump::Status::Ideal},
          {"09a91f85e82efa7f974d1b88c69636a02063d563", 16384, "Didaktik Gama 1988 ROM", KnownDump::Status::Acceptable},
          {"f62d1f3f35fda467cae468e890995614f6ec2357", 16384, "Didaktik Gama 1987 ROM",
           KnownDump::Status::Acceptable}}},
        {"zx.romdidaktikm",
         "Didaktik M ROM (for the Didaktik M model)",
         false,
         {{"23644fe949cbf527747959d07b72db01de378c4c", 16384, "Didaktik M 1992 ROM", KnownDump::Status::Ideal},
          {"a3470d8d1a996ee2a1ffff8bd8044da6e907e07e", 16384, "Didaktik M 1993 ROM", KnownDump::Status::Acceptable},
          {"71d4d1a05fb936f616bcb05c3a276f79343ecd4d", 16384, "Didaktik M 1991 ROM", KnownDump::Status::Acceptable},
          {"daee355a8ee58bc406873c1dd81eecb6161dd4bd", 16384, "Didaktik M 1990 ROM", KnownDump::Status::Acceptable}}},
        {"zx.romdidaktikkompakt",
         "Didaktik Kompakt ROM (for the Didaktik Kompakt model, with zx.d80)",
         false,
         {{"cba35517d33a5c97e3d9110f12a417c6c5cdeca8", 16384, "Didaktik Kompakt ROM", KnownDump::Status::Ideal}}},
        // the Elwro's three 8K ROMs in one file: BAS0, BAS1 and BOOT
        {"zx.romelwro800",
         "Elwro 800 Junior ROM (for the Elwro 800 Junior model)",
         false,
         {{"959e6f479d3f8e733c89de0a1c4403acdcf88532", 24576, "Elwro 800 Junior BASIC 04 and 14 with the boot ROM",
           KnownDump::Status::Ideal}}},
        {"zx.romhc85",
         "ICE Felix HC-85 ROM (for the HC-85 model)",
         false,
         {{"a4189db0bcdf8b39ed782b398828efb408fc4817", 16384, "HC-85 ROM", KnownDump::Status::Ideal}}},
        {"zx.romhc90",
         "ICE Felix HC-90 ROM (for the HC-90 model)",
         false,
         {{"25ef81905bed90497a749770170c24632efb2039", 16384, "HC-90 ROM", KnownDump::Status::Ideal}}},
        {"zx.romhc91",
         "ICE Felix HC-91 ROM (for the HC-91 model)",
         false,
         {{"14a01d406e0124fae74cfe9267375c8217b7352f", 16384, "HC-91 BASIC ROM, of a machine with CP/M",
           KnownDump::Status::Ideal},
          {"967d5179ba2823e9c8dd9ddfb0430465aaddb554", 16384, "HC-91 ROM", KnownDump::Status::Acceptable}}},
        {"zx.romhc91cpm",
         "ICE Felix HC-91 CP/M ROM (for the HC-91 model's CP/M)",
         false,
         {{"89cc653840717091f8e769c3f2c5ca55e880b77e", 16384, "HC-91 CP/M ROM", KnownDump::Status::Ideal}}},
        {"zx.rombyte",
         "PEVM Byte ROM (for the Byte model)",
         false,
         {{"75757521340e212a40fc4b06eb0f24540dcd8ba9", 16384, "PEVM Byte ROM, from Prusak (DD72 and DD73)",
           KnownDump::Status::Ideal},
          {"99f40727185abbb2413f218d69df021ae2e99e45", 16384, "PEVM Byte ROM, first version",
           KnownDump::Status::Acceptable}}},
        {"zx.bytedd66",
         "PEVM Byte PROM DD66: where the ROM is corrected",
         false,
         {{"3f5345763a30e5370199c454301de655e7f1a1da", 512, "PEVM Byte DD66", KnownDump::Status::Ideal}}},
        {"zx.bytedd71",
         "PEVM Byte PROM DD71: the corrections",
         false,
         {{"2365d45b028b1e91dffb5bcdc87bd26ca9a7c26f", 2048, "PEVM Byte DD71", KnownDump::Status::Ideal}}},
        {"zx.romprofi", "Profi ROM (for the Profi model)", false,
         {{"2b33ab3561e7bc5997da7f0d3a2a906fe7ea960f", 65536, "Profi ROM v1", KnownDump::Status::Ideal},
          {"1b74a3251358c5f102bb87654f47b02281e15e9c", 65536, "Profi ROM v2", KnownDump::Status::Acceptable},
          {"b29c81a94658a4d50274ba953775a49e855534de", 65536, "Profi ROM v4", KnownDump::Status::Acceptable},
          {"019bd00cc7939741d99b99beac6ae1298652e652", 65536, "Profi ROM, JV Kramis V0.2",
           KnownDump::Status::Acceptable},
          {"907ac56219f325949a7c2fe8168799d9cdd5ba6c", 65536, "Profi ROM, Power Of Sound Group",
           KnownDump::Status::Acceptable}}},
        {"zx.rompqdos", "PQ-DOS ROM (for the Profi's later board)", false,
         {{"0e37b509642fedcbb01f76025ba23852ca15abb1", 65536, "PQ-DOS 0.41h1", KnownDump::Status::Ideal}}},
        {"zx.romkay1024",
         "KAY-1024 ROM (for the KAY-1024 model)",
         false,
         {{"1d9c0606b380c000ca1dfa33f90a122ecf9df1f1", 65536, "KAY-1024 ROM, Kramis 0.3 (2000)",
           KnownDump::Status::Ideal},
          {"cfa9e6553aea72956fce4f0130c007981d684734", 65536, "KAY-1024 ROM, Kramis 0.2 (1998)",
           KnownDump::Status::Ideal},
          {"62dff832fe61943481a796e8029139d7d29819ea", 65536, "KAY-1024 ROM, version 2.1, corrected",
           KnownDump::Status::Acceptable},
          {"8a0477dbee3599990e1dfb4f4d48035cc8f04756", 65536, "KAY-1024 ROM, version 2.1",
           KnownDump::Status::Acceptable},
          {"6b1e120ad4dae84f0860a8c88c64e5a20b710279", 65536, "KAY-1024 ROM, version 2.1p",
           KnownDump::Status::Acceptable}}},
        {"zx.romhc128",
         "ICE Felix HC-91+ BASIC ROM (for the HC-91+ model, with the 128's ROM)",
         false,
         {{"cea0d14391b9e571460a816088a1c00ecb24afa3", 16384, "HC-91+ BASIC ROM", KnownDump::Status::Ideal}}},
        {"zx.cobraboot",
         "CoBra boot EPROM (for the CoBra model)",
         false,
         {{"8776b6422e215f00f238c0e9eae29c553f57f280", 2048, "CoBra boot EPROM for disks, 80K", KnownDump::Status::Ideal},
          {"91af3f3fa50f2071f8ff081536bdf7e21e9823d9", 2048, "CoBra boot EPROM, 80K, version 3",
           KnownDump::Status::Acceptable},
          {"5b858b59e697d0368ea631ead14f5b2aa7954ccd", 2048, "CoBra boot EPROM, 80K, version 2",
           KnownDump::Status::Acceptable},
          {"8aa1b3b056e311674a051ffc6a49af60cae409f3", 2048, "CoBra boot EPROM, 80K, version 1",
           KnownDump::Status::Acceptable}}},
        {"zx.romcobra",
         "CoBra BASIC with disk commands (for the CoBra model)",
         false,
         {{"de8f075f2f137b1f53c32e6d5cdce16f53ce2f88", 16384, "CoBra BASIC with disk commands (Devil)",
           KnownDump::Status::Ideal}}},
        {"zx.cobraopus",
         "OPUS 3.2, monitor and assembler (for the CoBra model)",
         false,
         {{"89b9b7b408bcf53d02059dc958b9fea8d8c098ac", 16384, "OPUS 3.2", KnownDump::Status::Ideal}}},
        {"zx.romhc2000",
         "ICE Felix HC-2000 BASIC ROM (for the HC-2000 model)",
         false,
         {{"5e2096e6460ff2120c8ada97579fdf82c1199c09", 16384, "HC-2000 BASIC ROM, version 2", KnownDump::Status::Ideal},
          {"f8139fc38478691cf44944dc83fd6e70b0f002fb", 16384, "HC-2000 BASIC ROM, version 1",
           KnownDump::Status::Acceptable}}},
        {"zx.romhc2000cpm",
         "ICE Felix HC-2000 CP/M ROM (for the HC-2000 model)",
         false,
         {{"f4712571f16ef6011e8bf46ad1cb8b0f26ed1b14", 8192, "HC-2000 CP/M ROM, version 2", KnownDump::Status::Ideal},
          // the same with a byte too many at its start, and one lost
          {"c2bcab2398fb493a31cf6c18ff1e4e9f55690d41", 8192, "HC-2000 CP/M ROM, version 2, misread",
           KnownDump::Status::Bad},
          {"55a30d99c37c86c55ce6c8ecbe593b81d9819e90", 16384, "HC-2000 CP/M ROM, version 1",
           KnownDump::Status::Acceptable}}},
        {"zx.hcif1",
         "ICE Felix disk interface ROM (for the HC computers)",
         false,
         {{"b76d2bebcd938238f790e395859d0d237637d33e", 16384, "Disk interface ROM, 640K disks (19 August 1992)",
           KnownDump::Status::Ideal},
          {"8a3d3654ee98bcd12f9e27ddda7587e21290c794", 16384, "Disk interface ROM, of an HC-91",
           KnownDump::Status::Acceptable},
          {"e190001ae318982ed31f6c02b4201ca9126a739a", 16384, "Disk interface ROM (22 November 1991)",
           KnownDump::Status::Acceptable}}},
        // the Hobbit's four 16K banks: BASIC, its DOS, Forth, and the shadow system's two halves
        {"zx.romhobbit",
         "Hobbit ROM (for the Hobbit model)",
         false,
         {{"dc5289d9467d87dd53b8c2017aa621b62ba33619", 65536, "Hobbit ROM with TR-DOS 5.03", KnownDump::Status::Ideal},
          {"a7effcb1394e9190a68e2b6a649fda2ae3fadccf", 65536, "Hobbit ROM with InterCompex's DOS (1991)",
           KnownDump::Status::Acceptable},
          {"f5e06db506a77a0dabb25152b3016a6e43e8d149", 16384, "Hobbit BASIC ROM, English",
           KnownDump::Status::Acceptable}}},
        // MicroART's: the first Turbo's pages are CP/M, TR-DOS, BASIC 128 and BASIC 48; the Turbo 2's the other way
        // round
        {"zx.romatm1",
         "ATM Turbo ROM (for the ATM Turbo model)",
         false,
         {{"a4adff05bb215dd126c47201b36956115b8fed76", 65536, "ATM Turbo ROM v1.03 (MAME)", KnownDump::Status::Ideal},
          {"08190807c6b110cb2e657d8e7d0ad18668915375", 65536, "ATM Turbo ROM v1.03 with the resident",
           KnownDump::Status::Acceptable},
          {"315a020ec7e325ab780af57b86ac1ff3514810ac", 65536, "ATM Turbo ROM v1.03 (TOSEC)",
           KnownDump::Status::Acceptable},
          {"67e6b771530df2f0f662b89a313ad0a8865fa892", 65536, "ATM Turbo ROM v1.04", KnownDump::Status::Acceptable}}},
        {"zx.romatm2",
         "ATM Turbo 2 ROM (for the ATM Turbo 2 model)",
         false,
         {{"2afc9994f026645c74b6c4b35bcee2e0bc0d6edc", 65536, "ATM Turbo 2 ROM v1.06.12", KnownDump::Status::Ideal}}},
        {"zx.romatm2plus",
         "ATM Turbo 2+ ROM (for the ATM Turbo 2+ model)",
         false,
         {{"8f0af0f3c0ff1644535f20545c73d01576d6e52f", 65536, "ATM Turbo 2+ ROM v1.07.13", KnownDump::Status::Ideal},
          {"71ed9864e7aa85131de97cf1e53dc152e7c79488", 65536, "ATM Turbo 2+ ROM v1.07.12",
           KnownDump::Status::Acceptable},
          {"3fbb9ace7cb031e7365c19e4f8b67ed366e24064", 131072, "ATM Turbo 2+ ROM v1.37",
           KnownDump::Status::Acceptable}}},
        {"zx.atmfont",
         "ATM Turbo 2 character generator (for the ATM Turbo 2 and 2+ models)",
         false,
         {{"93b3774dc8a486643a1bdd48c606b0c84fa0e22b", 2048, "ATM Turbo character generator",
           KnownDump::Status::Ideal}}},
        {"zx.plusd",
         "MGT +D ROM (for the +D disk interface)",
         false,
         {{"6b841dc5797ef7eb219ad455cd1e434ca3b9d30d", 8192, "+D ROM 1.A", KnownDump::Status::Ideal}}},
        {"zx.disciple",
         "MGT DISCiPLE ROM (for the DISCiPLE disk interface)",
         false,
         {{"9a75ed4b293f968985be4c9aa893cd88276d1ced", 8192, "DISCiPLE ROM (GDOS)", KnownDump::Status::Ideal}}},
        // S.D. Software's UNI-DOS ROMs (Stephen Warr, 1990), as TOSEC has them
        {"zx.plusd.unidos",
         "UNI-DOS ROM for the +D (for the +D with UNI-DOS)",
         false,
         {{"399c8c7c8335bc59849a2182c32347603fd0288a", 8192, "+D UNI-DOS ROM", KnownDump::Status::Ideal}}},
        // the Opus Discovery's ROMs (MAME's list; TOSEC's "v1.2" is MAME's 2.1)
        {"zx.opus",
         "Opus Discovery ROM (for the Opus Discovery disk interface)",
         false,
         {{"0eee1c503f71709fce8b7560dadc2d07d15edb80", 8192, "Opus Discovery ROM v2.2", KnownDump::Status::Ideal},
          {"71f1c8a8b923f7751d1ff48d30b8e18a15b92591", 8192, "Opus Discovery ROM v2.22", KnownDump::Status::Acceptable},
          {"31999a68901392bba907cf5a15e264b6759f1a29", 8192, "Opus Discovery ROM v2.1", KnownDump::Status::Acceptable},
          {"2975f7eb61d44e898cdd6e3196893e95637f17ff", 8192, "QuickDOS v2.31 (MegaSoft)",
           KnownDump::Status::Acceptable},
          {"098a812c4707251f647553a2abc1436afa38f43c", 8192, "EXCOM v2.28 (Paul Cheffings)",
           KnownDump::Status::Acceptable}}},
        // the Didaktik 40/80's MDOS 1 ROMs, as TOSEC has them (the 1991 one dumped with its 2K RAM after the 14K ROM).
        // (TOSEC's "MDOS v2.0 (1993)" is MDOS 2, for the later board: zx.d80mdos2)
        {"zx.d80",
         "Didaktik 80 ROM (MDOS 1; for the Didaktik 80 disk interface)",
         false,
         {{"b2f780f8097743a5b418a531a4d2622406b03a5e", 14336, "Didaktik 80 MDOS v1.0 (1992)", KnownDump::Status::Ideal},
          {"408db451040646b4f1db5108b47099a725b3d987", 16384, "Didaktik 80 MDOS v1.0 (1991)",
           KnownDump::Status::Acceptable}}},
        // MDOS 2 for the Didaktik 80's later board (its WD37C65B): TOSEC's, dumped with the 2K RAM after the 14K ROM,
        // and MAME's mdos20.bin
        {"zx.d80mdos2",
         "Didaktik 80 ROM (MDOS 2; for the Didaktik 80 with MDOS 2)",
         false,
         {{"82670fda56708185cfa6c40ca44bbcf9f8e254a0", 16384, "Didaktik 80 MDOS v2.0 (1993)", KnownDump::Status::Ideal},
          {"e8d3355051fb287dd0dda34ba8824442130c8254", 16384, "Didaktik 80 MDOS 2.0 (MAME)",
           KnownDump::Status::Acceptable}}},
        {"zx.disciple.unidos",
         "UNI-DOS ROM for the DISCiPLE (for the DISCiPLE with UNI-DOS)",
         false,
         {{"6277abe6358c99ab894795536a1eb9393f25b9b1", 8192, "DISCiPLE UNI-DOS ROM", KnownDump::Status::Ideal}}},
        // Sinclair's Interface 1 ROMs, as TOSEC has them
        {"zx.if1",
         "ZX Interface 1 ROM, edition 2 (for the Interface 1)",
         false,
         {{"5cfb6bca4177c45fefd571734576b55e3a127c08", 8192, "Interface 1 ROM edition 2", KnownDump::Status::Ideal}}},
        {"zx.if1.ed1",
         "ZX Interface 1 ROM, edition 1 (for the Interface 1 with its first ROM)",
         false,
         {{"4ffd9ed9c00cdc6f92ce69fdd8b618ef1203f48e", 8192, "Interface 1 ROM edition 1", KnownDump::Status::Ideal}}},
        // Romantic Robot's Multiface ROMs, as TOSEC has them (each dump's screen number, "ScNu", in its name)
        {"zx.mf1",
         "Multiface One ROM (for the Multiface One)",
         false,
         {{"ba28754a3cc31a4ca579829ed4310c313409cf5d", 8192, "Multiface One MU21 (ScNu E4)", KnownDump::Status::Ideal},
          {"91a40d8f503ef825df3e2ed712897dbf4ca3671d", 8192, "Multiface One MU21 (ScNu 67)",
           KnownDump::Status::Acceptable},
          {"b442eb634a72fb63f1ccbbd0021a7a581152888d", 8192, "Multiface One MU20 (ScNu 23)",
           KnownDump::Status::Acceptable},
          {"20cd508b0143166558a7238c7a9ccfbe37b90b0d", 8192, "Multiface One MU20 (ScNu FE)",
           KnownDump::Status::Acceptable},
          {"c3018d1b495b8bc0a135038db0987de7091c9d4c", 8192, "Multiface One MU12 (ScNu CB)",
           KnownDump::Status::Acceptable}}},
        {"zx.mf128",
         "Multiface 128 ROM (for the Multiface 128)",
         false,
         {{"8df204ab490b87c389971ce0c7fb5f9cbd281f14", 8192, "Multiface 128 87.2 v36", KnownDump::Status::Ideal},
          {"6cd6fd2c0fbb40a989a568db9d08ba8eed49cbbd", 8192, "Multiface 128 87.12 v35", KnownDump::Status::Acceptable},
          {"2104962bb6097e58fcab63969bbaca424a872bb5", 8192, "Multiface 128 87.1 v34", KnownDump::Status::Acceptable},
          {"f03f4ecbcf4a654f4775d16bda0d4cc47f884379", 8192, "Multiface 128 87.2 (ScNu 1D)",
           KnownDump::Status::Acceptable}}},
        {"zx.mf3",
         "Multiface 3 ROM (for the Multiface 3)",
         false,
         {{"5d74d2e2e5a537639da92ff120f8a6d86f474495", 8192, "Multiface 3 3C v50", KnownDump::Status::Ideal}}},
        // Currah's MicroSpeech: its own ROM (TOSEC's "MicroSpeech (19xx)(Currah)") and the speech chip's
        {"zx.currah",
         "Currah MicroSpeech ROM (for the Currah MicroSpeech)",
         false,
         {{"90dbba5afbf07949df9cbdcb0a8ec0b106340422", 2048, "MicroSpeech (Currah)", KnownDump::Status::Ideal}}},
        {"zx.sp0256al2",
         "SP0256-AL2 speech ROM (for the Currah MicroSpeech)",
         false,
         {{"e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc", 2048, "SP0256-AL2", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }

  // The models as they came, and the peripherals most owners added (docs/machine-configuration.md §4). Choosing one
  // resets the disk interface, Interface 1, Multiface and the rest to their defaults first.
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"48k", "ZX Spectrum 48K", "The 48K as it came, with a Kempston joystick.", {{"machine", s("ZXSpectrum48")}}},
        {"48k-if1",
         "48K with Interface 1",
         "The 48K with Sinclair's Interface 1 and two Microdrives.",
         {{"machine", s("ZXSpectrum48")}, {"interface1", s("Edition2")}}},
        {"48k-plusd",
         "48K with the +D",
         "The 48K with MGT's +D disk and printer interface and a 3.5-inch drive.",
         {{"machine", s("ZXSpectrum48")}, {"disk_interface", s("PlusD")}}},
        {"48k-multiface",
         "48K with the Multiface One",
         "The 48K with Romantic Robot's Multiface One behind its red button.",
         {{"machine", s("ZXSpectrum48")}, {"multiface", s("One")}}},
        {"16k", "ZX Spectrum 16K", "The first Spectrum, 16K of RAM.", {{"machine", s("ZXSpectrum16")}}},
        {"128k", "ZX Spectrum 128", "The 128 with its AY sound chip and 128 BASIC.", {{"machine", s("ZXSpectrum128")}}},
        {"128k-multiface",
         "128 with the Multiface 128",
         "The 128 with Romantic Robot's Multiface 128.",
         {{"machine", s("ZXSpectrum128")}, {"multiface", s("M128")}}},
        {"plus2",
         "ZX Spectrum +2",
         "Amstrad's grey +2 with its built-in cassette deck.",
         {{"machine", s("ZXSpectrum128Plus2")}}},
        {"plus2a",
         "ZX Spectrum +2A",
         "The black +2A (the +3's board with a cassette deck).",
         {{"machine", s("ZXSpectrum128Plus2a")}}},
        {"plus3", "ZX Spectrum +3", "The +3 with its 3-inch disk drive.", {{"machine", s("ZXSpectrum128Plus3")}}},
        {"plus3-multiface",
         "+3 with the Multiface 3",
         "The +3 with Romantic Robot's Multiface 3.",
         {{"machine", s("ZXSpectrum128Plus3")}, {"multiface", s("M3")}}},
        {"pentagon",
         "Pentagon 128",
         "The Pentagon 128 with its Beta 128 disk interface (TR-DOS).",
         {{"machine", s("Pentagon128")}}},
        {"scorpion",
         "Scorpion ZS-256",
         "The Scorpion ZS-256 with its Beta 128 (TR-DOS).",
         {{"machine", s("Scorpion256")}}},
        {"tc2048",
         "Timex Computer 2048",
         "Timex Portugal's 48K Spectrum with the SCLD's screen modes and a Kempston port of its own.",
         {{"machine", s("TimexTC2048")}}},
        {"tc2068",
         "Timex Computer 2068",
         "Timex Portugal's PAL 2068: cartridges, an AY and two joystick ports.",
         {{"machine", s("TimexTC2068")}}},
        {"ts2068",
         "Timex Sinclair 2068",
         "The American 2068: NTSC, cartridges, an AY and two joystick ports.",
         {{"machine", s("TimexTS2068")}}},
        {"tk90x",
         "Microdigital TK90X",
         "Brazil's Spectrum of 1985, at 60 Hz, with UDG and TRACE and messages in Portuguese or Spanish.",
         {{"machine", s("MicrodigitalTK90X")}}},
        {"tk95",
         "Microdigital TK95",
         "The TK90X of 1986 in a new case, with a ROM closer to Sinclair's.",
         {{"machine", s("MicrodigitalTK95")}}},
        {"inves",
         "Inves Spectrum+",
         "Investronica's own Spectrum+ for Spain: no contention, and a gate array with bugs of its own.",
         {{"machine", s("InvesSpectrumPlus")}}},
        {"gama",
         "Didaktik Gama",
         "Czechoslovakia's 80K Spectrum of 1987, with two banks of 32K.",
         {{"machine", s("DidaktikGama")}}},
        {"didaktikm",
         "Didaktik M",
         "Czechoslovakia's Spectrum of 1990, with a gate array of its own and a 4 MHz Z80.",
         {{"machine", s("DidaktikM")}}},
        {"didaktikm-80",
         "Didaktik M with the Didaktik 80",
         "The Didaktik M with Didaktik's 3.5-inch disk drives (MDOS).",
         {{"machine", s("DidaktikM")}, {"disk_interface", s("Didaktik80")}}},
        {"kompakt",
         "Didaktik Kompakt",
         "The Didaktik M and its 3.5-inch disk drive in one case (1991).",
         {{"machine", s("DidaktikKompakt")}}},
        {"hobbit",
         "Hobbit",
         "Leningrad's 64K Spectrum of 1990, with its own BASIC, a disk controller, Forth and a hidden system.",
         {{"machine", s("Hobbit")}}},
        {"atm1", "ATM Turbo", "MicroART's 512K Spectrum of 1991, for TR-DOS and CP/M.", {{"machine", s("AtmTurbo1")}}},
        {"atm2",
         "ATM Turbo 2",
         "The Turbo of 1992: 80 columns, 16 colours to the pixel, 7 MHz and a hard disk.",
         {{"machine", s("AtmTurbo2")}}},
        {"atm2plus", "ATM Turbo 2+", "The Turbo 2 with 1 MB and a PC's keyboard.", {{"machine", s("AtmTurbo2Plus")}}},
        {"elwro",
         "Elwro 800 Junior",
         "Poland's school computer of 1986: a Spectrum with Polish letters, two disk drives and CP/J.",
         {{"machine", s("Elwro800Junior")}}},
        {"hc85", "HC-85", "Romania's Spectrum of 1985, by ICE Felix, in discrete logic.", {{"machine", s("HC85")}}},
        {"hc90", "HC-90", "The HC-85 made again in 1990, with fewer chips.", {{"machine", s("HC90")}}},
        {"hc91", "HC-91", "The HC-90 with 64K for CP/M and the Spectrum+'s keys.", {{"machine", s("HC91")}}},
        {"hc91-disk",
         "HC-91 with disks",
         "The HC-91 with ICE Felix's disk interface, for BASIC's disks and CP/M's.",
         {{"machine", s("HC91")}, {"hc_interface", true}}},
        {"hc2000",
         "HC-2000",
         "ICE Felix's last, of 1992: the HC-91 with a 3.5-inch disk drive in its case, and CP/M in ROM.",
         {{"machine", s("HC2000")}}},
        {"cobra",
         "CoBra",
         "Brasov's Spectrum of the late 1980s, whose start-up picture offers BASIC, tapes, disks and CP/M.",
         {{"machine", s("Cobra")}}},
        {"byte", "PEVM Byte", "Brest's Spectrum of 1989, with Cyrillic and a synthesizer.", {{"machine", s("Byte")}}},
        {"leningrad",
         "Leningrad",
         "Sergey Zonov's Spectrum of 1988, in as few chips as he could.",
         {{"machine", s("Leningrad")}}},
        {"profi", "Profi", "Moscow's 128 of 1991 with 1 MB and CP/M on a picture 512 dots wide.",
         {{"machine", s("Profi")}, {"joystick1", s("NULL")}}},
        {"kay1024",
         "KAY-1024",
         "Nemo's 1 MB Spectrum of St Petersburg, 1998, with TR-DOS.",
         {{"machine", s("Kay1024")}}},
        {"hc128",
         "HC-91+",
         "The HC-91 with a Spectrum 128's memory and sound chip, sold as the HC-128 too.",
         {{"machine", s("HC128")}}},
    };
  }

  // Each model has its own joysticks. The Scorpion starts without a Kempston, as in Fuse, where it is
  // an add-on: the Scorpion's service monitor (its 128 TR-DOS) waits for port &1F to read bits 5-7
  // high, which a Kempston pulls low.
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override {
    return {"joystick1", "joystick2", "joystick3"};
  }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "Scorpion256" || model == "Kay1024" || model == "Profi") {
      return {{"joystick1", std::string("NULL")}};
    }
    if (model.starts_with("AtmTurbo") || model == "Hobbit") {
      // (a Sinclair joystick's socket; TR-DOS and CP/M are at the Kempston's port)
      return {{"joystick1", std::string("SinclairRIGHT")}, {"joystick3", std::string("NULL")}};
    }
    if (model == "Elwro800Junior") {
      return {{"joystick1", std::string("Kempston")}, {"joystick2", std::string("NULL")}, {"joystick3", std::string("NULL")}};
    }
    if (model == "MicrodigitalTK90X" || model == "MicrodigitalTK95") {
      // (their socket is a Sinclair joystick's)
      return {{"joystick1", std::string("SinclairRIGHT")}, {"joystick3", std::string("Kempston")}};
    }
    if (model == "TimexTC2068" || model == "TimexTS2068") {
      // the two joystick ports the 2068s have (and no Kempston or Sinclair interface that fits them)
      return {{"joystick1", std::string("TimexLEFT")},
              {"joystick2", std::string("TimexRIGHT")},
              {"joystick3", std::string("NULL")}};
    }
    return {};
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key True Video", "Keypad -"},
        {"Key Inv Video", "Keypad *"},
        {"Key Graph", "Keypad /"},
        {"Key Extend Mode", "Keypad Enter"},
        {"Key Edit", "Keypad +"},
        {"Key Caps Lock", "CapsLock"},
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key F3", "F3"},
        {"Key F4", "F4"},
        {"Key F5", "F5"},
        {"Key F6", "F6"},
        {"Key F7", "F7"},
        {"Key F8", "F8"},
        {"Key F9", "F9"},
        {"Key F10", "F10"},
        {"Key PF1", "F1"},
        {"Key PF2", "F2"},
        {"Key PF3", "F3"},
        {"Key PF4", "F4"},
        {"Key PF5", "F5"},
        {"Key PF6", "F6"},
        {"Key Rus", "F7"},
        {"Key Lat", "F8"},
        {"Key End", "End"},
        {"Key Home", "Home"},
        {"Key Insert", "Insert"},
        {"Key Forward Delete", "Delete"},
        {"Key Grave", "`"},
        {"Key A Ogonek", "Left Alt+A"},
        {"Key C Acute", "Left Alt+C"},
        {"Key E Ogonek", "Left Alt+E"},
        {"Key L Stroke", "Left Alt+L"},
        {"Key N Acute", "Left Alt+N"},
        {"Key O Acute", "Left Alt+O"},
        {"Key S Acute", "Left Alt+S"},
        {"Key Z Acute", "Left Alt+X"},
        {"Key Z Dot", "Left Alt+Z"},
        {"Key Erase", "F4"},
        {"Key Load", "F2"},
        {"Key Save", "F3"},
        {"Key Ampersand", "Left Alt+7"},
        {"Key Apostrophe", "Left Alt+'"},
        {"Key Asterisk", "Left Alt+8"},
        {"Key Dollar", "Left Alt+4"},
        {"Key Hash", "Left Alt+3"},
        {"Key Pound", "Left Alt+2"},
        {"Key Left Paren", "Left Alt+9"},
        {"Key Right Paren", "Left Alt+0"},
        {"Key Greater", "Left Alt+."},
        {"Key Less", "Left Alt+,"},
        {"Key Greater Equal", "Left Alt+="},
        {"Key Less Equal", "Left Alt+-"},
        {"Key Not Equal", "Left Alt+/"},
        {"Key Plus", "Left Alt+]"},
        {"Key Beep", "Left Alt+B"},
        {"Key Bright", "Left Alt+G"},
        {"Key Cat", "Left Alt+T"},
        {"Key LPrint", "Left Alt+K"},
        {"Key Move", "Left Alt+M"},
        {"Key Open", "Left Alt+P"},
        {"Key Out", "Left Alt+U"},
        {"Key Over", "Left Alt+V"},
        {"Key Paper", "Left Alt+J"},
        {"Key Register", "Left Alt+R"},
        {"Key Shadow", "Left Alt+H"},
        {"Key Verify", "Left Alt+Y"},
        {"P1 Up", "Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Pad1 Right, Pad1 LStickRight"},
        {"P1 Button", "Pad1 A"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Mouse Left", "Mouse Left"},
        {"Mouse Right", "Mouse Right"},
        {"Mouse Middle", "Mouse Middle"},
        {"Key Caps Shift", "Left Shift"},
        {"Key Symbol Shift", "Right Shift, Left Ctrl"},
        {"Key Delete", "Backspace"},
        {"Key Break", "Escape"},
        {"Key Left Cursor", "Left"},
        {"Key Right Cursor", "Right"},
        {"Key Up Cursor", "Up"},
        {"Key Down Cursor", "Down"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Semi-Colon", ";"},
        {"Key Quote", "'"},
        // the ATM Turbo 2's and the Hobbit's
        {"Key Escape", "Escape"},
        {"Key Tab", "Tab"},
        {"Key Rus Lat", "Tab"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Backslash", "\\"},
        {"Key Slash", "/"},
        {"Key Control", "Right Ctrl"},
        {"Key Alt", "Left Alt"},
        {"Key Page Up", "Page Up"},
        {"Key Page Down", "Page Down"},
        // the Elwro's: a PC's keys with the same characters (its DEL and BS are two keys)
        {"Key Colon", "', Right Alt+;"}, // the Hobbit has a quote as well
        {"Key Backspace", "Delete"},
        {"Key At", "\\"},
        {"Key Caret", "`"},
        {"Key Dos", "Home"},
        {"Key Dir", "End"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<ZxSpectrum>(params);
  }
};

} // namespace

const emu::CoreFactory& zxspectrum_factory() {
  static const ZxSpectrumFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
