// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Atari 8-bit computers (see docs/atari800.md). The machine is in machine.h; this is the core around it:
// settings, the controller, the firmware, the picture and the media.

#include "cores/atari800/atari800.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "cores/atari800/keyboard.h"
#include "cores/atari800/machine.h"
#include "cores/atari800/osk.h"
#include "cores/atari800/palette.h"
#include "cores/atari800/program.h"
#include "cores/atari800/tape.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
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
using atari800::Model;

// AltirraOS and Altirra BASIC (firmware/atari800/README.md): the fallback when Atari's ROMs aren't found.
constexpr const char* kAltirraOs800 = "1cbbdd12e5722bb802058c789fcd31ba61092d41";
constexpr const char* kAltirraOsXl = "bc5c2507c356b05b381ce49bcb42496c57858c1d";
constexpr const char* kAltirraBasic = "95778af5688ec180baa9db364577d113bfc189ea";

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The computer to emulate: the 400 and 800 (1979: 8-52K, four joystick ports, BASIC on a cartridge), the "
               "1200XL, 600XL and 800XL (1983: the XL OS, BASIC built into the 600XL and 800XL) or the 65XE, 130XE "
               "(128K), 800XE and XE Game System (1985-87). The 800XL is the default: most software runs on it.",
               "800XL",
               {{"400", "Atari 400"},
                {"800", "Atari 800"},
                {"1200XL", "Atari 1200XL"},
                {"600XL", "Atari 600XL"},
                {"800XL", "Atari 800XL"},
                {"65XE", "Atari 65XE"},
                {"130XE", "Atari 130XE"},
                {"800XE", "Atari 800XE"},
                {"XEGS", "Atari XE Game System"}});
    s.add_enum("video", "Video standard",
               "NTSC (60 Hz, 262 lines: the American machines) or PAL (50 Hz, 312 lines: the European ones). Software "
               "written for one often runs too fast, too slow or with its colours wrong on the other. Automatic: the "
               "model's own (PAL for the 800XE, sold only in Europe; NTSC for the rest).",
               "Auto", {{"Auto", "Automatic"}, {"NTSC", "NTSC"}, {"PAL", "PAL"}});
    s.add_enum("os", "Operating system",
               "The OS ROM: Atari's revisions (OS-A and OS-B for the 400/800; the XL/XE OS revisions 1-4; the 1200XL's "
               "10 and 11), or AltirraOS, a free replacement shipped with Vitrine. Automatic: the model's own, else "
               "AltirraOS.",
               "Auto",
               {{"Auto", "Automatic"},
                {"OSA", "OS-A (400/800)"},
                {"OSB", "OS-B (400/800)"},
                {"XL1", "XL/XE OS revision 1 (600XL)"},
                {"XL2", "XL/XE OS revision 2 (800XL)"},
                {"XL3", "XL/XE OS revision 3 (65XE, 130XE)"},
                {"XL4", "XL/XE OS revision 4 (XEGS)"},
                {"1200XL10", "1200XL OS revision 10"},
                {"1200XL11", "1200XL OS revision 11"},
                {"Altirra", "AltirraOS"}});
    s.add_enum("basic", "BASIC",
               "Atari BASIC: built into the XL/XE (OPTION held at power-on turns it off), a cartridge on the 400/800. "
               "Automatic: on when the machine starts with nothing to boot, off when it boots a disk, tape, program "
               "or cartridge (many games need the memory BASIC takes).",
               "Auto", {{"Auto", "Automatic"}, {"On", "On"}, {"Off", "Off"}});
    s.add_enum("basic_rom", "BASIC ROM",
               "Which BASIC: revision A (the 400/800's cartridge), B (the 600XL and 800XL: it has bugs), C (the XE "
               "range), or Altirra BASIC (free, shipped with Vitrine). Automatic: the model's own, else Altirra BASIC.",
               "Auto", {{"Auto", "Automatic"}, {"A", "Revision A"}, {"B", "Revision B"}, {"C", "Revision C"},
                        {"Altirra", "Altirra BASIC"}});
    s.add_enum("memory", "Memory",
               "The RAM fitted. The 400 and 800: 8K to 48K (52K with the $C000 block filled); the 600XL: 16K or 64K "
               "(with the 1064 module); the XL/XE: 64K, the 130XE's 128K, or 320K, 576K and 1088K expansions (RAMBO "
               "and COMPY banking through PORTB). Automatic: the model's own.",
               "Auto",
               {{"Auto", "Automatic"}, {"8", "8K"}, {"16", "16K"}, {"32", "32K"}, {"40", "40K"}, {"48", "48K"},
                {"52", "52K"}, {"64", "64K"}, {"128", "128K (130XE)"}, {"320", "320K (RAMBO)"},
                {"576", "576K (COMPY)"}, {"1088", "1088K (RAMBO)"}});
    s.add_enum("video_chip", "Video chip",
               "The 400/800's colour chip: the GTIA (from 1982, with its three extra graphics modes) or the CTIA of the "
               "first machines. The XL/XE all have the GTIA.",
               "GTIA", {{"GTIA", "GTIA"}, {"CTIA", "CTIA"}});
    s.add_enum("drives", "Disk drives", "How many disk drives are on the SIO bus (D1: to D4:).", "1",
               {{"0", "None"}, {"1", "One"}, {"2", "Two"}, {"3", "Three"}, {"4", "Four"}});
    s.add_enum("drive_type", "Disk drive model",
               "The drives: the 810 (single density, 90K) or the 1050 (enhanced density as well, 130K). They time "
               "their transfers, steps and sectors differently, which copy protection can tell.",
               "810", {{"810", "Atari 810"}, {"1050", "Atari 1050"}});
    for (const char* port : {"1", "2", "3", "4"}) {
      s.add_enum(std::string("port") + port, std::string("Controller port ") + port,
                 std::string("What is plugged into controller port ") + port +
                     ": a joystick or a pair of paddles (the pointer turns the first, its buttons fire them). The "
                     "400/800 have four ports, the XL/XE two.",
                 "Joystick", {{"Joystick", "Joystick"}, {"Paddles", "Paddles"}, {"None", "Nothing"}});
    }
    s.add_bool("autostart", "Boot media when inserted",
               "A disk put in drive 1, a tape, a program file or a cartridge restarts the machine and boots it, as you "
               "would by switching off and on with it in (holding START for a tape).",
               true);
    s.add_bool("xegs_keyboard", "XEGS keyboard",
               "The XE Game System's detachable keyboard plugged in. Without it, the XEGS starts Missile Command.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "TV or monitor",
               "What the Atari is plugged into: a TV through its RF modulator (composite: the luma and chroma share "
               "the signal, so on NTSC the high-resolution modes' fine detail shows the artifact colours games of the "
               "time were drawn for), a monitor on the 800's or XL's monitor socket (luma and chroma separate: sharp, "
               "no artifacts), or clean (the colours as the palette has them, no decoder).",
               "Clean", {{"TV", "TV (composite)"}, {"Monitor", "Monitor (luma and chroma)"}, {"Clean", "Clean"}});
    s.add_enum("palette", "Colours",
               "How the GTIA's 256 colours look: as an NTSC or PAL television shows them (Altirra's measured defaults), "
               "a warmer NTSC tint, or the 400/800's darker NTSC output. Automatic: NTSC or PAL as the machine is.",
               "Auto", {{"Auto", "Automatic"}, {"NTSC", "NTSC"}, {"NTSCWarm", "NTSC (contemporary)"},
                        {"NTSC800", "NTSC (400/800)"}, {"PAL", "PAL"}});
    s.add_bool("nonlinear_mixing", "POKEY output curve",
               "Mix POKEY's four channels through its measured output curve (uneven volume steps, the louder channels "
               "compressed) rather than adding them plainly.",
               true);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "400") return Model::A400;
  if (v == "800") return Model::A800;
  if (v == "1200XL") return Model::A1200XL;
  if (v == "600XL") return Model::A600XL;
  if (v == "65XE") return Model::A65XE;
  if (v == "130XE") return Model::A130XE;
  if (v == "800XE") return Model::A800XE;
  if (v == "XEGS") return Model::Xegs;
  return Model::A800XL;
}

std::string sha1_of(const std::vector<std::uint8_t>& d) { return sha1_hex(std::as_bytes(std::span(d))); }

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Get Tape Status"};

// The system bus as a memory domain: what the CPU sees, read without side effects (writes go through the bus).
class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(atari800::Machine& m) : m_(m) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m_.peek(static_cast<std::uint16_t>(a)); }
  void poke(std::uint64_t a, std::uint8_t v) override {
    const auto addr = static_cast<std::uint16_t>(a);
    if (addr < 0xD000 || addr >= 0xD800) {
      m_.write(addr, v);
    }
  }

private:
  atari800::Machine& m_;
};

class Atari800Core final : public Core,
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
                           private ExecHooks {
public:
  explicit Atari800Core(const CoreCreateParams& params) : controller_def_("Atari 8-bit Controller") {
    const auto& sync = params.sync_settings;
    atari800::Config config;
    config.model = model_of(sync.get_string("model"));
    const bool xl = atari800::is_xl(config.model);
    const auto& video = sync.get_string("video");
    config.pal = video == "PAL" || (video == "Auto" && config.model == Model::A800XE);
    config.ctia = !xl && sync.get_string("video_chip") == "CTIA";
    const auto get = [&](std::string_view id) { return params.firmware ? params.firmware(id) : std::nullopt; };
    const auto message = [&](const std::string& m) {
      if (params.message) {
        params.message(m);
      }
    };

    // the OS
    std::string os = sync.get_string("os");
    if (os == "Auto") {
      switch (config.model) {
        case Model::A400:
        case Model::A800: os = config.pal ? "OSA" : "OSB"; break;
        case Model::A1200XL: os = "1200XL11"; break;
        case Model::A600XL: os = "XL1"; break;
        case Model::A800XL: os = "XL2"; break;
        case Model::Xegs: os = "XL4"; break;
        default: os = "XL3"; break;
      }
    }
    const bool xl_os = os != "OSA" && os != "OSB";
    if (os != "Altirra" && xl_os != xl) {
      throw std::runtime_error(xl ? "The XL/XE models need an XL/XE OS (revisions 1-4, 10-11) or AltirraOS."
                                  : "The 400 and 800 need OS-A, OS-B or AltirraOS.");
    }
    std::optional<std::vector<std::uint8_t>> rom;
    if (os == "OSA") {
      rom = get(config.pal ? "atari800.os_a_pal" : "atari800.os_a_ntsc");
      if (!rom) {
        rom = get(config.pal ? "atari800.os_a_ntsc" : "atari800.os_a_pal");
      }
    } else if (os == "OSB") {
      rom = get("atari800.os_b_ntsc");
    } else if (os == "XL1") {
      rom = get("atari800.os_xl_r1");
    } else if (os == "XL2") {
      rom = get("atari800.os_xl_r2");
    } else if (os == "XL3") {
      rom = get("atari800.os_xl_r3");
    } else if (os == "XL4") {
      rom = get("atari800.os_xl_r4");
    } else if (os == "1200XL10") {
      rom = get("atari800.os_1200xl_r10");
    } else if (os == "1200XL11") {
      rom = get("atari800.os_1200xl_r11");
    }
    if (!rom && os != "Altirra") {
      if (sync.get_string("os") != "Auto") {
        throw std::runtime_error("The " + os + " OS ROM is missing: see the firmware manager, or choose AltirraOS.");
      }
      message("Atari's OS ROM isn't there: AltirraOS instead");
    }
    if (!rom) {
      rom = get(xl ? "atari800.altirra_os_xl" : "atari800.altirra_os_800");
      if (!rom) {
        throw std::runtime_error("AltirraOS is missing (firmware/atari800).");
      }
    }
    config.os = std::move(*rom);

    // BASIC
    std::string basic_rom = sync.get_string("basic_rom");
    if (basic_rom == "Auto") {
      switch (config.model) {
        case Model::A400:
        case Model::A800: basic_rom = "A"; break;
        case Model::A600XL:
        case Model::A800XL: basic_rom = "B"; break;
        default: basic_rom = "C"; break;
      }
    }
    std::optional<std::vector<std::uint8_t>> basic;
    if (basic_rom == "A") {
      basic = get("atari800.basic_a");
    } else if (basic_rom == "B") {
      basic = get("atari800.basic_b");
    } else if (basic_rom == "C") {
      basic = get("atari800.basic_c");
    }
    if (!basic) {
      basic = get("atari800.altirra_basic");
    }
    if (basic && config.model != Model::A1200XL) {
      config.basic = std::move(*basic);
    }
    if (config.model == Model::Xegs) {
      if (auto game = get("atari800.xegs_game")) {
        config.game = std::move(*game);
      }
    }
    basic_mode_ = sync.get_string("basic");
    config.basic_on = basic_mode_ != "Off";

    // memory
    const auto& mem = sync.get_string("memory");
    if (mem == "Auto") {
      switch (config.model) {
        case Model::A400: config.ram_kb = 16; break;
        case Model::A800: config.ram_kb = 48; break;
        case Model::A600XL: config.ram_kb = 16; break;
        case Model::A130XE: config.ram_kb = 128; break;
        default: config.ram_kb = 64; break;
      }
    } else {
      config.ram_kb = std::stoi(mem);
    }
    config.keyboard = config.model != Model::Xegs || sync.get_bool("xegs_keyboard");
    config.drives = std::stoi(sync.get_string("drives"));
    drive_type_ = sync.get_string("drive_type") == "1050" ? atari800::DriveType::A1050 : atari800::DriveType::A810;
    autostart_ = sync.get_bool("autostart");
    const int ports = xl ? 2 : 4;
    for (int p = 0; p < ports; ++p) {
      const auto& kind = sync.get_string("port" + std::to_string(p + 1));
      port_kind_[static_cast<std::size_t>(p)] = kind == "Paddles" ? 1 : kind == "None" ? 2 : 0;
    }
    for (int p = ports; p < 4; ++p) {
      port_kind_[static_cast<std::size_t>(p)] = 2;
    }

    machine_ = std::make_unique<atari800::Machine>(std::move(config));
    machine_->sio().configure(machine_->config().drives, drive_type_, machine_->cpu_hz());
    if (machine_->config().basic_on && basic_mode_ == "Auto") {
      // (Automatic: on at power-on with nothing to boot)
    }
    build_controller();

    ram_domain_ = std::make_unique<ByteSpanDomain>("Main RAM", std::span(machine_->ram()).first(0x10000));
    domains_ = {ram_domain_.get()};
    if (machine_->ram().size() > 0x10000) {
      ext_domain_ = std::make_unique<ByteSpanDomain>("Extended RAM", std::span(machine_->ram()).subspan(0x10000));
      domains_.push_back(ext_domain_.get());
    }
    bus_domain_ = std::make_unique<BusDomain>(*machine_);
    domains_.push_back(bus_domain_.get());
    os_domain_ = std::make_unique<ByteSpanDomain>("OS ROM", std::span(machine_->os_rom()), false);
    domains_.push_back(os_domain_.get());
    if (!machine_->basic_rom().empty()) {
      basic_domain_ = std::make_unique<ByteSpanDomain>("BASIC ROM", std::span(machine_->basic_rom()), false);
      domains_.push_back(basic_domain_.get());
    }

    picture_.assign(static_cast<std::size_t>(devices::Gtia::kWidth * devices::Gtia::kLines), 0xFF000000u);
    audio_.reserve(8192);
    for (int d = 0; d < machine_->sio().drive_count(); ++d) {
      disk_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
      media_slots_.push_back({d == 0 ? "disk" : "disk" + std::to_string(d + 1), "Drive " + std::to_string(d + 1),
                              {"atr", "xfd", "dcm", "atx"}});
    }
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"cas", "wav"}});
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"car", "rom", "bin"}});
    program_slot_ = media_slots_.size();
    media_slots_.push_back({"program", "Program", {"xex", "com", "exe", "obx"}});
    start_power_on(false);
    put_settings(params.settings);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.execute_frame();
    if (boot_frames_ > 0) {
      --boot_frames_;
    }
    if (boot_key_frames_ > 0) {
      --boot_key_frames_;
    }
    if (tape_boot_ > 0) {
      // A tape boot, as one is done by hand: PLAY down, START held from power on, and a key pressed for the
      // OS's beep. The OS looks at START only after its memory test (the XL's well over a second in) and the beep
      // comes after that, so START stays down and a key goes down once a second until the motor starts.
      --tape_boot_;
      if (m.motor_on() || tape_boot_ == 0) {
        tape_boot_ = 0;
        boot_frames_ = boot_key_frames_ = 0;
      } else {
        boot_frames_ = std::max(boot_frames_, 2);
        if (tape_boot_ % 50 == 0 && tape_boot_ <= 1100) {
          boot_key_frames_ = 4;
        }
      }
    }
    if (flags.render_video) {
      render();
    }
    const auto a = m.frame_audio();
    audio_.assign(flags.render_audio ? a.begin() : a.end(), a.end());
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_cycles())};
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int w = devices::Gtia::kWidth, h = devices::Gtia::kLines;
    // pixel aspect: the high-resolution pixel clock (7.16 MHz NTSC, 7.09 MHz PAL) against square pixels (12.27
    // MHz NTSC, 14.75 MHz PAL), a line two square pixels tall
    const int vw = machine_->config().pal ? w * 1475 / 1418 : w * 1227 / 1432;
    return {picture_.data(), w, h, w, vw, h, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    const std::uint64_t lines = machine_->config().pal ? 312 : 262;
    return machine_->config().pal ? Rational{17734475, 10 * 114 * lines} : Rational{3579545, 2 * 114 * lines};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    auto kind = s.get_string("palette");
    atari800::PaletteKind k = atari800::PaletteKind::Ntsc;
    if (kind == "Auto") {
      k = machine_->config().pal ? atari800::PaletteKind::Pal : atari800::PaletteKind::Ntsc;
    } else if (kind == "NTSCWarm") {
      k = atari800::PaletteKind::NtscContemporary;
    } else if (kind == "NTSC800") {
      k = atari800::PaletteKind::Ntsc800;
    } else if (kind == "PAL") {
      k = atari800::PaletteKind::Pal;
    }
    palette_ = atari800::atari_palette(k);
    const auto& display = s.get_string("display");
    clean_ = display == "Clean";
    const bool pal = machine_->config().pal;
    devices::TvDecoder::Params p;
    p.standard = pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
    p.input = display == "TV" ? devices::TvDecoder::Input::Composite : devices::TvDecoder::Input::LumaChroma;
    // the high-resolution pixel clock is twice the colour clock: on NTSC the colour clock is the subcarrier (two
    // pixels a cycle of it: the artifacts); PAL's subcarrier is 5/4 of its colour clock
    p.subcarrier_num = pal ? 5 : 1;
    p.subcarrier_den = pal ? 8 : 2;
    p.pixel_hz = pal ? 7'093'790.0 : 7'159'090.0;
    p.luma_hz = display == "TV" ? 3'200'000.0 : 5'000'000.0;
    p.chroma_hz = display == "TV" ? 900'000.0 : 1'200'000.0;
    p.delay_line = pal;
    p.chroma_scale = 1.0f;
    decoder_.set_params(p);
    signal_ = atari800::atari_signal(k);
    machine_->set_nonlinear_audio(s.get_bool("nonlinear_mixing"));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("atari800", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.sync("boot_frames", boot_frames_);
      ar.sync("boot_console", boot_console_);
      ar.sync("tape_play_at", tape_play_at_);
      ar.sync("boot_key_frames", boot_key_frames_);
      ar.sync("tape_boot", tape_boot_);
      ar.section("media", 1, [&] {
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          if (disk_slot_[d] == ~std::size_t{0}) {
            continue;
          }
          disks_[d].sync_state(ar, "atari800/disk" + std::to_string(d + 1));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(static_cast<int>(d));
          }
          // what the machine wrote to each disk: its whole image again
          for (auto& e : disks_[d].entries()) {
            bool written = e.value && e.value->dirty();
            ar.sync("written", written);
            if (written) {
              std::vector<std::uint8_t> atr;
              if (!ar.is_reading()) {
                atr = e.value->to_atr();
              }
              ar.sync_vector("atr", atr);
              if (ar.is_reading()) {
                *e.value = devices::atari8::DiskImage::load(atr, "state.atr");
                load_drive(static_cast<int>(d));
              }
            }
          }
        }
        carts_.sync_state(ar, "atari800/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          in_port_ = carts_.current();
          if (const auto* e = carts_.current_entry()) {
            machine_->set_cartridge(atari800::Cartridge::from_image(*e->value, e->name));
          } else {
            machine_->set_cartridge(std::nullopt);
          }
        }
        tapes_.sync_state(ar, "atari800/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        programs_.sync_state(ar, "atari800/program");
      });
      machine_->sync_state(ar);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
      case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
      case ServiceId::OnScreenKeyboard:
        return machine_->config().model == Model::Xegs && !machine_->config().keyboard
                   ? nullptr
                   : static_cast<OnScreenKeyboard*>(this);
      case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
      case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
      case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
      case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
      case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
      case ServiceId::Tracer: return static_cast<Tracer*>(this);
      case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
      case ServiceId::DriveActivity:
        return machine_->sio().drive_count() > 0 ? static_cast<DriveActivity*>(this) : nullptr;
      case ServiceId::DiskInfo: return machine_->sio().drive_count() > 0 ? static_cast<DiskInfo*>(this) : nullptr;
      case ServiceId::CartridgeInfo: return static_cast<CartridgeInfo*>(this);
      default: return nullptr;
    }
  }
  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return ram_domain_.get(); }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks (the 6502) ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu();
    return {{"A", c.A, 8}, {"X", c.X, 8}, {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16}};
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
  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek_fn(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles, ANTIC's line.cycle";
  }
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
  // The Atari's I/O is memory-mapped: a "port" write is a write to $D000-$D7FF (POKEY's at $D200).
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
          trace_sink_({"====IRQ/NMI====", {}});
        }
        const auto& c = machine_->cpu();
        const auto d = devices::disassemble_m6502(pc, peek_fn(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        char regs[112];
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%s Cy:%llu Ln:%03d.%03d", c.A, c.X, c.Y, c.S,
                      flags.c_str(), static_cast<unsigned long long>(machine_->cycles()), machine_->antic().y(),
                      machine_->antic().x());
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

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return atari800::keyboard_rows(machine_->config().model);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {atari800::keyboard_shape(machine_->config().model)};
  }

private:
  // ---- the picture ----
  void render() {
    const std::uint8_t* f = machine_->gtia().frame();
    if (clean_) {
      for (std::size_t i = 0; i < picture_.size(); ++i) {
        picture_[i] = palette_[f[i]];
      }
      return;
    }
    // through the TV's or monitor's decoder: each pixel's luma and chroma as GTIA makes them
    const auto n = picture_.size();
    sig_y_.resize(n);
    sig_u_.resize(n);
    sig_v_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
      const auto& c = signal_[f[i]];
      sig_y_[i] = c[0];
      sig_u_[i] = c[1];
      sig_v_[i] = c[2];
    }
    constexpr int w = devices::Gtia::kWidth, h = devices::Gtia::kLines;
    // (the colour clock divides the line exactly: the subcarrier's phase is the same at every line's start)
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, 0.0, 0.0, false, picture_.data(), w);
  }

  // ---- power and booting ----
  // The machine switched off and on. `booting` media holds BASIC off (OPTION) when BASIC is automatic, and a tape
  // holds START.
  void start_power_on(bool booting, bool tape = false) {
    auto& m = *machine_;
    const bool xl = atari800::is_xl(m.config().model);
    const bool basic = basic_mode_ == "On" || (basic_mode_ == "Auto" && !booting);
    if (!xl) {
      m.set_basic_cartridge(basic);
    }
    m.power_on();
    boot_console_ = 0;
    tape_boot_ = 0;
    if (xl && !basic) {
      boot_console_ |= 4;  // OPTION
    }
    if (tape) {
      boot_console_ |= 1;  // START
      tape_boot_ = 1200;     // (until the motor starts, twenty seconds at most)
      m.tape_press_play();
    }
    tape_play_at_ = boot_key_frames_ = 0;
    boot_frames_ = boot_console_ != 0 ? 60 : 0;
  }

  // ---- MediaBay ----
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] int disk_of_slot(std::size_t slot) const {
    for (std::size_t d = 0; d < disk_slot_.size(); ++d) {
      if (disk_slot_[d] == slot) {
        return static_cast<int>(d);
      }
    }
    return -1;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int d = disk_of_slot(slot); d >= 0) {
      auto disk = std::make_shared<devices::atari8::DiskImage>(devices::atari8::DiskImage::load(image, name));
      auto& q = disks_[static_cast<std::size_t>(d)];
      const auto index = q.add(std::move(name), hash, std::move(disk));
      if (!q.current()) {
        select(slot, index);
        if (d == 0 && autostart_) {
          start_power_on(true);
        }
      }
      return index;
    }
    if (slot == cart_slot_) {
      (void)atari800::Cartridge::from_image(image, name);  // (throws for an image that isn't one)
      const auto index = carts_.add(std::move(name), hash, std::make_shared<std::vector<std::uint8_t>>(std::move(image)));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == tape_slot_) {
      auto blocks = atari800::tape_blocks(image, name, machine_->cpu_hz());
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, index);
        if (autostart_) {
          start_power_on(true, true);
        }
      }
      return index;
    }
    if (slot == program_slot_) {
      auto disk = atari800::program_disk(image, name);  // (throws for a file that isn't a program)
      const auto index = programs_.add(std::move(name), hash, std::make_shared<std::vector<std::uint8_t>>(std::move(disk)));
      if (!programs_.current()) {
        select(slot, index);
      }
      return index;
    }
    throw std::out_of_range("no such media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (const int d = disk_of_slot(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(d);
      return;
    }
    if (slot == cart_slot_) {
      carts_.set_current(index);
      in_port_ = carts_.current();
      if (const auto* e = carts_.current_entry()) {
        machine_->insert_cartridge(atari800::Cartridge::from_image(*e->value, e->name));
        start_power_on(true);
      } else {
        machine_->eject_cartridge();
        start_power_on(false);
      }
      return;
    }
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (slot == program_slot_) {
      programs_.set_current(index);
      if (const auto* e = programs_.current_entry(); e != nullptr && machine_->sio().drive_count() > 0) {
        // the program boots from a disk made for it (its loader and the file), in drive 1
        auto disk = std::make_shared<devices::atari8::DiskImage>(devices::atari8::DiskImage::load(*e->value, "program.atr"));
        machine_->sio().drive(0).disk = std::move(disk);
        in_drive_[0] = std::nullopt;
        start_power_on(true);
      }
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (const int d = disk_of_slot(slot); d >= 0) {
      auto& q = disks_[static_cast<std::size_t>(d)];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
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
    if (slot == tape_slot_) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
      return;
    }
    if (slot == program_slot_) {
      programs_.remove(index);
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = disk_of_slot(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    return slot == cart_slot_      ? carts_.names()
           : slot == tape_slot_    ? tapes_.names()
           : slot == program_slot_ ? programs_.names()
                                   : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = disk_of_slot(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    return slot == cart_slot_      ? carts_.current()
           : slot == tape_slot_    ? tapes_.current()
           : slot == program_slot_ ? programs_.current()
                                   : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    const int d = disk_of_slot(slot);
    if (slot == tape_slot_) {
      if (index != tapes_.current() || !machine_->tape_has_recording()) {
        return std::nullopt;
      }
      std::vector<atari800::TapeRecordView> records;
      machine_->tape_record_view(records);
      return Written{atari800::write_cas(machine_->tape_record_baud(), records), "cas"};
    }
    if (d < 0) {
      return std::nullopt;
    }
    const auto& entries = disks_[static_cast<std::size_t>(d)].entries();
    if (index >= entries.size() || !entries[index].value || !entries[index].value->dirty()) {
      return std::nullopt;
    }
    return Written{entries[index].value->to_atr(), "atr"};
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = disk_of_slot(slot);
    if (d < 0) {
      return std::nullopt;
    }
    const auto* e = disks_[static_cast<std::size_t>(d)].current_entry();
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = disk_of_slot(slot);
    if (d < 0) {
      return false;
    }
    auto* e = disks_[static_cast<std::size_t>(d)].current_entry();
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck().blocks().size()) {
      return false;
    }
    machine_->deck().set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck().loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck().current_block()))
               : std::nullopt;
  }

  void load_drive(int d) {
    const auto i = static_cast<std::size_t>(d);
    in_drive_[i] = disks_[i].current();
    const auto* e = disks_[i].current_entry();
    machine_->sio().drive(d).disk = e != nullptr ? e->value : nullptr;
  }
  void load_tape() {
    if (in_deck_ == tapes_.current() && in_deck_ && machine_->deck().loaded()) {
      return;  // (already in the deck: selected again, as the host does after adding it, PLAY stays down)
    }
    in_deck_ = tapes_.current();
    machine_->tape_press_stop();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck().load(e->value);
    } else {
      machine_->deck().eject();
    }
  }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck().loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck().playing() || machine_->tape_recording(); }
  [[nodiscard]] bool tape_recording() const override { return machine_->tape_recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override { return BlankTape{atari800::blank_cas(), "cas"}; }
  [[nodiscard]] int current_block() const override { return machine_->deck().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : block_details()) {
      out.push_back(b.title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck().elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck().length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] std::vector<TapeDeckStatus::Block> block_details() const override {
    return atari800::tape_block_details(machine_->deck());
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override {
    return machine_->sio().busy() || (machine_->motor_on() && machine_->deck().playing());
  }
  [[nodiscard]] std::string light_label() const override { return machine_->sio().busy() ? "Disk" : "Tape"; }

  // ---- DriveActivity ----
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    const auto& sio = machine_->sio();
    for (int d = 0; d < sio.drive_count(); ++d) {
      const auto& dr = sio.drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";  // the 810 and 1050 are 5.25-inch drives (no recordings of their own yet)
      a.motor = dr.motor;
      a.disk = dr.disk != nullptr;
      a.steps = dr.steps;
      a.step_ms = sio.drive_type() == atari800::DriveType::A1050 ? 20 : 5;
      out.push_back(a);
    }
    return out;
  }

  // ---- DiskInfo ----
  [[nodiscard]] int disk_drives() const override { return machine_->sio().drive_count(); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (drive < 0 || drive >= machine_->sio().drive_count()) {
      return {};
    }
    const auto& d = machine_->sio().drive(drive);
    return {d.track, d.motor};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (drive < 0 || drive >= machine_->sio().drive_count()) {
      return std::nullopt;
    }
    const auto& disk = machine_->sio().drive(drive).disk;
    if (!disk) {
      return std::nullopt;
    }
    const auto* e = disks_[static_cast<std::size_t>(drive)].current_entry();
    return devices::atari8::disk_report(*disk, e != nullptr ? e->name : std::string("Program"));
  }

  // ---- CartridgeInfo ----
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const auto& cart = machine_->cartridge();
    if (!cart) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart->name();
    r.type = atari800::Cartridge::type_name(cart->type());
    r.rom = std::to_string(cart->rom_bytes() / 1024) + "K";
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    CartridgeInfo::Live l;
    const auto& cart = machine_->cartridge();
    if (!cart) {
      return l;
    }
    l.values.push_back({"State", std::to_string(cart->state())});
    l.lines.push_back({"RD4", "$8000-$9FFF mapped", cart->rd4()});
    l.lines.push_back({"RD5", "$A000-$BFFF mapped", cart->rd5()});
    return l;
  }

  // ---- the controller ----
  void build_controller() {
    const int ports = atari800::is_xl(machine_->config().model) ? 2 : 4;
    for (int p = 0; p < ports; ++p) {
      const auto ps = std::to_string(p + 1);
      auto& pc = port_[static_cast<std::size_t>(p)];
      if (port_kind_[static_cast<std::size_t>(p)] == 0) {
        for (const char* d : {"Up", "Down", "Left", "Right", "Button"}) {
          pc.buttons.push_back(controller_def_.add_button("P" + ps + " " + d, "Joystick " + ps));
        }
      } else if (port_kind_[static_cast<std::size_t>(p)] == 1) {
        const auto category = "Paddles " + ps;
        pc.paddle_a = controller_def_.add_axis("P" + ps + " Paddle A", {0, 228, 114}, category);
        pc.paddle_b = controller_def_.add_axis("P" + ps + " Paddle B", {0, 228, 114}, category);
        pc.buttons.push_back(controller_def_.add_button("P" + ps + " Paddle A Button", category));
        pc.buttons.push_back(controller_def_.add_button("P" + ps + " Paddle B Button", category));
      }
    }
    if (machine_->config().model != Model::Xegs || machine_->config().keyboard) {
      for (const auto& k : atari800::kKeys) {
        key_buttons_.push_back(controller_def_.add_button(k.control, "Keyboard"));
      }
    }
    btn_start_ = controller_def_.add_button("Start", "Console");
    btn_select_ = controller_def_.add_button("Select", "Console");
    btn_option_ = controller_def_.add_button("Option", "Console");
    btn_reset_ = controller_def_.add_button("Reset", "Console");
    btn_power_ = controller_def_.add_button("Power", "Power");
    btn_next_disk_ = controller_def_.add_button("Next Disk", "Disk");
    btn_prev_disk_ = controller_def_.add_button("Previous Disk", "Disk");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const auto edge = [&](std::size_t button, std::size_t slot) {
      const bool down = input.pressed(button);
      const bool fresh = down && !held_[slot];
      held_[slot] = down;
      return fresh;
    };
    if (edge(btn_power_, 0)) {
      start_power_on(false);
    }
    if (edge(btn_reset_, 1)) {
      m.reset_key();
    }
    for (int dir = 0; dir < 2; ++dir) {
      if (edge(dir == 0 ? btn_next_disk_ : btn_prev_disk_, 2 + static_cast<std::size_t>(dir)) && !disks_.empty()) {
        if (const auto n = disks_[0].neighbour(dir == 0)) {
          select(disk_slot_[0], *n);
        }
      }
    }
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      if (!edge(tape_buttons_[t], 4 + t)) {
        continue;
      }
      switch (t) {
        case 0: m.tape_press_play(); break;
        case 1:
          m.tape_stop_recording();
          m.tape_press_stop();
          break;
        case 2:
          m.tape_stop_recording();
          m.tape_press_stop();
          m.deck().rewind();
          break;
        case 3:
          m.tape_press_stop();
          m.tape_start_recording();
          m.tape_press_play();
          break;
        case 4:
        case 5:
          if (const auto n = tapes_.neighbour(t == 4)) {
            select(tape_slot_, *n);
          }
          break;
        case 6: m.deck().skip_block(true); break;
        case 7: m.deck().skip_block(false); break;
        default: break;
      }
    }
    // the keyboard
    std::uint64_t keys = 0;
    bool shift = false, control = false, brk = false;
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      if (!input.pressed(key_buttons_[i])) {
        continue;
      }
      const auto code = atari800::kKeys[i].code;
      if (code == atari800::kShiftLine) {
        shift = true;
      } else if (code == atari800::kControlLine) {
        control = true;
      } else if (code == atari800::kBreakLine) {
        brk = true;
      } else {
        keys |= 1ull << code;
      }
    }
    if (boot_key_frames_ > 0) {
      keys |= 1ull << 0x21;  // (Space: the key the OS's tape boot waits for)
    }
    m.set_keys(keys, shift, control, brk);
    std::uint8_t console = static_cast<std::uint8_t>((input.pressed(btn_start_) ? 1 : 0) |
                                                     (input.pressed(btn_select_) ? 2 : 0) |
                                                     (input.pressed(btn_option_) ? 4 : 0));
    if (boot_frames_ > 0) {
      console |= boot_console_;
    }
    m.set_console(console);
    // the controller ports
    for (std::size_t p = 0; p < 4; ++p) {
      const auto& pc = port_[p];
      if (port_kind_[p] == 0) {
        std::uint8_t dirs = 0;
        for (std::size_t i = 0; i < 4; ++i) {
          if (input.pressed(pc.buttons[i])) {
            dirs = static_cast<std::uint8_t>(dirs | (1 << i));
          }
        }
        // (a joystick can't press up and down, or left and right, together)
        if ((dirs & 3) == 3) {
          dirs &= static_cast<std::uint8_t>(~3);
        }
        if ((dirs & 12) == 12) {
          dirs &= static_cast<std::uint8_t>(~12);
        }
        m.set_joystick(static_cast<int>(p), dirs, input.pressed(pc.buttons[4]));
        m.set_pot(static_cast<int>(2 * p), 228);
        m.set_pot(static_cast<int>(2 * p + 1), 228);
      } else if (port_kind_[p] == 1) {
        // paddles: their buttons on the stick's left and right lines; a knob turned right counts lower
        const auto pot = [&](std::size_t axis) {
          return static_cast<std::uint8_t>(228 - std::clamp(input.axis(axis), 0, 228));
        };
        m.set_pot(static_cast<int>(2 * p), pot(pc.paddle_a));
        m.set_pot(static_cast<int>(2 * p + 1), pot(pc.paddle_b));
        const auto dirs = static_cast<std::uint8_t>((input.pressed(pc.buttons[0]) ? 4 : 0) |
                                                    (input.pressed(pc.buttons[1]) ? 8 : 0));
        m.set_joystick(static_cast<int>(p), dirs, false);
      } else {
        m.set_joystick(static_cast<int>(p), 0, false);
        m.set_pot(static_cast<int>(2 * p), 228);
        m.set_pot(static_cast<int>(2 * p + 1), 228);
      }
    }
  }

  ControllerDefinition controller_def_;
  std::unique_ptr<atari800::Machine> machine_;
  std::array<std::uint32_t, 256> palette_{};
  std::array<std::array<float, 3>, 256> signal_{};  // each colour's luma and chroma (u, v), for the decoder
  devices::TvDecoder decoder_;
  bool clean_ = false;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> picture_;
  std::vector<std::int16_t> audio_;
  FrameCounters counters_;
  std::string basic_mode_ = "Auto";
  bool autostart_ = true;
  atari800::DriveType drive_type_ = atari800::DriveType::A810;
  int boot_frames_ = 0;
  std::uint8_t boot_console_ = 0;
  int tape_play_at_ = 0;
  int boot_key_frames_ = 0;
  int tape_boot_ = 0;  // frames left to hold START for a tape boot (0: none)

  struct PortControls {
    std::vector<std::size_t> buttons;
    std::size_t paddle_a = 0, paddle_b = 0;
  };
  std::array<PortControls, 4> port_{};
  std::array<int, 4> port_kind_{};  // 0 joystick, 1 paddles, 2 nothing
  std::vector<std::size_t> key_buttons_;
  std::size_t btn_start_ = 0, btn_select_ = 0, btn_option_ = 0, btn_reset_ = 0, btn_power_ = 0;
  std::size_t btn_next_disk_ = 0, btn_prev_disk_ = 0;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 4 + kTapeControls.size()> held_{};

  std::vector<MediaSlot> media_slots_;
  std::array<std::size_t, 4> disk_slot_{~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}};
  std::array<emu::MediaQueue<std::shared_ptr<devices::atari8::DiskImage>>, 4> disks_;
  std::array<std::optional<std::size_t>, 4> in_drive_{};
  std::size_t tape_slot_ = ~std::size_t{0}, cart_slot_ = ~std::size_t{0}, program_slot_ = ~std::size_t{0};
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  emu::MediaQueue<std::shared_ptr<std::vector<std::uint8_t>>> carts_;
  std::optional<std::size_t> in_port_;
  emu::MediaQueue<std::shared_ptr<std::vector<std::uint8_t>>> programs_;

  std::unique_ptr<ByteSpanDomain> ram_domain_, ext_domain_, os_domain_, basic_domain_;
  std::unique_ptr<BusDomain> bus_domain_;
  std::vector<MemoryDomain*> domains_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
};

class Atari800Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"400", "Atari 400", "The 400 with its membrane keyboard.", {{"model", s("400")}}},
        {"800", "Atari 800", "The 800 with its two cartridge slots.", {{"model", s("800")}}},
        {"1200xl", "Atari 1200XL", "The 1200XL.", {{"model", s("1200XL")}}},
        {"600xl", "Atari 600XL", "The 600XL with 16K.", {{"model", s("600XL")}}},
        {"800xl", "Atari 800XL", "The 800XL with 64K and an 810 drive.", {{"model", s("800XL")}}},
        {"800xl-1050",
         "Atari 800XL with a 1050",
         "The 800XL with the 1050 drive (enhanced density).",
         {{"model", s("800XL")}, {"drive_type", s("1050")}}},
        {"65xe", "Atari 65XE", "The 65XE.", {{"model", s("65XE")}}},
        {"130xe", "Atari 130XE", "The 130XE with 128K.", {{"model", s("130XE")}}},
        {"130xe-1050x2",
         "Atari 130XE with two 1050s",
         "The 130XE with two 1050 drives.",
         {{"model", s("130XE")}, {"drives", s("2")}, {"drive_type", s("1050")}}},
        {"800xe", "Atari 800XE", "The 800XE.", {{"model", s("800XE")}}},
        {"xegs", "Atari XE Game System", "The XEGS console with its keyboard.", {{"model", s("XEGS")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"atari800", "A800", "Atari 8-bit", "Atari 8-bit", "Vitrine contributors",
                                "The Atari 400 and 800, the XL range and the XE range, with their disk drives, "
                                "program recorder and cartridges.",
                                "Atari", 1979};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502C, 1.79 MHz", "Atari ANTIC and GTIA", "Atari POKEY", "64K",
         "cassette, 5.25-inch disk, cartridge"},
        {"400", "MOS 6502B, 1.79 MHz", "", "", "16K", ""},
        {"800", "MOS 6502B, 1.79 MHz", "", "", "48K", ""},
        {"600XL", "", "", "", "16K", ""},
        {"130XE", "", "", "", "128K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"atari800.os_a_ntsc", "400/800 OS-A (NTSC)", false,
         {{"f821911f16ed613d72d4b255b3e68ab2d07041ac", 10240, "OS-A NTSC (CO12399B, CO12499A, CO14599A)", S::Ideal}}},
        {"atari800.os_a_pal", "400/800 OS-A (PAL)", false,
         {{"6dd53356159a129ed12367beb3b24a771d41adb0", 10240, "OS-A PAL (CO12399B, CO15199, CO15299)", S::Ideal}}},
        {"atari800.os_b_ntsc", "400/800 OS-B (NTSC)", false,
         {{"db1031585968cfc6ec2ecda5c9a5a52f61444a3b", 10240, "OS-B NTSC (CO12399B, CO12499B, CO14599B)", S::Ideal},
          {"f1f0741b1d34fb4350cf7cb8ab3b6ea11cdd8174", 10240, "OS-B NTSC (XFormer patched)", S::Acceptable}}},
        {"atari800.os_xl_r1", "XL/XE OS revision 1 (600XL)", false,
         {{"881d030656b40bbe48f15a696b28f22c0b752ab0", 16384, "XL OS rev. 1 (CO62024)", S::Ideal}}},
        {"atari800.os_xl_r2", "XL/XE OS revision 2 (800XL)", false,
         {{"ae4f523ba08b6fd59f3cae515a2b2410bbd98f55", 16384, "XL OS rev. 2 (CO61598B)", S::Ideal}}},
        {"atari800.os_xl_r3", "XL/XE OS revision 3 (XE)", false,
         {{"f03b9b93000ee84abb9cf8d6367241006f172182", 16384, "XL/XE OS rev. 3 (C300717)", S::Ideal},
          {"a36b8b20f657580f172749bb0625c08706ed824c", 16384, "XL/XE OS rev. 3B (Arabic 65XE, C101700)", S::Acceptable}}},
        {"atari800.os_xl_r4", "XL/XE OS revision 4 (XEGS)", false,
         {{"decde89fbae90adb591ad2fc553d35f49030c129", 16384, "XL/XE/XEGS OS rev. 4", S::Ideal}}},
        {"atari800.os_1200xl_r10", "1200XL OS revision 10", false,
         {{"83c9afee8828a4026c55f10f920c42f76ad9ff65", 16384, "1200XL OS rev. 10 (CO60616A, CO60617A)", S::Ideal}}},
        {"atari800.os_1200xl_r11", "1200XL OS revision 11", false,
         {{"5833e3a51d3a966a42baea37c40c01186e8a89cc", 16384, "1200XL OS rev. 11 (CO60616B, CO60617B)", S::Ideal}}},
        {"atari800.basic_a", "Atari BASIC revision A", false,
         {{"70cdf57469a208528f78a14275837352e90e20f1", 8192, "Atari BASIC rev. A", S::Ideal}}},
        {"atari800.basic_b", "Atari BASIC revision B", false,
         {{"7ad88dd99ff4a6ee66f6d162074db6f8bef7a9b6", 8192, "Atari BASIC rev. B (CO60302A)", S::Ideal}}},
        {"atari800.basic_c", "Atari BASIC revision C", false,
         {{"3693c9cb9bf3b41bae1150f7a8264992468fc8c0", 8192, "Atari BASIC rev. C (CO24947A)", S::Ideal}}},
        {"atari800.xegs_game", "XEGS Missile Command", false,
         {{"a107db7f16a1129cf9d933c9cf4f013b068c9e82", 8192, "XEGS built-in Missile Command", S::Ideal}}},
        {"atari800.altirra_os_800", "AltirraOS (400/800)", true,
         {{kAltirraOs800, 10240, "AltirraOS 3.44 for the 400/800", S::Acceptable}}},
        {"atari800.altirra_os_xl", "AltirraOS (XL/XE)", true,
         {{kAltirraOsXl, 16384, "AltirraOS 3.44 for the XL/XE", S::Acceptable}}},
        {"atari800.altirra_basic", "Altirra BASIC", true,
         {{kAltirraBasic, 8192, "Altirra BASIC 1.59", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Atari800Core>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override {
    return {"video", "memory", "os", "basic_rom", "port1", "port2", "port3", "port4"};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the Atari's keys sit, by position, on a UK PC keyboard; the console keys on the editing block (the
    // F-keys are the host's)
    std::map<std::string, std::string> b{
        {"Key Esc", "Escape"},        {"Key <", "-"},          {"Key >", "="},          {"Key Delete", "Backspace"},
        {"Key Break", "End"},         {"Key Tab", "Tab"},      {"Key -", "["},          {"Key =", "]"},
        {"Key Return", "Return"},     {"Key Control", "Left Ctrl"},
        {"Key ;", ";"},               {"Key +", "'"},          {"Key *", "#"},          {"Key Caps", "CapsLock"},
        {"Key Shift", "Left Shift, Right Shift"},             {"Key ,", ","},          {"Key .", "."},
        {"Key /", "/"},               {"Key Atari", "\\"},     {"Key Space", "Space"},  {"Key Help", "Delete"},
        {"Start", "Page Up"},         {"Select", "Home"},      {"Option", "Insert"},    {"Reset", "Page Down"},
        {"P1 Button", "Pad1 A"},      {"P2 Button", "Pad2 A"},
        {"P1 Paddle A Button", "Mouse Left"},                  {"P1 Paddle B Button", "Mouse Right"},
    };
    for (const auto& [p, pad] : {std::pair{"P1 ", "Pad1 "}, std::pair{"P2 ", "Pad2 "}}) {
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

}  // namespace

const emu::CoreFactory& atari800_factory() {
  static const Atari800Factory factory;
  return factory;
}

}  // namespace vitrine::cores
