// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SAM Coupé, Vitrine's own. References (read, not ported): the SAM Coupé Technical Manual v3.0;
// SimCoupe (GPL-2.0-or-later) for the timing model, contention tables and raster mapping; the MiSTer
// core (GPL-2.0-or-later) for the mode 3 colour index; MAME (GPL-2.0+) for the ports. See
// docs/samcoupe.md.

#include "cores/samcoupe/sam_coupe.h"

#include "common/hash.h"
#include "cores/samcoupe/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/rtc/ds17887/ds17887.h"
#include "devices/rtc/msm6242/msm6242.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/sound/saa1099/saa1099.h"
#include "devices/sound/sid/sid.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// ---- timing (SimCoupe's SAM.h; the manual) ----
constexpr int kCpuHz = 6'000'000;
constexpr int kSaaHz = 8'000'000;
constexpr int kLineCycles = 384;    // 48 cells of 8 T-states
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;  // 119,808: about 50.08 Hz
constexpr int kTopBorder = 68;      // lines before the screen's first
constexpr int kScreenLines = 192;
constexpr int kSideCells = 8;       // border cells either side of the 32 screen cells
constexpr int kRasterOffset = kSideCells * 8;  // the raster runs 64 T behind the frame
constexpr int kIntActive = 128;     // T-states an interrupt is held
constexpr int kAsicStartup = 291'675;  // the ASIC holds the CPU this long after power-on

// ---- the visible picture: 4 border cells each side, 48 border lines above and below ----
constexpr int kViewLeftCell = 4, kViewCells = 40;
constexpr int kViewTop = kTopBorder - 48, kViewLines = kScreenLines + 96;
constexpr int kWidth = kViewCells * 16;  // 640: a mode 3 pixel each
constexpr int kHeight = kViewLines;      // 288

// ---- ports ----
constexpr std::uint8_t kStatusLine = 0x01, kStatusFrame = 0x08, kStatusMidiOut = 0x10, kStatusMask = 0x1F;
// MIDI out (&FD), 31.25 kbaud: a byte (start, 8 bits, stop) takes 320 us. The ASIC holds TXFMST (LPEN bit 1) from the
// write until 32 us after its MIDI-out interrupt, whose 16 us start on the 32-cycle grid near the byte's end
// (SimCoupe's timings, Dave Laundon's measurements); a write while TXFMST is set is lost.
constexpr int kMidiByteCycles = 320 * kCpuHz / 1'000'000;
constexpr int kMidiIntActive = 16 * kCpuHz / 1'000'000;
constexpr int kMidiTxfmst = 32 * kCpuHz / 1'000'000;
constexpr std::uint8_t kLpenTxfmst = 0x02;
constexpr std::uint8_t kLmprPage = 0x1F, kLmprRam0 = 0x20, kLmprRom1 = 0x40, kLmprWprot = 0x80;
constexpr std::uint8_t kHmprPage = 0x1F, kHmprMd3 = 0x60, kHmprExternal = 0x80;
constexpr std::uint8_t kVmprPage = 0x1F, kVmprMode = 0x60;
constexpr std::uint8_t kBorderBeep = 0x10, kBorderSoff = 0x80;

constexpr std::size_t kPage = 0x4000;

enum class Model : int { Coupe256, Coupe512, Elite };

// The 128 colours: G1 R1 B1 I G0 R0 B0, each primary 3-bit with the half-bright bit as its LSB.
std::array<std::uint32_t, 128> make_palette() {
  std::array<std::uint32_t, 128> p{};
  for (std::size_t i = 0; i < p.size(); ++i) {
    const auto level = [&](unsigned hi, unsigned lo) {
      const unsigned v = ((i >> hi & 1) << 2) | ((i >> lo & 1) << 1) | (i >> 3 & 1);
      return v * 255 / 7;
    };
    const auto r = level(5, 1), g = level(6, 2), b = level(4, 0);
    p[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
  }
  return p;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("machine", "Model", "The SAM model.", "Coupe512",
               {{"Coupe256", "SAM Coupé (256K)"}, {"Coupe512", "SAM Coupé (512K)"}, {"Elite", "SAM Élite (512K)"}});
    s.add_int("external_mb", "External memory",
              "Megabytes of external memory (1 MB packs on the expansion connector). MasterDOS, MasterBASIC and "
              "a few programs use it.",
              0, 0, 4);
    const std::vector<SettingOption> joysticks = {
        {"SAM1", "SAM joystick 1 (keys 6-0)"},
        {"SAM2", "SAM joystick 2 (keys 1-5)"},
        {"Kempston", "Kempston interface (port &1F)"},
        {"None", "None"}};
    s.add_enum("joystick1", "Joystick 1",
               "What controller 1 is plugged into. The SAM's own port reads as keys 6-0 (two joysticks share it "
               "through a splitter, the second as 1-5); a Kempston interface is an add-on for Spectrum games.",
               "SAM1", joysticks);
    s.add_enum("joystick2", "Joystick 2", "What controller 2 is plugged into.", "SAM2", joysticks);
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "Start the tape when the machine's loader starts reading it, and stop it when the loader stops.", true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While a tape loads, the ROM loader's wait for each edge of the signal is cut short (as SimCoupe's "
               "fast tape): it still reads every bit, much sooner. The loading takes far fewer frames than on the "
               "machine. Off, it loads in real time.",
               true);
    s.add_bool("flash_load", "Flash loading",
               "Tape blocks the ROM loads go straight into memory, without playing them (as SimCoupe's tape traps). "
               "Off, every block plays as on the machine.",
               false);
    s.add_bool("auto_boot", "Auto-boot disks",
               "A disk in drive 1 at the start-up screen (put in then, or there at power-on or reset) boots by "
               "itself: the machine is given F9 twice, as you would press it.",
               true);
    s.add_enum("quazar_sid", "Quazar SID",
               "The Quazar SID interface (port &D4): a C64's sound chip, which some SAM music and demos play.",
               "None", {{"None", "None"}, {"Mos6581", "MOS 6581"}, {"Csg8580", "CSG 8580"}});
    s.add_bool("sambus_clock", "SAMBUS clock",
               "The SAMBUS expansion's clock (an MSM6242 at port &EF), which MasterDOS dates its files by. It "
               "starts at 1990-01-01 00:00:00 and runs on the machine's time, the same on every run.",
               false);
    s.add_bool("voicebox", "VoiceBox",
               "Blue Alpha's VoiceBox speech synthesiser at port &FF7F: an SP0256-AL2 speaking the allophones "
               "written to it (as SimCoupe wires it). Needs the SP0256-AL2 ROM (sam.sp0256al2).",
               false);
    s.add_bool("dallas_clock", "Dallas clock",
               "A Dallas DS17887 clock at port &EF with &FE or &FF in the port's high byte (as SimCoupe wires it): "
               "the time, 114 bytes of RAM and 8K more. It starts at 1990-01-01 00:00:00 and runs on the "
               "machine's time, the same on every run.",
               false);
    s.add_enum("drive2", "Drive 2",
               "What is in the second drive bay: a floppy drive, or one of Edwin Blink's hard disk interfaces, at "
               "&F5-&F7 as SimCoupe wires them, with a disk from an HDF image, which B-DOS uses: the Atom Lite (a "
               "CompactFlash card, 8-bit, with its own Dallas clock) or the original Atom (an IDE hard disk, 16-bit "
               "through two latches, so its disks hold each word's bytes the other way round).",
               "Floppy",
               {{"Floppy", "Floppy drive"}, {"AtomLite", "Atom Lite hard disk interface"},
                {"Atom", "Atom hard disk interface"}});
    s.add_bool("atom_boot_rom", "Atom Lite boot ROM",
               "With the Atom Lite: the SAM boots from its card, through the Atom Lite's own ROM in place of the "
               "SAM's (sam.atomlite, a patched ROM 3.0). Off, B-DOS boots from a floppy in drive 1.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on printer port 1 (&E8), printing to a file: online and never busy, so LPRINT and LLIST "
               "reach it (the GUI keeps each print job in userdata/printer; the CLI's --printer names the file). "
               "Without it the port reads as nothing plugged in, as on a SAM with no printer.",
               false);
    s.add_bool("mouse", "MGT mouse",
               "The MGT mouse in its port: read through the keyboard's ninth row at &FFFE, as SAM's own pointer "
               "(the ROM's) and programs such as Flash! and the MasterDOS file manager use it.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("saa_volume", "SAA volume", "The SAA 1099's volume.", 75, 0, 100);
    s.add_int("beeper_volume", "Beeper volume", "The beeper's volume.", 50, 0, 100);
    // what is plugged into the printer ports (sound only, so not a sync setting)
    const std::vector<SettingOption> parallel = {
        {"None", "None"}, {"MonoDAC", "Mono DAC"}, {"StereoDAC", "Stereo DAC (EDdac, SAMdac)"}};
    s.add_enum("parallel1", "Printer port 1",
               "A DAC on printer port 1 (&E8): a mono DAC, or a stereo EDdac or SAMdac, for sample players.", "None",
               parallel);
    s.add_enum("parallel2", "Printer port 2", "A DAC on printer port 2 (&EA), as on port 1.", "None", parallel);
    s.add_enum("dac7c", "DAC at &7C",
               "A DAC on ports &7C-&7F: SAMVox (four 8-bit channels, two each side) or Paula (two 4-bit channels each "
               "side), for MOD players.",
               "None", {{"None", "None"}, {"SAMVox", "SAMVox (4 channels, 8-bit)"}, {"Paula", "Paula (4 channels, 4-bit)"}});
    s.add_int("dac_volume", "DAC volume", "The DACs' volume (the printer ports' and the one at &7C).", 75, 0, 100);
    s.add_int("sid_volume", "SID volume", "The Quazar SID's volume, when one is fitted.", 75, 0, 100);
    emu::add_midi_module_settings(s);
    s.add_bool("record_midi", "Record MIDI out",
               "Keep what the SAM sends out of its MIDI port as a MIDI file (in userdata/midi), for music programs "
               "that play a synthesiser.",
               false);
    for (int ch = 0; ch < 6; ++ch) {
      const auto n = std::to_string(ch);
      s.add_int("gain_" + n, "Channel " + n + " level", "SAA channel " + n + "'s level in the mix, in percent.", 100, 0, 200);
      s.add_bool("mute_" + n, "Mute channel " + n, "Silence SAA channel " + n + ".", false);
    }
    return s;
  }();
  return schema;
}

// The keyboard's nine rows (the manual's K1-K8 lines, and the ninth on port &FFFE), bit 0 first.
// Rows 0-7 are selected by A8-A15 low; bits 0-4 read at &FE, bits 5-7 at STATUS (&F9).
constexpr std::array<std::array<const char*, 8>, 9> kKeys = {{
    {"Key Shift", "Key Z", "Key X", "Key C", "Key V", "Key F1", "Key F2", "Key F3"},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key F4", "Key F5", "Key F6"},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key F7", "Key F8", "Key F9"},
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key Escape", "Key Tab", "Key Caps"},
    {"Key 0", "Key 9", "Key 8", "Key 7", "Key 6", "Key Minus", "Key Plus", "Key Delete"},
    {"Key P", "Key O", "Key I", "Key U", "Key Y", "Key Equals", "Key Quote", "Key F0"},
    {"Key Return", "Key L", "Key K", "Key J", "Key H", "Key Semicolon", "Key Colon", "Key Edit"},
    {"Key Space", "Key Symbol", "Key M", "Key N", "Key B", "Key Comma", "Key Period", "Key Inv"},
    {"Key Cntrl", "Key Up", "Key Down", "Key Left", "Key Right", nullptr, nullptr, nullptr},
}};

// The joystick port is wired into the keyboard matrix as the Spectrum's Sinclair Interface 2 is:
// SAM joystick 1 is keys 6-0 (row 4: fire 0, up 9, down 8, right 7, left 6), SAM joystick 2 keys
// 1-5 (row 3: left 1, right 2, down 3, up 4, fire 5). A Kempston interface reads 000FUDLR at &1F.
enum class Joystick : int { Sam1, Sam2, Kempston, None };
constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Button"};

Joystick joystick_of(const std::string& v) {
  return v == "SAM1" ? Joystick::Sam1 : v == "SAM2" ? Joystick::Sam2 : v == "Kempston" ? Joystick::Kempston : Joystick::None;
}

class SamCoupe;

struct Link {
  SamCoupe* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class SamCoupe final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private OnScreenKeyboard,
                       private DriveActivity,
                       private DriveLight,
                       private DiskInfo,
                       private TapeDeckStatus,
                       private SoundChipLog,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private emu::Printer,
                       private emu::MidiOut {
  friend struct Link;  // (the fetch hook)

public:
  explicit SamCoupe(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("SAM Coupé Controller") {
    const auto& m = params.sync_settings.get_string("machine");
    model_ = m == "Coupe256" ? Model::Coupe256 : m == "Elite" ? Model::Elite : Model::Coupe512;
    internal_pages_ = model_ == Model::Coupe256 ? 16 : 32;
    external_pages_ = static_cast<int>(params.sync_settings.get_int("external_mb")) * 64;

    auto rom = params.firmware ? params.firmware("sam.rom") : std::nullopt;
    if (!rom || rom->size() != 2 * kPage) {
      throw std::runtime_error("The SAM Coupé needs its 32K ROM (sam.rom): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    ram_.assign(static_cast<std::size_t>(internal_pages_ + external_pages_) * kPage, 0);
    scratch_.assign(kPage, 0xFF);

    for (std::size_t row = 0; row < kKeys.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        if (kKeys[row][bit] != nullptr) {
          key_index_[row][bit] = static_cast<int>(controller_def_.add_button(kKeys[row][bit], "Keyboard"));
        }
      }
    }
    joystick_[0] = joystick_of(params.sync_settings.get_string("joystick1"));
    joystick_[1] = joystick_of(params.sync_settings.get_string("joystick2"));
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 5; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick " + std::to_string(p + 1));
      }
    }
    mouse_fitted_ = params.sync_settings.get_bool("mouse");
    printer_fitted_ = params.sync_settings.get_bool("printer");
    printed_.reserve(kPrintedRoom);
    midi_sent_.reserve(kMidiRoom);
    sambus_clock_ = params.sync_settings.get_bool("sambus_clock");
    dallas_clock_ = params.sync_settings.get_bool("dallas_clock");
    if (params.sync_settings.get_string("drive2") == "Atom") {
      // the original Atom: no boot ROM and no clock; B-DOS boots from a floppy in drive 1
      atom_ = true;
      media_slots_[1] = {"hdd", "Hard disk", {"hdf"}, false};
    }
    if (params.sync_settings.get_string("drive2") == "AtomLite") {
      atom_lite_ = true;
      // the card takes drive 2's place: its slot replaces the floppy's (raw images too, put in by hand: .img is a
      // floppy's)
      media_slots_[1] = {"hdd", "Hard disk", {"hdf"}, false};
      if (params.sync_settings.get_bool("atom_boot_rom")) {
        auto al = params.firmware ? params.firmware("sam.atomlite") : std::nullopt;
        if (!al || al->size() != 2 * kPage) {
          throw std::runtime_error(
              "The Atom Lite boot ROM (sam.atomlite) is missing: see the firmware manager, or turn the boot ROM off.");
        }
        rom_ = std::move(*al);
      }
    }
    if (params.sync_settings.get_bool("voicebox")) {
      auto al2 = params.firmware ? params.firmware("sam.sp0256al2") : std::nullopt;
      if (!al2 || al2->size() != 2048) {
        throw std::runtime_error("The VoiceBox needs the SP0256-AL2 ROM (sam.sp0256al2): see the firmware manager.");
      }
      voicebox_ = std::make_unique<devices::Sp0256Clocked>(std::move(*al2), kVoiceBoxHz, kCpuHz);
    }
    if (const auto& chip = params.sync_settings.get_string("quazar_sid"); chip != "None") {
      // the Quazar SID: clocked as a PAL C64's (SimCoupe's), its samples at the machine's rate
      devices::Sid::Config c;
      c.chip = chip == "Csg8580" ? devices::Sid::Chip::Csg8580 : devices::Sid::Chip::Mos6581;
      c.clock_hz = kSidHz;
      c.sample_rate = kAudioSampleRate;
      sid_ = std::make_unique<devices::Sid>(c);
      sid_buf_.assign(static_cast<std::size_t>(sid_->max_samples(kSidChunk)) + 16, 0);
    }
    clock_.set_time(90, 1, 1, 0, 0, 0, 1);  // a Monday
    if (mouse_fitted_) {
      // movement since the last frame, in the mouse's own counts
      axis_mouse_x_ = controller_def_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
      axis_mouse_y_ = controller_def_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
      for (std::size_t b = 0; b < 3; ++b) {
        mouse_button_index_[b] = controller_def_.add_button("Mouse Button " + std::to_string(b + 1), "Mouse");
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    auto_tape_ = params.sync_settings.get_bool("auto_tape");
    accelerate_ = params.sync_settings.get_bool("accelerate_loaders");
    flash_load_ = params.sync_settings.get_bool("flash_load");
    auto_boot_ = params.sync_settings.get_bool("auto_boot");
    find_rom_hooks();
    btn_nmi_ = controller_def_.add_button("NMI", "Power");  // the rear panel's break button
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    for (std::size_t d = 0; d < 2; ++d) {
      fdc_[d].drives = {&drives_[d], nullptr};
      fdc_[d].configure_timing(kCpuHz);
      drives_[d].configure_timing(kCpuHz);
      fdc_[d].reset();
    }
    framebuffer_.assign(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u);
    synth_.set_rates(kCpuHz, kAudioSampleRate);
    saa_.init(kSaaHz, kCpuHz, kFrameCycles);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    midi_sent_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();  // the machine comes out of reset as the button is let go
    }
    power_held_ = power;
    reset_held_ = reset;
    cpu_.SetNonMaskableInterrupt(input.pressed(btn_nmi_));
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    if (deck_.playing() && auto_tape_ && --tape_idle_frames_ < 0) {
      deck_.stop();  // the loader has stopped reading the tape
    }
    for (std::size_t row = 0; row < kKeys.size(); ++row) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int i = key_index_[row][bit];
        if (i >= 0 && input.pressed(static_cast<std::size_t>(i))) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      keys_[row] = bits;
    }
    auto_boot_frame();
    kempston_ = 0;
    for (std::size_t p = 0; p < 2; ++p) {
      const auto held = [&](std::size_t b) { return input.pressed(stick_index_[p][b]); };
      const bool up = held(0), down = held(1), left = held(2), right = held(3), fire = held(4);
      switch (joystick_[p]) {
      case Joystick::Sam1:
        keys_[4] &= static_cast<std::uint8_t>(~((fire ? 1 : 0) | (up ? 2 : 0) | (down ? 4 : 0) | (right ? 8 : 0) | (left ? 16 : 0)));
        break;
      case Joystick::Sam2:
        keys_[3] &= static_cast<std::uint8_t>(~((left ? 1 : 0) | (right ? 2 : 0) | (down ? 4 : 0) | (up ? 8 : 0) | (fire ? 16 : 0)));
        break;
      case Joystick::Kempston:
        kempston_ |= static_cast<std::uint8_t>((right ? 1 : 0) | (left ? 2 : 0) | (down ? 4 : 0) | (up ? 8 : 0) | (fire ? 16 : 0));
        break;
      case Joystick::None:
        break;
      }
    }
    if (mouse_fitted_) {
      // the screen's down is the mouse's minus
      mouse_dx_ = std::clamp(mouse_dx_ + static_cast<int>(input.axis(axis_mouse_x_)), -127, 127);
      mouse_dy_ = std::clamp(mouse_dy_ - static_cast<int>(input.axis(axis_mouse_y_)), -127, 127);
      mouse_buttons_ = 0;
      for (std::size_t b = 0; b < 3; ++b) {
        if (input.pressed(mouse_button_index_[b])) {
          mouse_buttons_ |= static_cast<std::uint8_t>(1u << b);
        }
      }
    }
    polled_ = false;
    chip_log_.clear();

    while (cpu_.TotalExecutedCycles < kFrameCycles) {
      const auto t = static_cast<int>(cpu_.TotalExecutedCycles);
      if (asic_hold_ > 0) {
        // after power-on the ASIC holds the CPU (it sits in reset)
        const int step = std::min(asic_hold_, kFrameCycles - t);
        asic_hold_ -= step;
        cpu_.TotalExecutedCycles += step;
        continue;
      }
      if (reset_held_) {
        // RESET held low: the CPU waits until the button is let go. (On the real machine the ASIC
        // also stops the drives' clock, which could spoil a disk being written; that flaw is not
        // reproduced: the drives run on.)
        cpu_.TotalExecutedCycles = kFrameCycles;
        break;
      }
      cpu_.FlagI = interrupt_active(t);
      contend(t);
      cpu_.ExecuteOne();
    }
    render_to(kFrameCycles);
    sid_catch_up(kFrameCycles);
    catch_up_drives();
    cpu_.TotalExecutedCycles -= kFrameCycles;
    frame_base_ += kFrameCycles;
    frame_line_ = 0;
    frame_cell_ = 0;
    if (++flash_count_ % 16 == 0) {
      flash_ = !flash_;
    }
    saa_.end_frame(synth_);
    if (voicebox_) {
      voicebox_->end_frame(kFrameCycles, synth_);
    }
    if (sambus_clock_) {
      clock_.advance(kFrameCycles);
    }
    if (dallas_clock_) {
      static_assert(kFrameCycles % (kCpuHz / 1'000'000) == 0);
      for (int us = 0; us < kFrameCycles / (kCpuHz / 1'000'000); ++us) {
        dallas_.tick();
      }
    }
    if (atom_lite_) {
      for (int us = 0; us < kFrameCycles / (kCpuHz / 1'000'000); ++us) {
        atom_dallas_.tick();
      }
    }
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(kFrameCycles));
    if (sid_) {
      // the SID's samples into the frame's (its count and the synth's can differ by one: the queue takes it up)
      mixed_.assign(audio_.begin(), audio_.end());
      for (std::size_t i = 0; i + 1 < mixed_.size(); i += 2) {
        if (sid_read_ < sid_fifo_.size()) {
          sid_last_ = sid_fifo_[sid_read_++];
        }
        const int v = sid_last_ * sid_volume_ / 100;
        for (std::size_t c = 0; c < 2; ++c) {
          mixed_[i + c] = static_cast<std::int16_t>(std::clamp(mixed_[i + c] + v, -32768, 32767));
        }
      }
      sid_fifo_.erase(sid_fifo_.begin(), sid_fifo_.begin() + static_cast<std::ptrdiff_t>(sid_read_));
      sid_read_ = 0;
      if (sid_fifo_.size() > 64) {
        sid_fifo_.erase(sid_fifo_.begin(), sid_fifo_.end() - 64);  // (never more than a few behind)
      }
      audio_ = mixed_;
    }
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(kFrameCycles)};
  }

  [[nodiscard]] VideoView video() const override {
    // a mode 3 pixel is 1.229 lines wide at 576 lines (59:48 for a 6 MHz pixel, two per field line)
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth * 59 / 48, kHeight * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kFrameCycles}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    saa_.set_volume(static_cast<int>(s.get_int("saa_volume")));
    beeper_.set_volume(static_cast<int>(s.get_int("beeper_volume")));
    sid_volume_ = static_cast<int>(s.get_int("sid_volume"));
    record_midi_ = s.get_bool("record_midi");
    for (std::size_t p = 0; p < 2; ++p) {
      const auto& kind = s.get_string(p == 0 ? "parallel1" : "parallel2");
      parallel_[p] = kind == "MonoDAC" ? Parallel::MonoDac : kind == "StereoDAC" ? Parallel::StereoDac : Parallel::None;
      dac_[p].set_volume(static_cast<int>(s.get_int("dac_volume")));
    }
    const auto& dac7c = s.get_string("dac7c");
    dac7c_kind_ = dac7c == "SAMVox" ? Dac7c::SamVox : dac7c == "Paula" ? Dac7c::Paula : Dac7c::None;
    for (auto& d : dac7c_) {
      d.set_volume(static_cast<int>(s.get_int("dac_volume")));
    }
    for (int ch = 0; ch < 6; ++ch) {
      const auto n = std::to_string(ch);
      saa_.set_channel_gain(ch, s.get_bool("mute_" + n) ? 0 : static_cast<int>(s.get_int("gain_" + n)));
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("samcoupe", 8, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("asic", 2, [&] {
        ar.sync("lmpr", lmpr_);
        ar.sync("hmpr", hmpr_);
        ar.sync("vmpr", vmpr_);
        ar.sync("lepr", lepr_);
        ar.sync("hepr", hepr_);
        ar.sync("border", border_);
        ar.sync("line_int", line_int_);
        if (!ar.is_reading() || ar.section_version() >= 2) {
          ar.sync("midi_int_at", midi_int_at_);
        }
        ar.sync_array("clut", std::span(clut_));
        ar.sync("asic_hold", asic_hold_);
        ar.sync("flash", flash_);
        ar.sync("flash_count", flash_count_);
        ar.sync("frame_line", frame_line_);
        ar.sync("frame_cell", frame_cell_);
        ar.sync("power_held", power_held_);
        ar.sync("mouse_dx", mouse_dx_);
        ar.sync("mouse_dy", mouse_dy_);
        ar.sync("mouse_read_x", mouse_read_x_);
        ar.sync("mouse_read_y", mouse_read_y_);
        ar.sync("mouse_nibble", mouse_nibble_);
        ar.sync("mouse_last_read", mouse_last_read_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("ram", std::span(ram_));
        if (ar.is_reading()) {
          page();
        }
      });
      // the media are not in the state; which disks were queued and which were in is
      ar.section("media", 1, [&] {
        for (std::size_t d = 0; d < 2; ++d) {
          disks_[d].sync_state(ar, "samcoupe/disk" + std::to_string(d + 1));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "samcoupe/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
        ar.sync("idle_frames", tape_idle_frames_);
        ar.sync("monitor_count", monitor_count_);
        ar.sync("monitor_pc", monitor_pc_);
        ar.sync("monitor_last_cycle", monitor_last_cycle_);
        ar.sync_array("monitor_regs", std::span(monitor_regs_));
        ar.sync_array("held", std::span(tape_held_));
      });
      ar.section("autoboot", 1, [&] {
        ar.sync("wait", auto_boot_wait_);
        ar.sync("step", auto_boot_step_);
      });
      ar.section("drives", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("fdc_cycle", fdc_cycle_);
        for (std::size_t d = 0; d < 2; ++d) {
          fdc_[d].sync_state(ar);
          drives_[d].sync_state(ar);
        }
      });
      cpu_.sync_state(ar);
      saa_.sync_state(ar);
      beeper_.sync_state(ar);
      synth_.sync_state(ar);
      if (ar.section_version() >= 2) {
        ar.section("printer_ports", 1, [&] {
          ar.sync_array("data", std::span(printer_data_));
          ar.sync_array("control", std::span(printer_control_));
          dac_[0].sync_state(ar);
          dac_[1].sync_state(ar);
        });
      }
      if (ar.section_version() >= 3) {
        clock_.sync_state(ar, "sambus_clock");
      }
      if (ar.section_version() >= 6 && dallas_clock_) {
        dallas_.sync_state(ar);
      }
      if (ar.section_version() >= 8 && atom_lite_) {
        ar.section("atom_lite", 1, [&] {
          ar.sync("latch", atom_latch_);
          // the card in it: which image (a state can't be loaded over another), and what the machine wrote
          std::uint64_t hash = hdd_ ? hdd_hash_ : 0;
          ar.sync("image", hash);
          if (ar.is_reading() && hash != (hdd_ ? hdd_hash_ : 0)) {
            throw emu::StateError("this state has a different hard disk in the Atom Lite");
          }
          if (hdd_) {
            hdd_->sync_state(ar);
          }
          ata_.sync_state(ar);
          atom_dallas_.sync_state(ar);
        });
      }
      if (ar.section_version() >= 8 && atom_) {
        ar.section("atom", 1, [&] {
          ar.sync("latch", atom_latch_);
          ar.sync("read_latch", atom_read_latch_);
          ar.sync("write_latch", atom_write_latch_);
          std::uint64_t hash = hdd_ ? hdd_hash_ : 0;
          ar.sync("image", hash);
          if (ar.is_reading() && hash != (hdd_ ? hdd_hash_ : 0)) {
            throw emu::StateError("this state has a different hard disk in the Atom");
          }
          if (hdd_) {
            hdd_->sync_state(ar);
          }
          ata_.sync_state(ar);
        });
      }
      if (ar.section_version() >= 7 && voicebox_) {
        ar.section("voicebox", 1, [&] { voicebox_->sync_fields(ar); });
      }
      if (ar.section_version() >= 5) {
        dac7c_[0].sync_state(ar);
        dac7c_[1].sync_state(ar);
      }
      if (ar.section_version() >= 4 && sid_) {
        ar.section("quazar_sid", 1, [&] {
          sid_->sync_state(ar);
          ar.sync("done", sid_done_);
          ar.sync("last", sid_last_);
          auto queued = static_cast<std::uint32_t>(sid_fifo_.size());
          ar.sync("queued", queued);
          sid_fifo_.resize(queued);
          ar.sync_array("queue", std::span(sid_fifo_));
          sid_read_ = 0;
        });
      }
      // what the machine wrote to every disk in the queues, not only the ones in the drives
      for (auto& q : disks_) {
        for (auto& e : q.entries()) {
          e.value->sync_writes(ar);
        }
      }
    });
  }

  // ---- the bus ----

  std::uint8_t read(std::uint16_t a) const { return read_[a >> 14][a & (kPage - 1)]; }

  void write(std::uint16_t a, std::uint8_t v) {
    const auto section = static_cast<std::size_t>(a >> 14);
    if (write_[section] == nullptr) {
      return;
    }
    if (shows_screen(section_page_[section])) {
      render_to(static_cast<int>(cpu_.TotalExecutedCycles));
    }
    write_[section][a & (kPage - 1)] = v;
  }

  std::uint8_t in(std::uint16_t port) {
    const int lo = port & 0xFF, hi = port >> 8;
    const int t = static_cast<int>(cpu_.TotalExecutedCycles);
    if (voicebox_ && port == kVoiceBoxPort) {
      // Blue Alpha's signature (&18), bit 0 set while the chip can't take another allophone
      const auto& chip = voicebox_->at(std::clamp(t, 0, kFrameCycles), synth_);
      return static_cast<std::uint8_t>(0x18 | (chip.load_request() ? 0 : 1));
    }
    if (atom_lite_ && (lo & 0xF8) == 0xF0) {
      return atom_lite_read(lo & 7);
    }
    if (atom_ && (lo & 0xF8) == 0xF0) {
      return atom_read(lo & 7);
    }
    if ((lo & 0xE8) == 0xE0) {  // &E0-&E7 drive 1, &F0-&F7 drive 2
      return fdc_access(port).read(lo & 3);
    }
    switch (lo) {
    case 0xF8:
      return (port & 0x100) != 0 ? hpen(t) : lpen(t);
    case 0xF9: {  // STATUS: the interrupts (active low) and keyboard bits 5-7
      std::uint8_t keys = 0xE0;
      for (int row = 0; row < 8; ++row) {
        if ((hi & (1 << row)) == 0) {
          keys &= keys_[static_cast<std::size_t>(row)] & 0xE0;
        }
      }
      polled_ = true;
      return static_cast<std::uint8_t>(keys | status(t));
    }
    case 0xFA: return lmpr_;
    case 0xFB: return hmpr_;
    case 0xFC: return static_cast<std::uint8_t>(vmpr_ & 0x7F);  // bit 7: MIDI in (idle)
    case 0xFE: {  // the keyboard's bits 0-4, the light pen, EAR, and bit 7 high
      std::uint8_t keys = 0x1F;
      for (int row = 0; row < 8; ++row) {
        if ((hi & (1 << row)) == 0) {
          keys &= keys_[static_cast<std::size_t>(row)] & 0x1F;
        }
      }
      if (hi == 0xFF) {
        keys &= keys_[8] & 0x1F;  // the ninth row (and the mouse, when one is fitted)
        if (mouse_fitted_) {
          keys &= mouse_read();
        }
      }
      polled_ = true;
      // bit 5 is SPEN, the light pen, low unless one is plugged in: the ROM's line interrupt waits for
      // HPEN to change only when it is low (so its palette changes land in the flyback), and skips the
      // wait if a pen is seen. Bit 7 shows the border's SOFF bit (SimCoupe).
      return static_cast<std::uint8_t>((border_ & kBorderSoff) | (ear(t) ? 0x40 : 0) | keys);
    }
    case 0xFF: return attribute(t);
    case 0xE8:  // printer port 1: the byte latched, and the status (bit 0 BUSY), when a printer is plugged in
    case 0xE9:
      if (printer_fitted_) {
        return (lo & 1) == 0 ? printer_data_[0] : 0x00;
      }
      return 0xFF;
    case 0xEF:
      if (dallas_clock_ && port >= 0xFE00) {
        return dallas_.read();  // the Dallas clock: the register last selected
      }
      // the SAMBUS clock: the register in the port's top four bits
      return sambus_clock_ ? clock_.read(port >> 12) : 0xFF;  // (the top bits read 0, as in SimCoupe)
    case 0x1F:
      if (joystick_[0] == Joystick::Kempston || joystick_[1] == Joystick::Kempston) {
        polled_ = true;
        return kempston_;
      }
      return 0xFF;
    default: return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const int lo = port & 0xFF;
    const int t = static_cast<int>(cpu_.TotalExecutedCycles);
    if (voicebox_ && port == kVoiceBoxPort) {
      voicebox_->write(v, std::clamp(t, 0, kFrameCycles), synth_);  // (ahead of SAMVox's and Paula's &7F)
      return;
    }
    if (atom_lite_ && (lo & 0xF8) == 0xF0) {
      atom_lite_write(lo & 7, v);
      return;
    }
    if (atom_ && (lo & 0xF8) == 0xF0) {
      atom_write(lo & 7, v);
      return;
    }
    if ((lo & 0xE8) == 0xE0) {
      fdc_access(port).write(lo & 3, v);
      return;
    }
    switch (lo) {
    case 0x80: lepr_ = v; page(); return;
    case 0x81: hepr_ = v; page(); return;
    case 0xEF:
      if (dallas_clock_ && port >= 0xFE00) {
        // the Dallas clock: &FEEF selects a register, &FFEF writes it
        if ((port & 0x100) == 0) {
          dallas_.set_address(v);
        } else {
          dallas_.write(v);
        }
        return;
      }
      if (sambus_clock_) {
        clock_.write(port >> 12, v);
      }
      return;
    case 0x7C:
    case 0x7D:
    case 0x7E:
    case 0x7F: {
      // SAMVox: four 8-bit channels, &7C and &7E right, &7D and &7F left; Paula: a byte's nibbles to the left and
      // right of its first DAC (&7C) or second (&7D). As SimCoupe has them (two DACs a side, mixed).
      const auto time = static_cast<std::uint32_t>(std::clamp(t, 0, kFrameCycles));
      if (dac7c_kind_ == Dac7c::SamVox) {
        auto& d = dac7c_[static_cast<std::size_t>((lo >> 1) & 1)];
        if ((lo & 1) != 0) {
          d.set_left(synth_, time, v);
        } else {
          d.set_right(synth_, time, v);
        }
      } else if (dac7c_kind_ == Dac7c::Paula && lo <= 0x7D) {
        auto& d = dac7c_[static_cast<std::size_t>(lo & 1)];
        d.set_left(synth_, time, static_cast<std::uint8_t>(v << 4));
        d.set_right(synth_, time, static_cast<std::uint8_t>(v & 0xF0));
      }
      return;
    }
    case 0xD4:
      // the Quazar SID: the register in the port's high byte
      if (sid_) {
        sid_catch_up(t);
        sid_->write((port >> 8) & 0x1F, v);
      }
      return;
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB: {
      // the printer ports: their data and control (the strobe, bit 0), and a DAC if one is plugged in (SimCoupe's
      // protocol: a mono DAC takes each byte; a stereo one the byte held, on the strobe's change, left when set)
      const auto p = static_cast<std::size_t>((lo >> 1) & 1);
      const auto time = static_cast<std::uint32_t>(std::clamp(t, 0, kFrameCycles));
      if ((lo & 1) == 0) {
        printer_data_[p] = v;
        if (parallel_[p] == Parallel::MonoDac) {
          dac_[p].set_both(synth_, time, v);
        }
      } else {
        if (parallel_[p] == Parallel::StereoDac && ((printer_control_[p] ^ v) & 1) != 0) {
          if ((v & 1) != 0) {
            dac_[p].set_left(synth_, time, printer_data_[p]);
          } else {
            dac_[p].set_right(synth_, time, printer_data_[p]);
          }
        }
        // a printer takes the byte as the strobe (bit 0) rises (SimCoupe's PrintBuffer)
        if (p == 0 && printer_fitted_ && ((printer_control_[0] ^ v) & v & 1) != 0 && printed_.size() < kPrintedRoom) {
          printed_.push_back(printer_data_[0]);
        }
        printer_control_[p] = v;
      }
      return;
    }
    case 0xF8:
      render_to(t);
      clut_[static_cast<std::size_t>((port >> 8) & 0x0F)] = static_cast<std::uint8_t>(v & 0x7F);
      return;
    case 0xF9: line_int_ = v; return;
    case 0xFD:  // MIDI out
      if (const auto at = now(); !txfmst(at)) {
        static_assert(kFrameCycles % 32 == 0);  // (the grid runs on from frame to frame)
        midi_int_at_ = ((at + kMidiByteCycles + 16) | 31) - 16 - 32 - kMidiIntActive + 1;
        if (midi_sent_.size() < kMidiRoom) {
          midi_sent_.push_back({static_cast<std::uint64_t>(at) * 1'000'000 / kCpuHz, v});
        }
      }
      return;
    case 0xFA: lmpr_ = v; page(); return;
    case 0xFB:
      render_to(t);  // (mode 3's colour bits)
      hmpr_ = v;
      page();
      return;
    case 0xFC:
      render_to(t);
      vmpr_ = v;
      return;
    case 0xFE:
      render_to(t);
      deck_.record_level((v & 0x08) != 0, now());  // MIC, while recording
      border_ = v;
      beeper_.set_level(synth_, static_cast<std::uint32_t>(std::min(t, kFrameCycles)), (v & kBorderBeep) != 0);
      return;
    case 0xFF:
      saa_.update(synth_, t);
      if ((port & 0x100) != 0) {
        saa_.write_address(v);
      } else {
        if (chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
          chip_log_.push_back({static_cast<std::uint32_t>(std::max(t, 0)), SoundChipLog::Kind::Saa,
                               static_cast<std::uint8_t>(saa_.selected_register()), v});
        }
        saa_.write_data(v);
      }
      return;
    default: return;
    }
  }

protected:
  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    return {{SoundChipLog::Kind::Saa, static_cast<std::uint32_t>(kSaaHz), 0}};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);  // far beyond any frame's writes
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return kFrameCycles; }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Saa) {
      return {};
    }
    return {saa_.registers().begin(), saa_.registers().end()};
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::SoundChipLog: return static_cast<SoundChipLog*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::Printer: return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
    case ServiceId::MidiOut: return static_cast<emu::MidiOut*>(this);
    default: return nullptr;
    }
  }

private:
  // ---- the drives: a VL1772 (a WD1772) each, at &E0 and &F0; A0-A1 the register, A2 the side ----

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  // The Quazar SID clocked up to `t` cycles into the frame: its own cycles are the machine's scaled to its clock.
  void sid_catch_up(int t) {
    if (!sid_) {
      return;
    }
    const auto target = static_cast<std::uint64_t>(frame_base_ + std::max(t, 0)) * kSidHz / kCpuHz;
    while (sid_done_ < target) {
      const auto n = static_cast<unsigned>(std::min<std::uint64_t>(target - sid_done_, kSidChunk));
      const int made = sid_->clock(n, sid_buf_.data());
      sid_fifo_.insert(sid_fifo_.end(), sid_buf_.begin(), sid_buf_.begin() + made);
      sid_done_ += n;
    }
  }

  void catch_up_drives() {
    std::int64_t delta = now() - fdc_cycle_;
    fdc_cycle_ = now();
    while (delta > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
      fdc_[0].clock(step);
      fdc_[1].clock(step);
      delta -= step;
    }
  }

  devices::Wd1772& fdc_access(std::uint16_t port) {
    catch_up_drives();
    auto& fdc = fdc_[(port & 0x10) != 0 ? 1 : 0];
    fdc.select(0, (port >> 2) & 1);
    return fdc;
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    drives_[d].disk = e != nullptr ? e->value : nullptr;
  }

  // ---- power and reset ----

  void power_on() {
    // RAM at power-on: &FF, with &00 in the first 128 bytes of every 256 (a fixed pattern, as
    // SimCoupe's, so runs repeat)
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    clut_ = {};
    asic_hold_ = kAsicStartup;
    flash_ = false;
    flash_count_ = 0;
    const auto cycles = cpu_.TotalExecutedCycles;  // (the frame's timing runs on)
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_asic();
    arm_auto_boot();
  }

  // The reset button: /RESET to the CPU and the ASIC.
  void reset_machine() {
    cpu_.ResetLine();
    reset_asic();
    arm_auto_boot();
  }

  void reset_asic() {
    lmpr_ = hmpr_ = vmpr_ = lepr_ = hepr_ = border_ = 0;
    line_int_ = 0xFF;
    page();
    saa_.reset();
    if (voicebox_) {
      voicebox_->reset();
    }
    catch_up_drives();
    fdc_[0].reset();
    fdc_[1].reset();
    ata_.reset();
    atom_latch_ = 0;
    atom_read_latch_ = atom_write_latch_ = 0;
  }

  // ---- the Atom Lite (drive 2's bay; SimCoupe's AtomLite.cpp read for the wiring) ----
  // &F5 latches an address: bits 0-2 the ATA register, bit 3 CS0 and bit 4 CS1 (active low); &1D, neither, is its
  // Dallas clock. &F6 and &F7 then read and write it (the clock: &F6 selects its register, &F7 the data).
  std::uint8_t atom_lite_read(int reg) {
    if (reg != 6 && reg != 7) {
      return 0xFF;
    }
    if (atom_latch_ == 0x1D) {
      return atom_dallas_.read();
    }
    switch (~atom_latch_ & 0x18) {
    case 0x08: return static_cast<std::uint8_t>(ata_.read(devices::AtaDevice::Block::Command, atom_latch_ & 7));
    case 0x10: return static_cast<std::uint8_t>(ata_.read(devices::AtaDevice::Block::Control, atom_latch_ & 7));
    default: return 0;  // (no chip selected: the empty bus, as SimCoupe reads it)
    }
  }
  void atom_lite_write(int reg, std::uint8_t v) {
    if (reg == 5) {
      atom_latch_ = static_cast<std::uint8_t>(v & 0x1F);
      return;
    }
    if (reg != 6 && reg != 7) {
      return;
    }
    if (atom_latch_ == 0x1D) {
      if (reg == 6) {
        atom_dallas_.set_address(v);
      } else {
        atom_dallas_.write(v);
      }
      return;
    }
    switch (~atom_latch_ & 0x18) {
    case 0x08: ata_.write(devices::AtaDevice::Block::Command, atom_latch_ & 7, v); break;
    case 0x10: ata_.write(devices::AtaDevice::Block::Control, atom_latch_ & 7, v); break;
    default: break;
    }
  }

  // ---- the original Atom (drive 2's bay; SimCoupe's Atom.cpp read for the wiring) ----
  // &F5 latches an address: bits 0-2 the ATA register, bit 3 CS0 and bit 4 CS1 (active low), bit 5 the drive's
  // /RESET (low resets it, and data writes are ignored while it is). The drive's 16 bits go through two latches: a
  // read of &F6 reads the register, gives its high byte and keeps the low for &F7; a write of &F6 keeps the high byte,
  // and &F7's write sends both. So a sector's bytes come to the SAM each pair swapped against an Atom Lite's.
  std::uint16_t atom_register_read() {
    switch (~atom_latch_ & 0x18) {
    case 0x08: return ata_.read(devices::AtaDevice::Block::Command, atom_latch_ & 7);
    case 0x10: return ata_.read(devices::AtaDevice::Block::Control, atom_latch_ & 7);
    default: return 0;  // (no chip selected: the empty bus, as SimCoupe reads it)
    }
  }
  std::uint8_t atom_read(int reg) {
    if (reg == 6) {
      const auto word = atom_register_read();
      atom_read_latch_ = static_cast<std::uint8_t>(word);
      return static_cast<std::uint8_t>(word >> 8);
    }
    return reg == 7 ? atom_read_latch_ : 0xFF;
  }
  void atom_write(int reg, std::uint8_t v) {
    if (reg == 5) {
      atom_latch_ = v;
      if ((v & 0x20) == 0) {
        ata_.reset();
      }
    } else if (reg == 6) {
      atom_write_latch_ = v;
    } else if (reg == 7 && (atom_latch_ & 0x20) != 0) {
      const auto word = static_cast<std::uint16_t>((atom_write_latch_ << 8) | v);
      switch (~atom_latch_ & 0x18) {
      case 0x08: ata_.write(devices::AtaDevice::Block::Command, atom_latch_ & 7, word); break;
      case 0x10: ata_.write(devices::AtaDevice::Block::Control, atom_latch_ & 7, word); break;
      default: break;
      }
    }
  }

  // ---- paging ----

  // Page numbers: 0-31 internal RAM, 32 + n external page n, kRom0/kRom1, or -1 (nothing there).
  static constexpr int kExternal = 32, kRom0 = 1000, kRom1 = 1001;

  void map(std::size_t section, int pg, bool writable) {
    section_page_[section] = pg;
    if (pg == kRom0 || pg == kRom1) {
      read_[section] = rom_.data() + (pg == kRom1 ? kPage : 0);
      write_[section] = nullptr;
      contended_[section] = false;
      return;
    }
    std::size_t base = 0;
    bool present = false;
    if (pg < kExternal) {
      present = pg < internal_pages_;
      base = static_cast<std::size_t>(pg);
      contended_[section] = true;
    } else {
      const int e = pg - kExternal;
      present = e < external_pages_;
      base = static_cast<std::size_t>(internal_pages_ + e);
      contended_[section] = false;  // external memory isn't the ASIC's
    }
    if (!present) {
      read_[section] = scratch_.data();
      write_[section] = nullptr;
      return;
    }
    read_[section] = ram_.data() + base * kPage;
    write_[section] = writable ? ram_.data() + base * kPage : nullptr;
  }

  void page() {
    if ((lmpr_ & kLmprRam0) == 0) {
      map(0, kRom0, false);
    } else {
      map(0, lmpr_ & kLmprPage, (lmpr_ & kLmprWprot) == 0);
    }
    map(1, (lmpr_ + 1) & kLmprPage, true);
    if ((hmpr_ & kHmprExternal) != 0) {
      map(2, kExternal + lepr_, true);
      map(3, kExternal + hepr_, true);
    } else {
      map(2, hmpr_ & kHmprPage, true);
      if ((lmpr_ & kLmprRom1) != 0) {
        map(3, kRom1, false);
      } else {
        map(3, (hmpr_ + 1) & kHmprPage, true);
      }
    }
  }

  [[nodiscard]] bool mode34() const { return (vmpr_ & 0x40) != 0; }
  [[nodiscard]] int screen_page() const { return mode34() ? (vmpr_ & kVmprPage & ~1) : (vmpr_ & kVmprPage); }
  [[nodiscard]] bool shows_screen(int pg) const {
    const int s = screen_page();
    return pg == s || (mode34() && pg == s + 1);
  }
  [[nodiscard]] bool screen_off() const { return (border_ & kBorderSoff) != 0 && mode34(); }

  // ---- interrupts ----

  // STATUS bits 0-4, active low: the line interrupt from the start of its line (the right border
  // before the screen line it names) and the frame interrupt from the frame's start, each held for
  // 128 T-states.
  [[nodiscard]] std::uint8_t status(int t) const {
    std::uint8_t s = kStatusMask;
    if (t < kIntActive) {
      s &= static_cast<std::uint8_t>(~kStatusFrame);
    }
    if (line_int_ < kScreenLines) {
      const int at = (line_int_ + kTopBorder) * kLineCycles;
      if (t >= at && t < at + kIntActive) {
        s &= static_cast<std::uint8_t>(~kStatusLine);
      }
    }
    if (const auto a = frame_base_ + t; a >= midi_int_at_ && a < midi_int_at_ + kMidiIntActive) [[unlikely]] {
      s &= static_cast<std::uint8_t>(~kStatusMidiOut);
    }
    return s;
  }
  [[nodiscard]] bool interrupt_active(int t) const { return status(t) != kStatusMask; }

  // ---- contention (SimCoupe's tables: an access waits for its slot) ----

  // The wait for a memory access whose T3 falls at frame cycle `t3`: in the main screen of modes
  // 2-4 slots come 1 in 8, elsewhere 1 in 4; mode 1 also takes 1 in 8 in the border's bands.
  [[nodiscard]] int memory_wait(int t3) const {
    const int t = t3 % kFrameCycles;
    const int line = t / kLineCycles;
    const int line_cycle = (t + 4) % kLineCycles;
    const bool main_screen = line >= kTopBorder && line < kTopBorder + kScreenLines && line_cycle >= 2 * kRasterOffset;
    int mask = 3;
    if ((vmpr_ & kVmprMode) == 0) {
      mask = main_screen || (line_cycle & 0x40) == 0 ? 7 : 3;
    } else if (main_screen && !screen_off()) {
      mask = 7;
    }
    return mask - ((t + 2) & mask);
  }

  // The CPU's next T-state: a memory access to the ASIC's RAM waits for its slot, as does any I/O
  // to the ASIC's ports (&F8-&FF), which always comes 1 in 8. Waits are taken at T1 and timed as at
  // T3 (memory) or T4 (I/O), where the ASIC samples them.
  void contend(int t) {
    const auto rq = cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)];
    if (rq == 0) {
      return;
    }
    const auto& r = cpu_.Regs;
    auto pair = [&](std::uint16_t lo, std::uint16_t hi) { return static_cast<std::uint16_t>(r[lo] | (r[hi] << 8)); };
    if (rq == Cpu::BIO1 || rq == Cpu::WIO1) {
      const auto port = rq == Cpu::BIO1 ? pair(Cpu::C, Cpu::B) : pair(Cpu::Z, Cpu::W);
      if ((port & 0xFF) >= 0xF8) {
        cpu_.TotalExecutedCycles += 7 - ((t + 3 + 2) & 7);
      }
      return;
    }
    if (rq >= Cpu::BIO1) {
      return;
    }
    std::uint16_t addr = 0;
    switch (rq) {
    case Cpu::PCh: addr = pair(Cpu::PCl, Cpu::PCh); break;
    case Cpu::SPh: addr = pair(Cpu::SPl, Cpu::SPh); break;
    case Cpu::A: addr = pair(Cpu::F, Cpu::A); break;
    case Cpu::B: addr = pair(Cpu::C, Cpu::B); break;
    case Cpu::D: addr = pair(Cpu::E, Cpu::D); break;
    case Cpu::H: addr = pair(Cpu::L, Cpu::H); break;
    case Cpu::W: addr = pair(Cpu::Z, Cpu::W); break;
    case Cpu::Ixh: addr = pair(Cpu::Ixl, Cpu::Ixh); break;
    case Cpu::Iyh: addr = pair(Cpu::Iyl, Cpu::Iyh); break;
    case Cpu::I: addr = pair(Cpu::R, Cpu::I); break;
    default: return;
    }
    if (contended_[addr >> 14]) {
      cpu_.TotalExecutedCycles += memory_wait(t + 2);
    }
  }

  // ---- video ----

  // The raster position of frame cycle t: line and cell (8 T-states, 16 mode 3 pixels).
  static std::pair<int, int> raster(int t) {
    const int r = std::max(0, t - kRasterOffset);
    return {r / kLineCycles, (r % kLineCycles) / 8};
  }

  // Draws every cell the raster has passed, up to frame cycle t, with the ASIC's state as it is now.
  void render_to(int t) {
    auto [line, cell] = raster(std::min(t, kFrameCycles));
    if (t >= kFrameCycles) {
      line = kLines;
      cell = 0;
    }
    while (frame_line_ < line || (frame_line_ == line && frame_cell_ < cell)) {
      const int to = frame_line_ < line ? 48 : cell;
      draw(frame_line_, frame_cell_, to);
      if (frame_line_ < line) {
        ++frame_line_;
        frame_cell_ = 0;
      } else {
        frame_cell_ = to;
      }
    }
  }

  void draw(int line, int from, int to) {
    if (line < kViewTop || line >= kViewTop + kViewLines) {
      return;
    }
    from = std::max(from, kViewLeftCell);
    to = std::min(to, kViewLeftCell + kViewCells);
    if (from >= to) {
      return;
    }
    auto* row = framebuffer_.data() + static_cast<std::ptrdiff_t>(line - kViewTop) * kWidth;
    const auto colour = [&](int index) { return palette_[clut_[static_cast<std::size_t>(index & 15)]]; };
    const auto border = colour(((border_ & 0x20) >> 2) | (border_ & 0x07));
    const bool screen_line = line >= kTopBorder && line < kTopBorder + kScreenLines;
    const int y = line - kTopBorder;
    const auto* mem = ram_page(screen_page());
    for (int cell = from; cell < to; ++cell) {
      auto* px = row + (cell - kViewLeftCell) * 16;
      if (screen_off()) {
        std::fill(px, px + 16, 0xFF000000u);
        continue;
      }
      if (!screen_line || cell < kSideCells || cell >= kSideCells + 32 || mem == nullptr) {
        std::fill(px, px + 16, border);
        continue;
      }
      const int x = cell - kSideCells;
      switch ((vmpr_ & kVmprMode) >> 5) {
      case 0:
      case 1: {  // modes 1 and 2: a byte of pixels and its attribute
        const bool m1 = (vmpr_ & kVmprMode) == 0;
        const std::size_t data_at = m1 ? static_cast<std::size_t>(((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2) | x)
                                       : static_cast<std::size_t>((y << 5) | x);
        const std::size_t attr_at = m1 ? static_cast<std::size_t>(6144 + ((y >> 3) << 5) + x) : data_at + 0x2000;
        const std::uint8_t data = mem[data_at], attr = mem[attr_at];
        int ink = ((attr >> 3) & 8) | (attr & 7), paper = (attr >> 3) & 15;
        if (flash_ && (attr & 0x80) != 0) {
          std::swap(ink, paper);
        }
        const auto ci = colour(ink), cp = colour(paper);
        for (int b = 0; b < 8; ++b) {
          px[b * 2] = px[b * 2 + 1] = (data >> (7 - b) & 1) != 0 ? ci : cp;
        }
        break;
      }
      case 2: {  // mode 3: 2 bits a pixel, 512 across; the index is HMPR bits 6-5, then the pixel's
                 // two bits swapped (the MiSTer core's video.sv; the manual's "CLUT in mode 3")
        const int hi = (hmpr_ & kHmprMd3) >> 3;
        for (int b = 0; b < 4; ++b) {
          const std::uint8_t data = mem[static_cast<std::size_t>((y << 7) + x * 4 + b)];
          for (int p = 0; p < 4; ++p) {
            const int v = (data >> (6 - 2 * p)) & 3;
            px[b * 4 + p] = colour(hi | ((v & 1) << 1) | (v >> 1));
          }
        }
        break;
      }
      default: {  // mode 4: 4 bits a pixel, 256 across
        for (int b = 0; b < 4; ++b) {
          const std::uint8_t data = mem[static_cast<std::size_t>((y << 7) + x * 4 + b)];
          px[b * 4] = px[b * 4 + 1] = colour(data >> 4);
          px[b * 4 + 2] = px[b * 4 + 3] = colour(data & 15);
        }
        break;
      }
      }
    }
  }

  [[nodiscard]] const std::uint8_t* ram_page(int pg) const {
    return pg < internal_pages_ ? ram_.data() + static_cast<std::size_t>(pg) * kPage : nullptr;
  }

  // ATTR (&FF): the byte the ASIC is showing (mode 1/2: the attribute; mode 3/4: the cell's last byte).
  [[nodiscard]] std::uint8_t attribute(int t) const {
    auto [line, cell] = raster(t);
    line -= kTopBorder;
    cell -= kSideCells;
    if (cell < 0) {
      --line;
      cell = 31;
    }
    if (line < 0 || line >= kScreenLines || cell > 31) {
      line = kScreenLines - 1;
      cell = 31;
    }
    const auto* mem = ram_page(screen_page());
    if (mem == nullptr) {
      return 0xFF;
    }
    if (mode34()) {
      return mem[static_cast<std::size_t>((line << 7) + cell * 4 + 3)];
    }
    if ((vmpr_ & kVmprMode) == 0) {
      return mem[static_cast<std::size_t>(6144 + ((line >> 3) << 5) + cell)];
    }
    return mem[static_cast<std::size_t>((line << 5) + cell + 0x2000)];
  }

  // HPEN (&1F8): the screen line being drawn, or 192 in the border. LPEN (&F8): the horizontal
  // position (in screen pixels, low two bits clear) and the border's CLUT bit 0.
  // HPEN steps with the ASIC's line counter, at the start of the right border (as the line interrupt
  // does), not with the raster 64 T later; screen line 0 starts at its first pixel (SimCoupe).
  [[nodiscard]] std::uint8_t hpen(int t) const {
    const int line = t / kLineCycles - kTopBorder;
    const bool shown = line >= 0 && line < kScreenLines && (line > 0 || t % kLineCycles >= 2 * kRasterOffset);
    return static_cast<std::uint8_t>(shown ? line : kScreenLines);
  }
  [[nodiscard]] std::uint8_t lpen(int t) const {
    const int r = std::max(0, t - kRasterOffset) % kLineCycles;
    const int x = std::clamp((r - kSideCells * 8) * 2, 0, 255);
    return static_cast<std::uint8_t>((x & 0xFC) | (txfmst(frame_base_ + t) ? kLpenTxfmst : 0) | (border_ & 1));
  }
  // MIDI out's TXFMST: a byte is going out (set from the write until 32 us after its interrupt)
  [[nodiscard]] bool txfmst(std::int64_t at) const { return at < midi_int_at_ + kMidiTxfmst; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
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
    auto& c = cpu_;
    using C = Cpu;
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
  // The CPU's data reads and writes (not its opcode fetches): the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    mem_access_hook_ = std::move(hook);
    return true;
  }
  // The CPU has one callback before each instruction; the trace and the hooks share it.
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
  // The CPU's view of memory, as paged now, without side effects.
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t a) { return read(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      rom_domain_.rebind(rom_);
      domain_ptrs_ = {&ram_domain_, &rom_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the MGT mouse ----

  // Each read of &FFFE (A8-A15 high) takes the next nibble of nine: a strobe and a dummy (&F), the
  // buttons (active low), then Y and X as 12-bit two's complement, high nibble first. The movement is
  // taken when the buttons nibble is reached and cleared once all nine have been read; after 38 us
  // without a read the mouse starts again at the strobe. (SimCoupe's Mouse.cpp, read for the protocol.)
  std::uint8_t mouse_read() {
    if (now() - mouse_last_read_ > kCpuHz * 38 / 1'000'000) {
      mouse_nibble_ = 0;
    }
    mouse_last_read_ = now();
    if (mouse_nibble_ == 2) {
      mouse_read_x_ = mouse_dx_;
      mouse_read_y_ = mouse_dy_;
    }
    std::uint8_t v = 0x0F;
    const auto x = static_cast<unsigned>(mouse_read_x_) & 0xFFF, y = static_cast<unsigned>(mouse_read_y_) & 0xFFF;
    switch (mouse_nibble_) {
    case 0:
    case 1: v = 0x0F; break;
    case 2: v = static_cast<std::uint8_t>(~mouse_buttons_ & 0x0F); break;
    case 3: v = static_cast<std::uint8_t>((y >> 8) & 0x0F); break;
    case 4: v = static_cast<std::uint8_t>((y >> 4) & 0x0F); break;
    case 5: v = static_cast<std::uint8_t>(y & 0x0F); break;
    case 6: v = static_cast<std::uint8_t>((x >> 8) & 0x0F); break;
    case 7: v = static_cast<std::uint8_t>((x >> 4) & 0x0F); break;
    default: v = static_cast<std::uint8_t>(x & 0x0F); break;
    }
    if (++mouse_nibble_ == 9) {
      // all read: the movement reported comes off what has built up; on round from the buttons
      mouse_dx_ -= mouse_read_x_;
      mouse_dy_ -= mouse_read_y_;
      mouse_read_x_ = mouse_read_y_ = 0;
      mouse_nibble_ = 1;
    }
    return static_cast<std::uint8_t>(0xF0 | v);
  }

  // ---- tape: the deck on EAR (port &FE bit 6), its controls and auto play/stop ----

  struct TapeLink final : devices::TapeHost {
    SamCoupe* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  // EAR as the CPU reads it. With auto play on, a loader is recognised as the ZX core does: the same
  // IN, a short interval, and exactly one register stepping by one, sixteen times in a row (the SAM
  // ROM's edge loop counts in C).
  bool ear(int) {
    if (!deck_.loaded()) {
      return false;
    }
    if (auto_tape_) {
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      const auto c = now();
      const std::array<std::uint16_t, 7> regs{cpu_.Regs[Cpu::A], cpu_.Regs[Cpu::B], cpu_.Regs[Cpu::C], cpu_.Regs[Cpu::D],
                                              cpu_.Regs[Cpu::E], cpu_.Regs[Cpu::H], cpu_.Regs[Cpu::L]};
      const auto delta = c - monitor_last_cycle_;
      if (delta > 0 && delta < 200 && pc == monitor_pc_) {
        int changed = 0, diff = 0;
        for (std::size_t i = 0; i < regs.size(); ++i) {
          if (monitor_regs_[i] != regs[i]) {
            diff = monitor_regs_[i] - regs[i];
            ++changed;
          }
        }
        monitor_count_ = changed == 1 && (diff == 1 || diff == -1) ? monitor_count_ + 1 : 0;
        if (monitor_count_ >= 16 && !deck_.playing()) {
          deck_.play();
        }
      }
      if (deck_.playing() && monitor_count_ >= 16) {
        tape_idle_frames_ = 50;
      }
      monitor_regs_ = regs;
      monitor_pc_ = pc;
      monitor_last_cycle_ = c;
    }
    if (accelerate_ && deck_.playing()) {
      accelerate();
    }
    return deck_.playing() && deck_.ear_bit(now());
  }

  // ---- loader acceleration, flash loading and auto-boot (the ROM's own code, found by its bytes) ----

  // ROM 3.1's edge loop (&2051; SimCoupe's EDGLP): IN A,(&FE) : INC C : RET Z : XOR B : AND &40 :
  // LD A,B : JR Z back. C counts the passes up (it times the pulse; 0 is the timeout), B's bit 6 is the
  // level last seen. Run from uncontended memory with interrupts off (the ROM loads after DI), a pass
  // is 47 T made exactly 48 by the ASIC's 1-in-8 I/O slot. At such an IN, with no edge yet, the passes
  // until an IN would see the edge are skipped: the tape jumps to it (and as far past it as that IN
  // would come), C and R step as those passes would have stepped them, and this IN reads the new
  // level, so the loop ends by itself and the loader's own code runs on.
  static constexpr int kEdgePass = 48;
  void accelerate() {
    static constexpr std::array<std::uint8_t, 10> kLoop = {0xDB, 0xFE, 0x0C, 0xC8, 0xA8, 0xE6, 0x40, 0x78, 0x28, 0xF6};
    const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);  // just past the IN
    const auto at = static_cast<std::uint16_t>(pc - 2);
    for (std::size_t i = 0; i < kLoop.size(); ++i) {
      if (read(static_cast<std::uint16_t>(at + i)) != kLoop[i]) {
        return;
      }
    }
    if (cpu_.IFF1() || contended_[at >> 14] || contended_[(at + kLoop.size() - 1) >> 14]) {
      return;
    }
    // the loader is reading the tape (auto play stays on, though C now steps by more than one)
    tape_idle_frames_ = 50;
    monitor_count_ = 16;
    const auto cycle = now();
    const auto remaining = deck_.cycles_to_next_edge(cycle);
    const bool level = deck_.ear_level();
    if (remaining <= 0 || level != ((cpu_.Regs[Cpu::B] & 0x40) != 0)) {
      return;  // an edge already: this IN sees it
    }
    const auto passes = (remaining + kEdgePass - 1) / kEdgePass;
    const int c = cpu_.Regs[Cpu::C];
    if (c + passes + 1 > 0xFF) {
      return;  // the count runs out first: the loader times out, in its own time
    }
    deck_.skip_edge(cycle, passes * kEdgePass - remaining);
    cpu_.Regs[Cpu::C] = static_cast<std::uint8_t>(c + passes);
    const int r = cpu_.Regs[Cpu::R];
    cpu_.Regs[Cpu::R] = static_cast<std::uint8_t>((r & 0x80) | ((r + 7 * passes) & 0x7F));  // 7 M1s a pass
    monitor_regs_[2] = cpu_.Regs[Cpu::C];
  }

  // The ROM's tape and start-up addresses, found as SimCoupe finds them: each by a byte pattern seen
  // once in its ROM half (so other ROM versions work too). -1 where not found.
  struct RomHooks {
    int ldstrt = -1;    // LDSTRT: the loader's start, after the break test (call nn : ret z : LD B,8)
    int loadexit = -1;  // LOADEXIT: LD A,L : CP 1 : RET (L, the parity, 0 for a good load)
    int loadfail = -1;  // LOADFAIL: XOR H : RET NZ (A the type wanted, H the type read)
    int wtfk = -1;      // WTFK: the start-up screen's CALL READKEY : JR Z,WTFK (the return address)
  } hooks_;

  void find_rom_hooks() {
    const auto find = [&](std::size_t half, std::initializer_list<int> pattern, int offset) {
      const auto* base = rom_.data() + half * kPage;
      int found = -1;
      for (std::size_t i = 0; i + pattern.size() <= kPage; ++i) {
        std::size_t k = 0;
        for (const int b : pattern) {
          if (b >= 0 && base[i + k] != b) {
            break;
          }
          ++k;
        }
        if (k == pattern.size()) {
          if (found >= 0) {
            return -1;  // more than once: not trusted
          }
          found = static_cast<int>(i);
        }
      }
      return found < 0 ? -1 : static_cast<int>((half == 1 ? 0xC000 : 0) + found + offset);
    };
    hooks_.ldstrt = find(1, {0xCD, -1, -1, 0xC8, 0x06, 0x08}, 4);
    hooks_.loadexit = find(1, {0x7D, 0xFE, 0x01, 0xC9}, 0);
    hooks_.loadfail = find(1, {0xAC, 0xC0, 0x79}, 0);
    hooks_.wtfk = find(0, {0xCD, -1, -1, 0x28, 0xFB}, 3);
  }

  // At each instruction's fetch (the CPU link). Flash loading: at LDSTRT in ROM 1 with a data block
  // next on the tape, the block goes straight into memory and the loader returns through LOADEXIT.
  void on_exec_fetch(std::uint16_t a) {
    if (a == hooks_.ldstrt && section_page_[3] == kRom1) [[unlikely]] {
      flash_load();
    }
  }

  // As the ROM loads: HL the destination, DE and (&5AC8) the length (bits 0-15 and 16-23), A' the
  // block's type byte, F' carry set for LOAD (clear: VERIFY, left to the ROM). The block is its type
  // byte, the data and a parity byte; the bytes go in through the CPU's view of memory, HMPR stepping
  // on as the ROM steps it when the destination passes &BFFF. On the way out, as the ROM's own loop
  // leaves them: L the parity (0: good), H the parity byte, DE 0, HL' past the data. Anything else (no
  // tape, a playing tape part way through a block, another type of block, a Spectrum header, too few
  // bytes, a verify) loads as on the machine. A block of a type the ROM isn't asking for is passed
  // over at once, where the machine would let it play by: the tape moves on to the next block and the
  // ROM leaves through LOADFAIL as its own loop does on reading that type byte (AF swapped with AF',
  // so A holds the type wanted, and H the type read), then looks for the next block.
  void flash_load() {
    if (hooks_.loadexit < 0 || hooks_.loadfail < 0 || !deck_.loaded() || (deck_.playing() && deck_.position() != 0) ||
        (cpu_.Regs[Cpu::F_s] & 0x01) == 0) {
      return;
    }
    const auto& blocks = deck_.blocks();
    auto index = static_cast<std::size_t>(std::max(0, deck_.current_block()));
    const auto metadata = [](const devices::TapeBlock& b) {
      return b.data.empty() && b.periods.empty() && b.pause_tstates == 0 && b.command == devices::TapeCommand::None;
    };
    while (index < blocks.size() && metadata(blocks[index])) {
      ++index;
    }
    if (index >= blocks.size()) {
      return;
    }
    const auto& block = blocks[index];
    if (block.type != devices::TapeBlockType::StandardSpeedData && block.type != devices::TapeBlockType::TurboSpeedData) {
      return;
    }
    const auto& data = block.data;
    const std::size_t wanted = (static_cast<std::size_t>(read(0x5AC8)) << 16) | cpu_.reg16(Cpu::E, Cpu::D);
    if (data.empty() || data[0] == 0) {
      return;
    }
    if (data[0] != cpu_.Regs[Cpu::A_s]) {
      std::swap(cpu_.Regs[Cpu::A], cpu_.Regs[Cpu::A_s]);
      std::swap(cpu_.Regs[Cpu::F], cpu_.Regs[Cpu::F_s]);
      cpu_.Regs[Cpu::H] = data[0];
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(hooks_.loadfail));
      deck_.stop();
      deck_.set_current_block(index + 1 < blocks.size() ? static_cast<int>(index + 1) : 0);
      return;
    }
    if (data.size() < wanted + 2) {
      return;
    }
    auto dest = cpu_.reg16(Cpu::L, Cpu::H);
    std::uint8_t parity = data[0];
    for (std::size_t i = 0; i < wanted; ++i) {
      const auto byte = data[i + 1];
      parity ^= byte;
      write(dest, byte);
      dest = static_cast<std::uint16_t>(dest + 1);
      if (dest >= 0xC000) {
        hmpr_ = static_cast<std::uint8_t>(hmpr_ + 1);  // IN A,(&FB) : INC A : OUT (&FB),A
        page();
        dest = static_cast<std::uint16_t>(dest - 0x4000);
      }
    }
    const auto check = data[wanted + 1];
    parity ^= check;
    cpu_.Regs[Cpu::H] = check;
    cpu_.Regs[Cpu::L] = parity;
    cpu_.set_reg16(Cpu::E, Cpu::D, 0);
    cpu_.set_reg16(Cpu::L_s, Cpu::H_s, dest);
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(hooks_.loadexit));
    // the tape on to the next block, stopped, ready for the next load
    deck_.stop();
    deck_.set_current_block(index + 1 < blocks.size() ? static_cast<int>(index + 1) : 0);
    ++flash_loads_;
  }

  // Auto-boot: armed when a disk goes into drive 1, or at power-on or reset with one there; for the
  // next 400 frames, once the ROM waits at its start-up screen (WTFK's return address on the stack,
  // as SimCoupe tests for it), F9 is pressed for it twice: the first leaves the start-up screen for
  // BASIC, the second (BASIC keeps it) boots the disk. Missed in that time (the machine was elsewhere),
  // it is dropped.
  static constexpr int kAutoBootWait = 400;
  void arm_auto_boot() {
    if (auto_boot_ && drives_[0].disk != nullptr) {
      auto_boot_wait_ = kAutoBootWait;
      auto_boot_step_ = -1;
    }
  }

  [[nodiscard]] bool at_startup_screen() const {
    if (hooks_.wtfk < 0 || section_page_[0] != kRom0) {
      return false;
    }
    const auto sp = cpu_.reg16(Cpu::SPl, Cpu::SPh);
    for (int i = 0; i < 15; ++i) {
      const auto at = static_cast<std::uint16_t>(sp + i * 2);
      if ((read(at) | (read(static_cast<std::uint16_t>(at + 1)) << 8)) == hooks_.wtfk) {
        return true;
      }
    }
    return false;
  }

  // Each frame, after the keyboard is read: F9 held for frames 0-3 of the sequence and 10-13.
  void auto_boot_frame() {
    if (auto_boot_wait_ > 0) {
      --auto_boot_wait_;
      if (at_startup_screen()) {
        auto_boot_wait_ = 0;
        auto_boot_step_ = 0;
      }
    }
    if (auto_boot_step_ < 0) {
      return;
    }
    if (auto_boot_step_ < 4 || (auto_boot_step_ >= 10 && auto_boot_step_ < 14)) {
      keys_[2] &= static_cast<std::uint8_t>(~0x80);  // F9: row 2, bit 7
    }
    auto_boot_step_ = auto_boot_step_ + 1 < 14 ? auto_boot_step_ + 1 : -1;
  }

  void tape_button(int b) {
    switch (b) {
    case 0: deck_.play(); tape_idle_frames_ = 50; monitor_count_ = 16; break;
    case 1: deck_.stop(); break;
    case 2: deck_.rewind(); break;
    case 3: deck_.skip_block(true); break;
    case 4: deck_.skip_block(false); break;
    case 5: deck_.record(); break;  // RECORD with PLAY: MIC (port &FE bit 3) goes onto the tape (decision 20)
    default: break;
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      deck_.load(e->value);
    } else {
      deck_.eject();
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      out.push_back(devices::tape_block_type_name(b.type));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  // ---- DriveActivity and DriveLight: the two 3.5" drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (const auto& d : drives_) {
      DriveActivity::Drive a;
      a.kind = "3.5inch";
      a.motor = d.motor_on;
      a.disk = d.disk != nullptr;
      a.steps = d.steps_taken;
      a.step_ms = 6;  // the VL1772's fastest rate, which SAMDOS uses
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] bool light_on() const override { return fdc_[0].busy() || fdc_[1].busy(); }

  // ---- DiskInfo: what each drive's disk holds (the disk panel), its catalogue SAMDOS's ----

  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = drives_[static_cast<std::size_t>(drive & 1)];
    return {d.current_cylinder(), d.motor_on};
  }
  // Analysed once per disk (it reads every track twice); a disk the machine writes to keeps its first
  // report until it goes back in.
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = drives_[d].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();  // (re-read once the machine has written to it)
      std::string name;
      if (const auto current = disks_[d].current(); current && *current < disks_[d].entries().size()) {
        name = disks_[d].entries()[*current].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return sam::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"sam"}; }

  // ---- MediaBay: Drive 1 and Drive 2 ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == kTapeSlot) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = devices::read_tape(image);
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
    if (hdd_slot(slot)) {
      std::string error;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      auto img = devices::AtaImage::open(std::move(image), &error);
      if (!img) {
        throw std::runtime_error("Not a hard disk image: " + error);
      }
      hdd_hash_ = hash;
      hdd_ = std::make_unique<devices::AtaImage>(std::move(*img));
      hdd_name_ = std::move(name);
      ata_.attach(hdd_.get());
      return 0;
    }
    if (!floppy_slot(slot)) {
      throw std::out_of_range("the SAM Coupé has two drives and a tape");
    }
    devices::FluxDisk flux;
    try {
      flux = devices::load_sam_disk(image, name);
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = disks_[slot].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (!floppy_slot(slot)) {
      return;
    }
    disks_[slot].set_current(index);
    load_drive(slot);
    if (slot == 0 && index) {
      arm_auto_boot();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (hdd_slot(slot)) {
      if (index == 0 && hdd_) {
        ata_.attach(nullptr);
        hdd_.reset();
        hdd_hash_ = 0;
        hdd_name_.clear();
      }
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
      return;
    }
    if (!floppy_slot(slot)) {
      return;
    }
    if (disks_[slot].current() == index) {
      select(slot, std::nullopt);
    }
    disks_[slot].remove(index);
    in_drive_[slot] = disks_[slot].current();
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = floppy_slot(slot) ? disks_[slot].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  // A disk the machine wrote to, back as a file (decision 20): its own format, or an MGT.
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return floppy_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kTapeSlot) {
      // the tape in the deck, recorded on: its whole signal as a CSW
      if (tapes_.current() != index || !deck_.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(deck_.blocks()), "csw"};
    }
    if (hdd_slot(slot)) {
      if (!hdd_ || index != 0 || hdd_->written_sectors() == 0) {
        return std::nullopt;
      }
      const auto dot = hdd_name_.rfind('.');
      return Written{hdd_->contents(), dot == std::string::npos ? std::string("hdf") : hdd_name_.substr(dot + 1)};
    }
    const auto* q = floppy_slot(slot) ? &disks_[slot] : nullptr;
    if (q == nullptr || index >= q->entries().size()) {
      return std::nullopt;
    }
    const auto& e = q->entries()[index];
    if (!e.value || !e.value->has_writes()) {
      return std::nullopt;
    }
    return devices::write_disk_image(*e.value, e.name, "mgt");
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = floppy_slot(slot) ? disks_[slot].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (hdd_slot(slot)) {
      return hdd_ ? std::vector<std::string>{hdd_name_} : std::vector<std::string>{};
    }
    return floppy_slot(slot) ? disks_[slot].names() : slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (hdd_slot(slot)) {
      return hdd_ ? std::optional<std::size_t>(0) : std::nullopt;
    }
    return floppy_slot(slot) ? disks_[slot].current() : slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded() ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
                                               : std::nullopt;
  }

  // the machine
  Cpu cpu_;
  devices::Saa1099 saa_;
  // SoundChipLog: the frame's SAA writes, while a VGM log is being made (not state)
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  devices::OneBitBeeper beeper_{"beeper"};
  bool sambus_clock_ = false;
  // the Quazar SID, when fitted: its samples queue until the frame's audio takes them
  static constexpr std::uint64_t kSidHz = 985'248;
  static constexpr unsigned kSidChunk = 20'000;
  std::unique_ptr<devices::Sid> sid_;
  std::vector<std::int16_t> sid_buf_, sid_fifo_, mixed_;
  std::size_t sid_read_ = 0;
  std::uint64_t sid_done_ = 0;
  std::int16_t sid_last_ = 0;
  int sid_volume_ = 75;
  devices::Msm6242 clock_{kCpuHz};
  // Blue Alpha's VoiceBox, when fitted (an SP0256-AL2 on its usual 3.12 MHz)
  static constexpr std::uint16_t kVoiceBoxPort = 0xFF7F;
  static constexpr std::int64_t kVoiceBoxHz = 3'120'000;
  std::unique_ptr<devices::Sp0256Clocked> voicebox_;
  bool dallas_clock_ = false;
  devices::Ds17887 dallas_;
  // the Atom Lite in drive 2's bay: its latch, its ATA device (one card), and its own Dallas clock
  bool atom_lite_ = false;
  // or the original Atom: the same latch, and its two data latches (no clock)
  bool atom_ = false;
  std::uint8_t atom_latch_ = 0, atom_read_latch_ = 0, atom_write_latch_ = 0;
  devices::AtaDevice ata_;
  std::unique_ptr<devices::AtaImage> hdd_;
  std::uint64_t hdd_hash_ = 0;
  std::string hdd_name_;
  devices::Ds17887 atom_dallas_;
  // Drive 2's slot holds the Atom Lite's card when it is fitted
  [[nodiscard]] bool hdd_slot(std::size_t slot) const { return (atom_lite_ || atom_) && slot == 1; }
  [[nodiscard]] bool floppy_slot(std::size_t slot) const {
    return slot == 0 || (slot == 1 && !atom_lite_ && !atom_);
  }
  // the printer ports, and a DAC in either (a cosmetic setting: sound only)
  enum class Parallel { None, MonoDac, StereoDac };
  std::array<Parallel, 2> parallel_{Parallel::None, Parallel::None};
  std::array<std::uint8_t, 2> printer_data_{}, printer_control_{};
  std::array<devices::Dac8, 2> dac_{devices::Dac8("parallel1"), devices::Dac8("parallel2")};
  // the DAC at &7C (SAMVox or Paula): two stereo pairs, mixed
  enum class Dac7c { None, SamVox, Paula };
  Dac7c dac7c_kind_ = Dac7c::None;
  std::array<devices::Dac8, 2> dac7c_{devices::Dac8("dac7c_a"), devices::Dac8("dac7c_b")};
  devices::StereoSynth synth_;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  std::array<devices::Wd1772, 2> fdc_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  static constexpr std::size_t kTapeSlot = 2;
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, 6'000'000.0 / 3'500'000.0};  // tape timings are 3.5 MHz T-states
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};  // (the disk panel's reports, cached)
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  bool accelerate_ = true;
  bool flash_load_ = false;
  bool auto_boot_ = true;
  int auto_boot_wait_ = 0;   // frames left to find the start-up screen (0: not armed)
  int auto_boot_step_ = -1;  // the frame of the F9 presses (-1: none)
  std::uint64_t flash_loads_ = 0;  // blocks flash-loaded (not state: for tests and hosts)
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  int tape_idle_frames_ = 0;
  int monitor_count_ = 0;
  std::uint16_t monitor_pc_ = 0;
  std::int64_t monitor_last_cycle_ = 0;
  std::array<std::uint16_t, 7> monitor_regs_{};
  std::int64_t frame_base_ = 0;  // the cycles of the frames before this one (a clock that runs on)
  std::int64_t fdc_cycle_ = 0;   // the drives have been run up to here
  Model model_ = Model::Coupe512;
  int internal_pages_ = 32, external_pages_ = 0;
  std::vector<std::uint8_t> ram_, rom_, scratch_;
  std::array<const std::uint8_t*, 4> read_{};
  std::array<std::uint8_t*, 4> write_{};
  std::array<int, 4> section_page_{};
  std::array<bool, 4> contended_{};
  std::uint8_t lmpr_ = 0, hmpr_ = 0, vmpr_ = 0, lepr_ = 0, hepr_ = 0, border_ = 0, line_int_ = 0xFF;
  std::array<std::uint8_t, 16> clut_{};
  int asic_hold_ = 0;
  bool flash_ = false;
  int flash_count_ = 0;
  std::array<std::uint8_t, 9> keys_{};
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 9> key_index_ = [] {
    std::array<std::array<int, 8>, 9> a{};
    for (auto& row : a) {
      row.fill(-1);
    }
    return a;
  }();
  std::size_t btn_reset_ = 0, btn_power_ = 0, btn_nmi_ = 0;
  std::array<Joystick, 2> joystick_{Joystick::Sam1, Joystick::Sam2};
  std::array<std::array<std::size_t, 5>, 2> stick_index_{};
  std::uint8_t kempston_ = 0;
  bool mouse_fitted_ = false;
  // a printer on port 1: what it printed this frame (emu::Printer; output only, not in the state)
  bool printer_fitted_ = false;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;  // (a strobe takes two OUTs: far more than a frame can send)
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  // MIDI out: the bytes sent this frame (emu::MidiOut; output only), and when its interrupt starts (state)
  std::vector<emu::MidiOut::Byte> midi_sent_;
  static constexpr std::size_t kMidiRoom = 1024;  // (320 us a byte: 63 a frame at most)
  std::int64_t midi_int_at_ = -(std::int64_t{1} << 40);
  [[nodiscard]] std::span<const emu::MidiOut::Byte> midi_sent() const override { return midi_sent_; }
  bool record_midi_ = false;  // (a setting)
  [[nodiscard]] bool record_midi() const override { return record_midi_; }
  std::size_t axis_mouse_x_ = 0, axis_mouse_y_ = 0;
  std::array<std::size_t, 3> mouse_button_index_{};
  int mouse_dx_ = 0, mouse_dy_ = 0, mouse_read_x_ = 0, mouse_read_y_ = 0;
  int mouse_nibble_ = 0;
  std::uint8_t mouse_buttons_ = 0;
  std::int64_t mouse_last_read_ = 0;

  // video
  const std::array<std::uint32_t, 128> palette_ = make_palette();
  std::vector<std::uint32_t> framebuffer_;
  int frame_line_ = 0, frame_cell_ = 0;  // how far this frame has been drawn
  std::span<const std::int16_t> audio_;

  // the debug hooks (not part of the state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> mem_access_hook_;  // the debugger's Read and Write watchpoints
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{
      {"disk1", "Drive 1", devices::with_flux_extensions({"mgt", "dsk", "sad", "sdf", "img", "td0", "sbt"})},
      {"disk2", "Drive 2", devices::with_flux_extensions({"mgt", "dsk", "sad", "sdf", "img", "td0", "sbt"})},
      {"tape", "Tape", {"tap", "tzx", "csw", "wav", "pzx"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->mem_access_hook_) [[unlikely]] {
    m->mem_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook_) [[unlikely]] {
    m->mem_access_hook_(a, true);
  }
  m->write(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) {
  if (m->flash_load_) [[unlikely]] {
    m->on_exec_fetch(a);
  }
}

class SamCoupeFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"coupe512", "SAM Coupé (512K)", "The SAM Coupé with 512K.", {{"machine", s("Coupe512")}}},
        {"coupe256", "SAM Coupé (256K)", "The first SAM Coupé, 256K.", {{"machine", s("Coupe256")}}},
        {"coupe512-1mb",
         "SAM Coupé with 1 MB external",
         "The 512K SAM Coupé with a 1 MB external memory pack.",
         {{"machine", s("Coupe512")}, {"external_mb", SettingValue(std::int64_t{1})}}},
        {"elite", "SAM Élite", "The SAM Élite.", {{"machine", s("Elite")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"samcoupe", "", "SAM Coupé", "SAM Coupé", "Vitrine contributors",
                                "The SAM Coupé (256K and 512K) and the SAM Élite.",
                                "MGT", 1989};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80B, 6 MHz", "MGT ASIC", "Philips SAA1099", "512K", "3.5-inch disk (VL1772), cassette"},
        {"Coupe256", "", "", "", "256K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFirmware = emu::with_midi_module_firmware({
        {"sam.rom",
         "SAM Coupé ROM (32K)",
         true,
         {{"c86601633fb61a8c517f7657aad9af4e6870f2ee", 32768, "ROM v3.1", KnownDump::Status::Ideal},
          {"d390f0be420dfb12b1e54a4f528b5055d7d97e2a", 32768, "ROM v3.0", KnownDump::Status::Ideal}}},
        {"sam.sp0256al2",
         "SP0256-AL2 speech ROM (for the VoiceBox)",
         false,
         {{"e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc", 2048, "SP0256-AL2", KnownDump::Status::Ideal}}},
        {"sam.atomlite",
         "Atom Lite boot ROM (32K, for the Atom Lite hard disk)",
         false,
         {{"b2303b7200f5a17b54b841af9f0604db7bbdd1ab", 32768, "Atom Lite boot ROM v2.2", KnownDump::Status::Ideal}}},
    });
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<SamCoupe>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        // where the SAM's keys sit: SYMBOL at the corners (Ctrl), CNTRL beside it (Left Alt), EDIT right
        // of the space bar (AltGr)
        {"Key Shift", "Left Shift, Right Shift"},
        {"Mouse Button 1", "Mouse Left"},
        {"Mouse Button 2", "Mouse Right"},
        {"Mouse Button 3", "Mouse Middle"},
        {"Key Symbol", "Left Ctrl, Right Ctrl"},
        {"Key Cntrl", "Left Alt"},
        {"Key Edit", "Right Alt"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Delete", "Backspace"},
        {"Key Escape", "Escape"},
        {"Key Tab", "Tab"},
        {"Key Caps", "CapsLock"},
        {"Key Minus", "-"},
        {"Key Plus", "="},
        {"Key Equals", "["},
        {"Key Quote", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "., Keypad ."},
        {"Key Inv", "\\, /"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key F") + c] = std::string("Keypad ") + c;  // the SAM's F-keys on the keypad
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
      b[n + "Button"] = pad + "A";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& samcoupe_factory() {
  static const SamCoupeFactory factory;
  return factory;
}

} // namespace vitrine::cores
