// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Commodore VIC-20 (see docs/vic20.md). The machine is in machine.h; this is the core around it: settings,
// the controller, the firmware, the media and the picture.

#include "cores/vic20/vic20.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "cores/vic20/cartridge.h"
#include "cores/vic20/keyboard.h"
#include "cores/vic20/machine.h"
#include "cores/vic20/media.h"
#include "cores/vic20/osk.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "devices/video/vic6560/vic6560_palette.h"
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
using vic20::Model;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The VIC-20 to emulate: the PAL machine (the 6561 VIC: 50 Hz, a wider screen; the VC-20 in Germany), the "
               "NTSC one (the 6560: 60 Hz; North America), or Japan's VIC-1001 (NTSC, its own KERNAL and katakana "
               "characters). Software was often made for one: a PAL game's screen sits off-centre on NTSC, and its "
               "timing runs fast.",
               "VicPal",
               {{"VicPal", "VIC-20 (PAL)"}, {"VicNtsc", "VIC-20 (NTSC)"}, {"Vic1001", "VIC-1001 (Japan, NTSC)"}});
    s.add_enum("memory", "Memory expansion",
               "The RAM in the expansion port. The VIC-20 has 5K (3.5K free for BASIC); most games need none, many "
               "need 3K, 8K or more, as their labels said. 3K fills $0400-$0FFF (BASIC starts at $0401); 8K and more "
               "fill the 8K blocks from $2000 (BASIC starts at $1201, the screen moves to $1000); 32K adds $A000 as well "
               "(where cartridges go: a cartridge takes its blocks over). The Super Expander (VIC-1211A) is 3K of RAM "
               "and its 4K ROM of graphics and sound commands at $A000 (its ROM is Commodore's: see the firmware "
               "manager).",
               "None",
               {{"None", "None (5K)"},
                {"3K", "3K"},
                {"8K", "8K"},
                {"16K", "16K"},
                {"24K", "24K"},
                {"32K", "32K (and $A000)"},
                {"35K", "35K (3K + 32K)"},
                {"SuperExpander", "Super Expander (3K + its ROM)"}});
    s.add_enum("drive", "Disk drive",
               "A Commodore 1541 on the serial bus as device 8, emulated in full (its own 6502, DOS ROM and mechanism): "
               "D64 and G64 disks. The VIC-20's serial port is the C64's, only slower. Automatic: a 1541-II, else a "
               "1541, when its ROM is found (the drives' ROMs are Commodore's: see the firmware manager).",
               "Auto", {{"Auto", "Automatic"}, {"1541", "Commodore 1541"}, {"1541II", "Commodore 1541-II"}, {"None", "None"}});
    s.add_enum("program_load", "Program files",
               "How a program file (PRG, P00, T64) in the tape slot loads. Put in memory: at once, as LOAD would leave "
               "it, then RUN (a BASIC program is moved to where this machine's BASIC starts, as LOAD moves it). From a "
               "disk: on a disk made for it in drive 8 (a 1541), loaded with LOAD and RUN. From the tape: the KERNAL "
               "loads it from tape at the tape's speed.",
               "Inject", {{"Inject", "Put in memory"}, {"Disk", "From a disk"}, {"Tape", "From the tape"}});
    s.add_enum("port", "Control port",
               "What is plugged into the control port: a joystick, a pair of paddles (moving the pointer across the "
               "picture turns paddle X, up and down paddle Y; the mouse buttons fire them), or a light pen (held to the "
               "screen where the pointer is while the left mouse button is down).",
               "Joystick", {{"Joystick", "Joystick"}, {"Paddles", "Paddles"}, {"LightPen", "Light pen"}});
    s.add_bool("autostart", "Start media when inserted",
               "A cartridge starts itself. A disk or tape put in while BASIC waits at READY. starts itself as well: "
               "LOAD\"*\",8 (,1 for a machine-code file) for a disk, LOAD with PLAY pressed for a tape, then RUN once it "
               "has loaded. The machine still loads it; only the typing is done for you.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "The KERNAL's tape loading runs faster: while it waits for the tape's next pulse, the tape is wound on to "
               "it at once. The machine reads every pulse as it would (the same bytes, the same checksums); only the "
               "waiting is cut. Fast loaders of a game's own aren't affected.",
               true);
    s.add_bool("debug_register", "Test bench register",
               "VICE's test bench register: a program's write to $910F is its result (shown in the Debug memory "
               "domain). For running test programs; off on a real VIC-20.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "Monitor or TV",
               "What the VIC-20 is plugged into, and the bezel drawn round it: a TV through its RF modulator (as most "
               "were), or Commodore's 1701 or 1702 monitor through the video socket. Automatic: a TV.",
               "Auto", {{"Auto", "Automatic"}, {"TV", "TV through the modulator"}, {"1701", "Commodore 1701"}, {"1702", "Commodore 1702"}});
    s.add_enum("signal", "Signal",
               "How the picture reaches the screen: composite (the VIC's colour on its subcarrier, decoded by the set: "
               "fine detail shows false colour, PAL monitors average each line's colour with the last), or clean (the "
               "colours as measured, no monitor). Automatic: composite.",
               "Auto", {{"Auto", "Automatic"}, {"Composite", "Composite"}, {"Clean", "Clean (no monitor)"}});
    s.add_int("h_hold", "H-Hold (1701/1702)",
              "The monitor's horizontal hold knob: turned a little, the picture moves across; too far, it tears.", 0, -20,
              20);
    s.add_int("v_hold", "V-Hold (1701/1702)",
              "The monitor's vertical hold knob: turned too far down, the picture rolls.", 0, -20, 20);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "VicNtsc") return Model::VicNtsc;
  if (v == "Vic1001") return Model::Vic1001;
  return Model::VicPal;
}

vic20::Memory memory_of(const std::string& v) {
  vic20::Memory m;
  if (v == "3K" || v == "35K" || v == "SuperExpander") {
    m.ram123 = true;
  }
  const int blocks = v == "8K" ? 1 : v == "16K" ? 2 : v == "24K" ? 3 : (v == "32K" || v == "35K") ? 4 : 0;
  for (int i = 0; i < blocks; ++i) {
    m.blk[static_cast<std::size_t>(i)] = true;
  }
  return m;
}

// The picture: the part of the VIC's frame a set shows (in the frame's pixels: x = 4 x (cycle - 7)), the default
// screen in the middle of it. VICE's and MAME's normal borders, a little wider.
struct Window {
  int x, width, y, height;
};
Window visible_window(bool pal) { return pal ? Window{16, 240, 28, 284} : Window{0, 216, 16, 245}; }

// The composite sync, in the frame's pixels: the line sync (4.7 us), and the field sync's broad pulses on three
// lines near the frame's top (the chips' own timings aren't documented; these sit in their blanking).
struct Sync {
  int hsync_start, hsync_width, vsync_first;
};
Sync sync_of(bool pal) { return pal ? Sync{260, 21, 4} : Sync{224, 19, 4}; }

std::string sha1_of(const std::vector<std::uint8_t>& data) { return sha1_hex(std::as_bytes(std::span(data))); }

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",        "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block",  "Get Tape Status"};

constexpr std::int32_t kPenAxisMax = 1023;

class Vic20Core final : public Core,
                        private MemoryDomains,
                        private OnScreenKeyboard,
                        private MediaBay,
                        private TapeDeckStatus,
                        private DriveLight,
                        private DriveActivity,
                        private DiskInfo,
                        private CartridgeInfo,
                        private SaveRam,
                        private Debuggable,
                        private Disassembler,
                        private Tracer,
                        private ExecHooks {
public:
  explicit Vic20Core(const CoreCreateParams& params) : controller_def_("Commodore VIC-20 Controller") {
    const auto& sync = params.sync_settings;
    vic20::Config config;
    config.model = model_of(sync.get_string("model"));
    const auto get = [&](std::string_view id) { return params.firmware ? params.firmware(id) : std::nullopt; };
    auto kernal = get(config.model == Model::Vic1001 ? "vic20.kernal.vic1001"
                      : config.model == Model::VicPal ? "vic20.kernal.pal"
                                                      : "vic20.kernal.ntsc");
    if (!kernal) {
      throw std::runtime_error(config.model == Model::Vic1001
                                   ? "The VIC-1001's KERNAL ROM is missing (vic20.kernal.vic1001): see the firmware manager."
                               : config.model == Model::VicPal
                                   ? "The PAL VIC-20's KERNAL ROM is missing (vic20.kernal.pal): see the firmware manager."
                                   : "The NTSC VIC-20's KERNAL ROM is missing (vic20.kernal.ntsc): see the firmware manager.");
    }
    auto basic = get("vic20.basic");
    if (!basic) {
      throw std::runtime_error("The VIC-20's BASIC ROM is missing (vic20.basic): see the firmware manager.");
    }
    auto chargen = get(config.model == Model::Vic1001 ? "vic20.chargen.vic1001" : "vic20.chargen");
    if (!chargen) {
      throw std::runtime_error(config.model == Model::Vic1001
                                   ? "The VIC-1001's character ROM is missing (vic20.chargen.vic1001): see the firmware manager."
                                   : "The VIC-20's character ROM is missing (vic20.chargen): see the firmware manager.");
    }
    config.kernal = std::move(*kernal);
    config.basic = std::move(*basic);
    config.chargen = std::move(*chargen);
    const auto& memory = sync.get_string("memory");
    config.memory = memory_of(memory);
    if (memory == "SuperExpander") {
      auto rom = get("vic20.superexpander");
      if (!rom) {
        throw std::runtime_error("The Super Expander's ROM is missing (vic20.superexpander): see the firmware manager, "
                                 "or choose 3K of memory.");
      }
      config.expansion_rom = std::move(*rom);
    }
    const auto drive = sync.get_string("drive");
    const auto first_1541 = [&]() -> std::optional<std::vector<std::uint8_t>> {
      auto lo = get("vic20.1541.c000"), hi = get("vic20.1541.e000");
      if (!lo || !hi) {
        return std::nullopt;
      }
      lo->insert(lo->end(), hi->begin(), hi->end());
      return lo;
    };
    if (drive == "1541") {
      if (auto rom = first_1541()) {
        config.drive_rom = std::move(*rom);
      } else if (auto ii = get("vic20.1541ii")) {
        config.drive_rom = std::move(*ii);
      } else {
        throw std::runtime_error("The 1541's DOS ROM is missing (vic20.1541.c000 and vic20.1541.e000, or vic20.1541ii): "
                                 "see the firmware manager, or choose no disk drive.");
      }
    } else if (drive == "1541II") {
      auto rom = get("vic20.1541ii");
      if (!rom) {
        throw std::runtime_error("The 1541-II's DOS ROM is missing (vic20.1541ii): see the firmware manager, or choose "
                                 "another disk drive.");
      }
      config.drive_rom = std::move(*rom);
    } else if (drive == "Auto") {
      if (auto ii = get("vic20.1541ii")) {
        config.drive_rom = std::move(*ii);
      } else if (auto rom = first_1541()) {
        config.drive_rom = std::move(*rom);
      }
    }
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.debug_register = sync.get_bool("debug_register");
    program_load_ = sync.get_string("program_load");
    autostart_ = sync.get_bool("autostart");
    port_ = sync.get_string("port");
    machine_ = std::make_unique<vic20::Machine>(std::move(config));
    const auto chip = machine_->vic().chip();
    palette_ = devices::vic6560_rgb_palette(chip);
    window_ = visible_window(machine_->vic().pal());
    build_controller();
    ram_domain_ = std::make_unique<ByteSpanDomain>("Main RAM", std::span(machine_->ram()));
    colour_domain_ = std::make_unique<ByteSpanDomain>("Colour RAM", machine_->colour_ram());
    bus_domain_ = std::make_unique<BusDomain>(machine_);
    vic_domain_ = std::make_unique<VicDomain>(machine_);
    domains_ = {ram_domain_.get(), bus_domain_.get(), colour_domain_.get(), vic_domain_.get()};
    if (machine_->config().debug_register) {
      debug_domain_ = std::make_unique<ByteSpanDomain>("Debug", machine_->debug_register());
      domains_.push_back(debug_domain_.get());
    }
    picture_.assign(static_cast<std::size_t>(window_.width * window_.height), 0xFF000000u);
    audio_.reserve(8192);
    if (machine_->drive() != nullptr) {
      drive_slot_ = media_slots_.size();
      media_slots_.push_back({"drive8", "Drive 8", {"d64", "g64"}});
    }
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"crt", "prg", "bin", "rom", "a0", "b0", "20", "40", "60", "70"}});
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
    if (auto* d = m.drive()) {
      steps_total_ += static_cast<std::uint64_t>(std::abs(d->take_steps()));
      if (d->take_bump()) {
        ++bumps_total_;
        ++steps_total_;
      }
    }
    if (flags.render_video) {
      render();
    }
    const auto samples = m.frame_audio();
    audio_.resize(flags.render_audio ? samples.size() : 0);
    if (flags.render_audio) {
      // the output stage's low-pass (1 kOhm and 100 nF: 1.6 kHz, VICE's model of the board), on both channels
      for (std::size_t i = 0; i < samples.size(); ++i) {
        float& lp = lowpass_[i & 1];
        lp += kLowpassBeta * (static_cast<float>(samples[i]) - lp);
        audio_[i] = static_cast<std::int16_t>(std::clamp(lp, -32768.0f, 32767.0f));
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
    // pixel aspect: the VIC's dot clock against square pixels (PAL 7.375 / 4.4336 MHz; NTSC 6.136 / 4.0909)
    const int vw = machine_->vic().pal() ? window_.width * 1666 / 1000 : window_.width * 3 / 2;
    return {picture_.data(), window_.width, window_.height, window_.width, vw, window_.height, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    const auto& vic = machine_->vic();
    return Rational{machine_->cpu_hz(),
                    static_cast<std::uint64_t>(vic.cycles_per_line()) * static_cast<std::uint64_t>(vic.nominal_lines())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const bool pal = machine_->vic().pal();
    auto display = s.get_string("display");
    if (display == "Auto") {
      display = "TV";
    }
    clean_ = s.get_string("signal") == "Clean";
    devices::TvDecoder::Params p;
    p.standard = pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
    // two samples a VIC pixel: the subcarrier against them is 1/2 on PAL (the 6561's dot clock is the subcarrier),
    // 7/16 on NTSC (the 6560's is 8/7 of it)
    p.subcarrier_num = pal ? 1 : 7;
    p.subcarrier_den = pal ? 2 : 16;
    p.pixel_hz = 8.0 * machine_->cpu_hz();
    p.input = devices::TvDecoder::Input::Composite;
    const bool tv = display == "TV";
    p.luma_hz = tv ? 3'000'000.0 : 4'000'000.0;
    p.chroma_hz = tv ? 800'000.0 : 1'000'000.0;
    p.aperture = tv ? 0.0f : 0.3f;
    p.delay_line = pal;
    decoder_.set_params(p);
    if (display != monitor_kind_ || !monitor_) {
      const auto& vic = machine_->vic();
      const auto sync = sync_of(pal);
      devices::CrtMonitor::Profile::Signal sig;
      sig.pixel_hz = static_cast<int>(8 * machine_->cpu_hz());
      sig.line_pixels = 2 * vic.frame_width();
      sig.field_lines = vic.nominal_lines();
      sig.sync_pixels = 2 * sync.hsync_width;
      sig.pal = pal;
      sig.active_start = 2 * (window_.x + vic.frame_width() - sync.hsync_start);
      sig.active_width = 2 * window_.width;
      sig.active_first_line = window_.y - sync.vsync_first;
      sig.active_lines = window_.height;
      using Profile = devices::CrtMonitor::Profile;
      monitor_ = std::make_unique<devices::CrtMonitor>(tv ? Profile::tv(sig) : Profile::c1702(sig));
      monitor_kind_ = display;
    }
    const bool knobs = display == "1702" || display == "1701";
    monitor_->set_h_hold(knobs ? static_cast<int>(s.get_int("h_hold")) : 0);
    monitor_->set_v_hold(knobs ? static_cast<int>(s.get_int("v_hold")) : 0);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("vic20", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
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
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "vic20/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        carts_.sync_state(ar, "vic20/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          load_cartridge();
        }
        disks_.sync_state(ar, "vic20/drive8");
        if (ar.is_reading() && disks_.current() != in_drive_) {
          load_drive();
        }
        if (ar.is_reading() && !autoload_.disk.empty() && !disks_.current()) {
          insert_virtual_disk();
        }
        for (auto& e : disks_.entries()) {
          if (e.value.gcr) {
            e.value.gcr->sync_writes(ar);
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
      case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
      case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
      case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
      case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
      case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
      case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
      case ServiceId::Tracer: return static_cast<Tracer*>(this);
      case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
      case ServiceId::DriveActivity: return machine_->drive() != nullptr ? static_cast<DriveActivity*>(this) : nullptr;
      case ServiceId::DiskInfo: return machine_->drive() != nullptr ? static_cast<DiskInfo*>(this) : nullptr;
      case ServiceId::CartridgeInfo: return static_cast<CartridgeInfo*>(this);
      case ServiceId::SaveRam: return static_cast<SaveRam*>(this);
      default: return nullptr;
    }
  }
  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return ram_domain_.get(); }

  // ---- CartridgeInfo ----
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const auto& cart = machine_->cartridge();
    if (!cart) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart->name().empty() ? std::string("Cartridge") : cart->name();
    r.type = cart->type_name();
    const auto k = cart->rom_bytes() / 1024;
    const std::string size = k >= 1024 ? std::to_string(k / 1024) + "M" : std::to_string(k) + "K";
    if (cart->type() == vic20::CartType::Generic) {
      r.rom = size + ": " + cart->map_text();
    } else {
      const bool flash = cart->type() == vic20::CartType::VicFlashPlugin || cart->type() == vic20::CartType::UltiMem ||
                         cart->type() == vic20::CartType::FinalExpansion;
      r.rom = size + (flash ? " of flash" : "");
    }
    r.ram = cart->ram_text();
    return r;
  }

  // ---- SaveRam: the Mega-Cart's battery RAM, kept between sessions (whichever Mega-Cart is in) ----
  [[nodiscard]] std::string save_ram_name() const override { return "Vic20-MegaCart-nvram"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto& cart = machine_->cartridge();
    if (cart && cart->type() == vic20::CartType::MegaCart) {
      return cart->battery_ram();
    }
    return megacart_nvram_;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    megacart_nvram_.assign(data.begin(), data.end());
    if (auto& cart = machine_->cartridge(); cart && cart->type() == vic20::CartType::MegaCart) {
      cart->load_battery_ram(megacart_nvram_);
    }
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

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
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles, the VIC's line.cycle";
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
  // The VIC-20's I/O is memory-mapped: a "port" write is a write to $9000-$9FFF (the VIC's sound at $900A-$900E).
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

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return vic20::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vic20"}; }

private:
  // The CPU's view of memory, through the bus (reads without side effects; writes reach RAM only).
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<vic20::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m_->poke(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<vic20::Machine>& m_;
  };
  // The VIC's 16 registers as last written (read-only: writing them is the program's business).
  class VicDomain final : public MemoryDomain {
  public:
    explicit VicDomain(const std::unique_ptr<vic20::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "VIC"; }
    [[nodiscard]] std::uint64_t size() const override { return 16; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->vic().peek(static_cast<int>(address & 15));
    }
    void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

  private:
    const std::unique_ptr<vic20::Machine>& m_;
  };

  // ---- the picture ----

  void render() {
    if (!clean_) {
      render_signal();
      return;
    }
    const auto& vic = machine_->vic();
    const std::uint8_t* f = vic.frame();
    const int lines = vic.last_frame_lines();
    for (int y = 0; y < window_.height; ++y) {
      std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(y) * window_.width;
      const int line = window_.y + y;
      if (line >= lines) {
        std::fill(out, out + window_.width, 0xFF000000u);
        continue;
      }
      const std::uint8_t* row = f + static_cast<std::ptrdiff_t>(line) * vic.frame_width() + window_.x;
      for (int x = 0; x < window_.width; ++x) {
        out[x] = palette_[row[x] & 0x0F];
      }
    }
  }

  // The picture through a TV or monitor: each pixel of the whole frame (twice: the decoder takes two samples a
  // VIC pixel) as the VIC's composite signal (its measured luma and chroma, PAL's odd and even lines each their
  // own; black where it blanks), decoded, then drawn by the set's timebases from the chip's sync.
  void render_signal() {
    const auto& vic = machine_->vic();
    const std::uint8_t* f = vic.frame();
    const int h = vic.last_frame_lines();
    const int fw = vic.frame_width();
    const int w = 2 * fw;
    const bool pal = vic.pal();
    const auto sync = sync_of(pal);
    const auto& sig = devices::vic6560_signals(vic.chip());
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    sig_y_.resize(size);
    sig_u_.resize(size);
    sig_v_.resize(size);
    std::array<std::array<float, 3>, 16> odd{}, even{};
    for (std::size_t i = 0; i < 16; ++i) {
      for (int t = 0; t < 2; ++t) {
        const auto& s = pal ? (t == 0 ? sig.odd[i] : sig.even[i]) : sig.mean[i];
        const double a = s.angle * 3.14159265358979323846 / 180.0;
        auto& dst = t == 0 ? odd[i] : even[i];
        dst = {s.luma, static_cast<float>(s.saturation * std::cos(a)), static_cast<float>(s.saturation * std::sin(a))};
      }
    }
    // the blanking: outside the visible part of the line, and the frame's first lines
    const int blank_left = window_.x - 8, blank_right = window_.x + window_.width + 8;
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = f + static_cast<std::ptrdiff_t>(y) * fw;
      const auto& table = (y & 1) != 0 ? odd : even;
      const auto base = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      const bool blank_line = y < window_.y - 4;
      const int from = blank_line ? fw : std::clamp(blank_left, 0, fw), to = blank_line ? fw : std::clamp(blank_right, from, fw);
      for (auto* part : {&sig_y_, &sig_u_, &sig_v_}) {
        const auto line = part->begin() + static_cast<std::ptrdiff_t>(base);
        std::fill(line, line + 2 * from, 0.0f);
        std::fill(line + 2 * to, line + w, 0.0f);
      }
      for (int x = from; x < to; ++x) {
        const auto i = base + static_cast<std::size_t>(2 * x);
        const auto& c = table[row[x] & 0x0F];
        sig_y_[i] = sig_y_[i + 1] = c[0];
        sig_u_[i] = sig_u_[i + 1] = c[1];
        sig_v_[i] = sig_v_[i + 1] = c[2];
      }
    }
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(w * ratio, 1.0);
    const double per_frame = std::fmod(per_line * h, 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoded_.resize(size);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, false, decoded_.data(), w);
    auto& mon = *monitor_;
    const int hs0 = 2 * sync.hsync_start, hs1 = 2 * (sync.hsync_start + sync.hsync_width);
    const int broad1 = 2 * (sync.hsync_start + fw - sync.hsync_width);
    for (int y = 0; y < h; ++y) {
      const bool broad = y >= sync.vsync_first && y < sync.vsync_first + 3;
      const std::uint32_t* src = decoded_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      if (!broad) {
        const int start = std::min(hs0, w), end = std::clamp(hs1, start, w);
        mon.video_run(src, start, true);
        for (int x = start; x < end; ++x) {
          mon.video_clock(src[x], true, false, true);
        }
        mon.video_run(src + end, w - end, true);
        continue;
      }
      for (int x = 0; x < w; ++x) {
        // a broad pulse: low for the line but its last 4.7 us
        const int at = x >= hs0 ? x - hs0 : x + w - hs0;
        mon.video_clock(src[x], at < broad1 - hs0, true, true);
      }
    }
    mon.end_frame();
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == cart_slot_) {
      (void)vic20::Cartridge::from_image(image, name);  // (throws for an image that isn't one)
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index =
          carts_.add(std::move(name), hash, std::make_shared<std::vector<std::uint8_t>>(std::move(image)));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == drive_slot_) {
      DiskImage disk;
      try {
        if (!devices::is_g64(image) && !devices::is_d64(image)) {
          throw std::runtime_error(name + " is not a disk image the 1541 reads (D64, G64)");
        }
        disk.gcr = std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image));
        disk.format = devices::is_g64(image) ? "g64" : "d64";
        disk.first_load = first_file_address(image);
      } catch (const devices::GcrFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto first_load = disk.first_load;
      const auto index = disks_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(disk));
      if (!disks_.current()) {
        select(slot, index);
        if (autostart_ && autoload_.phase == 0) {
          autoload_ = {};
          autoload_.phase = kAutoTypeLoad;
          autoload_.machine_code = first_load && !vic20::is_basic_start(*first_load);
        }
      }
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto hz = machine_->cpu_hz();
    auto blocks = devices::c64_tape_blocks(vic20::tape_pulses(image, name, hz), hz);
    if (vic20::is_program_file(image, name) && program_load_ != "Tape") {
      autoload_ = {};
      autoload_.files = vic20::program_files(image, name);
      if (program_load_ == "Disk" && machine_->drive() != nullptr) {
        autoload_.disk = vic20::program_disk(autoload_.files);
        insert_virtual_disk();
        autoload_.phase = kAutoTypeLoad;
        autoload_.machine_code = !vic20::is_basic_start(autoload_.files.front().load);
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
  // A zip of a cartridge's parts (each at its own address) is one cartridge.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (slot != cart_slot_) {
      return std::nullopt;
    }
    auto crt = vic20::Cartridge::merge_parts(files);
    if (crt.empty()) {
      return std::nullopt;
    }
    return crt;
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
  // a recorded tape (a VIC-20 TAP at the machine's clock), or a disk written to
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{vic_tap(machine_->deck.blocks()), "tap"};
    }
    if (slot == cart_slot_) {
      // a flash cartridge written to (a Final Expansion 3's, a Vic Flash Plugin's or an UltiMem's programs saved to
      // it): its flash as it now stands, a raw image as it went in
      const auto& cart = machine_->cartridge();
      if (carts_.current() != index || !cart || !cart->flash_written()) {
        return std::nullopt;
      }
      return Written{cart->flash_image(), "bin"};
    }
    if (slot != drive_slot_ || index >= disks_.entries().size()) {
      return std::nullopt;
    }
    const auto& d = disks_.entries()[index].value;
    if (d.gcr && d.gcr->dirty) {
      if (d.format == "d64" && devices::sectors_all_read(*d.gcr)) {
        return Written{devices::to_d64(*d.gcr), "d64"};
      }
      return Written{devices::to_g64(*d.gcr), "g64", d.format == "d64", d.format == "d64" ? "saved with its tracks as they are: it has sectors a D64 file can't hold" : ""};
    }
    return std::nullopt;
  }
  // A TAP of the deck's blocks, marked as the VIC-20's (platform 1) at its video standard.
  [[nodiscard]] std::vector<std::uint8_t> vic_tap(const std::vector<devices::TapeBlock>& blocks) const {
    auto tap = devices::write_c64_tap(blocks, machine_->cpu_hz());
    if (tap.size() >= 20) {
      tap[13] = 1;
      tap[14] = machine_->vic().pal() ? 0 : 1;
    }
    return tap;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    if (e == nullptr || !e->value.gcr) {
      return std::nullopt;
    }
    return e->value.gcr->write_protected;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    if (e == nullptr || !e->value.gcr) {
      return false;
    }
    e->value.gcr->write_protected = on;
    return true;
  }
  void load_cartridge() {
    in_port_ = carts_.current();
    if (const auto* e = carts_.current_entry()) {
      if (auto& old = machine_->cartridge(); old && old->type() == vic20::CartType::MegaCart) {
        megacart_nvram_ = old->battery_ram();  // (kept for the next Mega-Cart, and the session's end)
      }
      auto cart = vic20::Cartridge::from_image(*e->value, e->name, machine_->cpu_hz());
      if (cart.type() == vic20::CartType::MegaCart) {
        cart.load_battery_ram(megacart_nvram_);
      }
      machine_->insert_cartridge(std::move(cart));
    } else if (machine_->cartridge()) {
      if (machine_->cartridge()->type() == vic20::CartType::MegaCart) {
        megacart_nvram_ = machine_->cartridge()->battery_ram();
      }
      machine_->eject_cartridge();
    }
  }
  void load_drive() {
    in_drive_ = disks_.current();
    auto* d = machine_->drive();
    if (d == nullptr) {
      return;
    }
    const auto* e = disks_.current_entry();
    if (e != nullptr && e->value.gcr) {
      d->insert(e->value.gcr);
    } else {
      d->eject();
    }
  }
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
  // The first file's load address on a D64 (its directory's first entry's first block), if it can be read.
  [[nodiscard]] static std::optional<std::uint16_t> first_file_address(std::span<const std::uint8_t> image) {
    if (!devices::is_d64(image) || image.size() < 683 * 256) {
      return std::nullopt;
    }
    const auto offset = [](int track, int sector) {
      std::size_t n = 0;
      for (int t = 1; t < track; ++t) {
        n += static_cast<std::size_t>(devices::gcr_sectors(t));
      }
      return (n + static_cast<std::size_t>(sector)) * 256;
    };
    const std::size_t dir = offset(18, 1);
    for (int e = 0; e < 8; ++e) {
      const std::uint8_t* entry = image.data() + dir + static_cast<std::size_t>(e) * 32;
      if ((entry[2] & 0x07) == 2 && entry[3] >= 1 && entry[3] <= 35) {
        const std::size_t at = offset(entry[3], entry[4]);
        if (at + 4 <= image.size()) {
          return static_cast<std::uint16_t>(image[at + 2] | image[at + 3] << 8);
        }
        return std::nullopt;
      }
    }
    return std::nullopt;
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
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override { return BlankTape{vic_tap({}), "tap"}; }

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
      d.length_seconds =
          static_cast<double>(deck.block_start_tstates(static_cast<int>(i) + 1)) / 3'500'000.0 - d.start_seconds;
      if (b.type == devices::TapeBlockType::Pause) {
        d.type = "Pause";
        d.title = "Pause, " + std::to_string(b.pause_ms) + " ms";
      } else if (b.type == devices::TapeBlockType::C64RomData) {
        d.type = "Standard (KERNAL) data";
        if (const auto h = cbm::header(b.data)) {
          static constexpr const char* kTypes[] = {"", "BASIC program", "", "Program", "Data file header", "End of tape"};
          d.title = "Header: " + h->name;
          d.fields.emplace_back("File type", kTypes[static_cast<int>(h->type) % 6]);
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

  // ---- quick loading and autostart ----

  static constexpr int kAutoInject = 1;       // put the first file in memory once BASIC is ready
  static constexpr int kAutoTypeLoad = 2;     // type LOAD"*",8 once BASIC is ready (a disk is in drive 8)
  static constexpr int kAutoTypeRun = 3;      // type RUN once the LOAD has finished
  static constexpr int kAutoTypeTapeLoad = 4; // type LOAD and press PLAY once BASIC is ready
  struct AutoLoad {
    int phase = 0;
    int row = 0;
    bool machine_code = false;  // the file loads at its own address (LOAD"*",8,1)
    std::vector<vic20::ProgramFile> files;
    std::vector<std::uint8_t> disk;
    std::vector<std::uint8_t> keys;
  };

  void insert_virtual_disk() {
    if (auto* d = machine_->drive()) {
      d->insert(std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(autoload_.disk)));
    }
  }

  // BASIC waiting for a line: "READY." on the row above the cursor (the screen at $0288's page, 22 a row), and
  // nothing typed waiting.
  [[nodiscard]] bool basic_ready() const {
    const auto& ram = machine_->ram();
    const int row = ram[0xD6];
    if (ram[0xC6] != 0 || row < 1 || row > 22) {
      return false;
    }
    static constexpr std::uint8_t kReady[] = {18, 5, 1, 4, 25, 46};
    const std::size_t at = static_cast<std::size_t>(ram[0x0288]) * 256 + static_cast<std::size_t>(row - 1) * 22;
    if (at + 6 > ram.size()) {
      return false;
    }
    return std::equal(std::begin(kReady), std::end(kReady), ram.begin() + static_cast<std::ptrdiff_t>(at));
  }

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

  // A BASIC program put where this machine's BASIC starts (as LOAD moves one), its lines linked again.
  void inject(const vic20::ProgramFile& f) {
    auto& ram = machine_->ram();
    const bool basic = vic20::is_basic_start(f.load);
    const auto txttab = static_cast<std::uint16_t>(ram[0x2B] | ram[0x2C] << 8);
    const std::uint16_t at = basic ? txttab : f.load;
    const std::size_t n = std::min<std::size_t>(f.data.size(), 0x10000 - static_cast<std::size_t>(at));
    for (std::size_t i = 0; i < n; ++i) {
      machine_->poke(static_cast<std::uint16_t>(at + i), f.data[i]);
    }
    const auto end = static_cast<std::uint16_t>(at + n);
    ram[0xAE] = static_cast<std::uint8_t>(end);
    ram[0xAF] = static_cast<std::uint8_t>(end >> 8);
    if (basic) {
      // the lines' links: each line's first two bytes point to the next (BASIC's LINKPRG)
      std::uint16_t line = at;
      while (line + 4 < end && (ram[line] != 0 || ram[line + 1u] != 0)) {
        std::uint16_t p = static_cast<std::uint16_t>(line + 4);
        while (p < end && ram[p] != 0) {
          ++p;
        }
        const auto next = static_cast<std::uint16_t>(p + 1);
        ram[line] = static_cast<std::uint8_t>(next);
        ram[line + 1u] = static_cast<std::uint8_t>(next >> 8);
        line = next;
      }
      for (const int ptr : {0x2D, 0x2F, 0x31}) {
        ram[static_cast<std::size_t>(ptr)] = static_cast<std::uint8_t>(end);
        ram[static_cast<std::size_t>(ptr + 1)] = static_cast<std::uint8_t>(end >> 8);
      }
    }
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
      const auto& f = autoload_.files.front();
      inject(f);
      if (vic20::is_basic_start(f.load)) {
        type_keys("RUN\r");
      }
      autoload_.phase = 0;
      autoload_.files.clear();
    } else if (autoload_.phase == kAutoTypeTapeLoad) {
      autoload_.row = ram[0xD6];
      type_keys("LOAD\r");
      machine_->tape_press_play();
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeLoad) {
      // (the VIC-20 is at READY. before the 1541 has finished its own start: its DOS tests its RAM and ROM for
      // about two and a half seconds, and a LOAD sent before then hangs at SEARCHING)
      if (machine_->cycles_since_reset() < 3ULL * machine_->cpu_hz()) {
        return;
      }
      autoload_.row = ram[0xD6];
      type_keys(autoload_.machine_code ? "LOAD\"*\",8,1\r" : "LOAD\"*\",8\r");
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeRun && ram[0xD6] > autoload_.row + 1) {
      type_keys("RUN\r");
      autoload_.phase = 0;
      autoload_.files.clear();
    }
  }

  // ---- DriveLight, DiskInfo, DriveActivity ----

  [[nodiscard]] bool disk_led() const { return machine_->drive() != nullptr && machine_->drive()->led(); }
  [[nodiscard]] bool light_on() const override {
    return disk_led() || (machine_->tape_motor() && machine_->deck.playing());
  }
  [[nodiscard]] std::string light_label() const override { return disk_led() ? "Disk" : "Tape"; }

  [[nodiscard]] int disk_drives() const override { return machine_->drive() != nullptr ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int /*drive*/) const override {
    const auto* d = machine_->drive();
    return d != nullptr ? DiskInfo::Live{d->half_track() / 2, d->motor()} : DiskInfo::Live{};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int /*drive*/) const override {
    const auto* d = machine_->drive();
    const devices::GcrDisk* disk = d != nullptr ? d->disk().get() : nullptr;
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
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (const auto* d = machine_->drive()) {
      DriveActivity::Drive a;
      a.kind = "1541";
      a.motor = d->motor();
      a.disk = d->disk() != nullptr;
      a.steps = steps_total_;
      a.bumps = bumps_total_;
      a.step_ms = 12;
      out.push_back(a);
    }
    return out;
  }

  // ---- the controller ----

  void build_controller() {
    for (const char* d : {"Up", "Down", "Left", "Right", "Button"}) {
      joy_.push_back(controller_def_.add_button(std::string("P1 ") + d, "Joystick"));
    }
    for (const auto& k : vic20::kKeys) {
      key_buttons_.push_back(controller_def_.add_button(k.control, "Keyboard"));
    }
    btn_prev_disk_ = controller_def_.add_button("Previous Disk", "Disk");
    btn_next_disk_ = controller_def_.add_button("Next Disk", "Disk");
    btn_power_ = controller_def_.add_button("Power", "Power");
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
    if (port_ == "Paddles") {
      paddle_x_ = controller_def_.add_axis("P1 Paddle X", {0, 255, 128}, "Paddles");
      paddle_y_ = controller_def_.add_axis("P1 Paddle Y", {0, 255, 128}, "Paddles");
      paddle_fire_x_ = controller_def_.add_button("P1 Paddle X Fire", "Paddles");
      paddle_fire_y_ = controller_def_.add_button("P1 Paddle Y Fire", "Paddles");
    } else if (port_ == "LightPen") {
      pen_x_ = controller_def_.add_axis("Pen X", {0, kPenAxisMax, kPenAxisMax / 2}, "Light Pen");
      pen_y_ = controller_def_.add_axis("Pen Y", {0, kPenAxisMax, kPenAxisMax / 2}, "Light Pen");
      pen_button_ = controller_def_.add_button("Pen On Screen", "Light Pen");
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
        case 3: m.tape_press_record(); break;
        case 4:
        case 5:
          if (const auto n = tapes_.neighbour(t == 4)) {
            select(tape_slot_, *n);
          }
          break;
        case 6: m.deck.skip_block(true); break;
        case 7: m.deck.skip_block(false); break;
        default: break;
      }
    }
    // the disk queue's buttons
    for (int b = 0; b < 2; ++b) {
      const bool down = input.pressed(b == 0 ? btn_prev_disk_ : btn_next_disk_);
      const bool fresh = down && !held_[2 + kTapeControls.size() + static_cast<std::size_t>(b)];
      held_[2 + kTapeControls.size() + static_cast<std::size_t>(b)] = down;
      if (fresh && drive_slot_ != ~std::size_t{0}) {
        if (const auto n = disks_.neighbour(b == 1)) {
          select(drive_slot_, *n);
        }
      }
    }
    m.clear_keys();
    m.set_shift_lock(false);
    m.set_restore(false);
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      if (!input.pressed(key_buttons_[i])) {
        continue;
      }
      const auto& k = vic20::kKeys[i];
      if (k.row == vic20::kRestore) {
        m.set_restore(true);
      } else if (k.row == vic20::kShiftLock) {
        m.set_shift_lock(true);
      } else {
        m.set_key(k.column, k.row, true);
      }
    }
    std::uint8_t bits = 0;
    for (std::size_t i = 0; i < joy_.size(); ++i) {
      if (input.pressed(joy_[i])) {
        bits = static_cast<std::uint8_t>(bits | (1 << i));
      }
    }
    if (port_ == "Paddles") {
      // a knob turned right counts lower (VICE's paddles): the pointer's right edge is 0; their buttons are the
      // joystick's left (X) and right (Y) lines
      const auto pot = [&](std::size_t axis) {
        return static_cast<std::uint8_t>(255 - std::clamp(input.axis(axis), 0, 255));
      };
      m.set_paddles(pot(paddle_x_), pot(paddle_y_));
      bits = static_cast<std::uint8_t>((input.pressed(paddle_fire_x_) ? 0x04 : 0) | (input.pressed(paddle_fire_y_) ? 0x08 : 0));
    } else if (port_ == "LightPen") {
      if (input.pressed(pen_button_)) {
        const int x = window_.x + input.axis(pen_x_) * window_.width / (kPenAxisMax + 1);
        const int y = window_.y + input.axis(pen_y_) * window_.height / (kPenAxisMax + 1);
        m.set_light_pen(std::pair{x, y});
      } else {
        m.set_light_pen(std::nullopt);
      }
    }
    m.set_joystick(bits);
  }

  ControllerDefinition controller_def_;
  std::unique_ptr<vic20::Machine> machine_;
  std::array<std::uint32_t, 16> palette_{};
  Window window_{};
  devices::TvDecoder decoder_;
  std::unique_ptr<devices::CrtMonitor> monitor_;
  std::string monitor_kind_;
  std::vector<std::uint32_t> decoded_;
  bool clean_ = false;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> picture_;
  std::vector<std::int16_t> audio_;
  // the output stage's RC low-pass at 48 kHz: dt / (dt + RC), RC = 100 us
  static constexpr float kLowpassBeta = (1.0f / 48000.0f) / (1.0f / 48000.0f + 1e-4f);
  std::array<float, 2> lowpass_{};
  FrameCounters counters_;
  std::vector<std::size_t> joy_;
  std::string port_;
  std::size_t paddle_x_ = 0, paddle_y_ = 0, paddle_fire_x_ = 0, paddle_fire_y_ = 0;
  std::size_t pen_x_ = 0, pen_y_ = 0, pen_button_ = 0;
  std::vector<std::size_t> key_buttons_;
  std::size_t btn_prev_disk_ = 0, btn_next_disk_ = 0, btn_power_ = 0, btn_reset_ = 0;
  std::array<bool, 4 + kTapeControls.size()> held_{};
  std::vector<std::size_t> tape_buttons_;
  static constexpr std::size_t tape_slot_ = 0;
  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"tap", "prg", "t64", "p00"}}};
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::size_t drive_slot_ = ~std::size_t{0};
  struct DiskImage {
    std::shared_ptr<devices::GcrDisk> gcr;
    std::string format;
    std::optional<std::uint16_t> first_load;
  };
  emu::MediaQueue<DiskImage> disks_;
  std::string program_load_ = "Inject";
  bool autostart_ = true;
  AutoLoad autoload_;
  std::optional<std::size_t> in_drive_;
  std::uint64_t steps_total_ = 0, bumps_total_ = 0;
  std::size_t cart_slot_ = ~std::size_t{0};
  emu::MediaQueue<std::shared_ptr<std::vector<std::uint8_t>>> carts_;
  std::optional<std::size_t> in_port_;
  std::vector<std::uint8_t> megacart_nvram_;  // the Mega-Cart's battery RAM between sessions (empty: a fresh battery)
  std::unique_ptr<ByteSpanDomain> ram_domain_, colour_domain_, debug_domain_;
  std::unique_ptr<MemoryDomain> bus_domain_, vic_domain_;
  std::vector<MemoryDomain*> domains_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
};

class Vic20Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"vic-pal", "VIC-20 (PAL)", "The VIC-20 as sold in Europe, unexpanded.", {{"model", s("VicPal")}}},
        {"vic-ntsc", "VIC-20 (NTSC)", "The VIC-20 as sold in America, unexpanded.", {{"model", s("VicNtsc")}}},
        {"vic1001", "VIC-1001", "The Japanese VIC-1001.", {{"model", s("Vic1001")}}},
        {"vic-3k",
         "VIC-20 with 3K",
         "A PAL VIC-20 with a 3K expansion.",
         {{"model", s("VicPal")}, {"memory", s("3K")}}},
        {"vic-8k",
         "VIC-20 with 8K",
         "A PAL VIC-20 with an 8K expansion.",
         {{"model", s("VicPal")}, {"memory", s("8K")}}},
        {"vic-35k",
         "VIC-20 fully expanded",
         "A PAL VIC-20 with every expansion block (35K).",
         {{"model", s("VicPal")}, {"memory", s("35K")}}},
        {"vic-superexpander",
         "VIC-20 with the Super Expander",
         "A PAL VIC-20 with Commodore's Super Expander cartridge.",
         {{"model", s("VicPal")}, {"memory", s("SuperExpander")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vic20", "VIC20", "Commodore VIC-20", "Commodore VIC-20", "Vitrine contributors",
                                "The VIC-20, PAL and NTSC, and Japan's VIC-1001, with the memory expansions.",
                                "Commodore", 1980};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502A, 1.108 MHz", "MOS VIC 6561", "MOS VIC 6561", "5K", "cassette, 5.25-inch disk, cartridge"},
        {"VicNtsc|Vic1001", "MOS 6502A, 1.023 MHz", "MOS VIC 6560", "MOS VIC 6560", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vic20.kernal.pal", "KERNAL (PAL)", false,
         {{"ce0137ed69f003a299f43538fa9eee27898e621e", 8192, "KERNAL 901486-07 (PAL)", S::Ideal}}},
        {"vic20.kernal.ntsc", "KERNAL (NTSC)", false,
         {{"06de7ec017a5e78bd6746d89c2ecebb646efeb19", 8192, "KERNAL 901486-06 (NTSC)", S::Ideal}}},
        {"vic20.kernal.vic1001", "VIC-1001 KERNAL", false,
         {{"c9ead45e6674d1042ca6199160e8583c23aeac22", 8192, "KERNAL 901486-02 (VIC-1001)", S::Ideal},
          {"cb3e2f6e661ea7f567977751846ce9ad524651a3", 8192, "KERNAL NEC P22081-206 (VIC-1001)", S::Acceptable}}},
        {"vic20.basic", "BASIC V2", false,
         {{"587d1e90950675ab6b12d91248a3f0d640d02e8d", 8192, "BASIC 901486-01", S::Ideal}}},
        {"vic20.chargen", "Character ROM", false,
         {{"4fd85ab6647ee2ac7ba40f729323f2472d35b9b4", 4096, "Character ROM 901460-03", S::Ideal}}},
        {"vic20.chargen.vic1001", "VIC-1001 character ROM", false,
         {{"dae61ac03065aa2904af5c123ce821855898c555", 4096, "Character ROM 901460-02 (VIC-1001)", S::Ideal},
          {"f403f0b0ce5922bd61bbd768bdd6f0b38e648c9f", 4096, "Character ROM NEC P22101-207 (VIC-1001)", S::Acceptable}}},
        {"vic20.superexpander", "Super Expander ROM", false,
         {{"aa92ac00a945d8496d7f2bf1c869736ee840d7c5", 4096, "Super Expander VIC-1211A (4K at $A000)", S::Ideal}}},
        {"vic20.1541ii", "1541-II DOS ROM", false,
         {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", 16384, "1541-II DOS 251968-03", S::Ideal}}},
        {"vic20.1541.c000", "1541 DOS ROM ($C000)", false,
         {{"8e0547430135ba462525c224e76356bd3d430f11", 8192, "1541 DOS 325302-01", S::Ideal}}},
        {"vic20.1541.e000", "1541 DOS ROM ($E000)", false,
         {{"f5d60777440829e46dc91285e662ba072acd2d8b", 8192, "1541 DOS 901229-05", S::Ideal},
          {"03d17bd745066f1ead801c5183ac1d3af7809744", 8192, "1541 DOS 901229-03", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Vic20Core>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the VIC-20's keys sit, by position, on a UK PC keyboard (the C64's: the same keyboard); F1-F7 are left
    // to the on-screen keyboard and remapping (the host's hotkeys use the F-keys)
    std::map<std::string, std::string> b{
        {"Key Left Arrow", "`"},          {"Key Plus", "-"},              {"Key Minus", "="},
        {"Key Pound", "\\"},              {"Key Clear/Home", "Home"},     {"Key Insert/Delete", "Backspace"},
        {"Key Control", "Tab"},           {"Key At", "["},                {"Key Asterisk", "]"},
        {"Key Up Arrow", "Delete"},       {"Key Restore", "Page Up"},     {"Key Run/Stop", "Escape"},
        {"Key Lck", "CapsLock"},          {"Key Colon", ";"},             {"Key Semicolon", "'"},
        {"Key Equal", "#"},               {"Key Return", "Return"},       {"Key Commodore", "Left Ctrl"},
        {"Key Left Shift", "Left Shift"}, {"Key Right Shift", "Right Shift"},
        {"Key Comma", ","},               {"Key Period", "."},            {"Key Slash", "/"},
        {"Key Cursor Up/Down", "Down"},   {"Key Cursor Left/Right", "Right"},
        {"Key Space", "Space"},
        {"P1 Button", "Pad1 A"},
        {"P1 Paddle X Fire", "Mouse Left"}, {"P1 Paddle Y Fire", "Mouse Right"},
        {"Pen On Screen", "Mouse Left"},
    };
    b["P1 Up"] = "Pad1 Up, Pad1 LStickUp";
    b["P1 Down"] = "Pad1 Down, Pad1 LStickDown";
    b["P1 Left"] = "Pad1 Left, Pad1 LStickLeft";
    b["P1 Right"] = "Pad1 Right, Pad1 LStickRight";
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

const emu::CoreFactory& vic20_factory() {
  static const Vic20Factory factory;
  return factory;
}

} // namespace vitrine::cores
