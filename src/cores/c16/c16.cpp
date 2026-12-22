// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Commodore 16, C116 and Plus/4 (see docs/c16.md). The machine is in machine.h; this is the core around it:
// settings, the controller, the firmware, the media and the services.

#include "cores/c16/c16.h"

#include "common/hash.h"
#include "cores/c16/keyboard.h"
#include "cores/c16/machine.h"
#include "cores/c16/tape_media.h"
#include "cores/c64/program_disk.h"
#include "cores/c64/tape_media.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/ted7360/ted7360_palette.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using c16::Model;

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Get Tape Status"};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The C16 (1984) has 16K and the TED for video and sound; the C116 is the same board in a "
               "small case with rubber keys; the Plus/4 has 64K, the 3-plus-1 software in ROM (a word processor, a "
               "spreadsheet, a database and graphs: F1 at the power-on screen, or SYS 1525) and a serial port. Many "
               "C16s were given a 64K expansion, which the larger games need. The C232 is the Plus/4's 32K "
               "prototype. NTSC machines run at 60 Hz.",
               "Plus4",
               {{"C16", "C16 (PAL)"},
                {"C16Ntsc", "C16 (NTSC)"},
                {"C116", "C116 (PAL)"},
                {"C16_64K", "C16 with 64K (PAL)"},
                {"Plus4", "Plus/4 (PAL)"},
                {"Plus4Ntsc", "Plus/4 (NTSC)"},
                {"C232", "C232 (NTSC prototype)"}});
    s.add_enum("drive", "Disk drive",
               "A disk drive on the serial bus as device 8, emulated in full (its own 6502, its DOS ROM and its "
               "mechanism): the 1541 or 1541-II on the serial bus, or the 1551 on its parallel cable (the Plus/4's own "
               "drive, much faster), each with D64 and G64 disks; or none. Automatic: a 1541-II, else a 1541, "
               "when its ROM is found (Commodore's: see the firmware manager).",
               "Auto", {{"Auto", "Automatic"}, {"1541", "Commodore 1541"}, {"1541II", "Commodore 1541-II"},
                {"1551", "Commodore 1551 (parallel)"}, {"None", "None"}});
    s.add_enum("program_load", "Program files",
               "How a program file (PRG or P00) in the tape slot loads: put in memory at once, as LOAD would leave it, "
               "then RUN; or from a disk made for it in drive 8, loaded with LOAD\"*\",8,1 and RUN. Tapes (TAP) and "
               "disks always load as the machine loads them.",
               "Inject", {{"Inject", "Put in memory"}, {"Disk", "From a disk"}});
    s.add_bool("autostart", "Start media when inserted",
               "A disk or tape put in while BASIC waits at READY. starts itself: DLOAD\"*\" (LOAD\"*\",8,1) for a disk, "
               "LOAD with PLAY pressed for a tape, then RUN once it has loaded. The machine still loads it; only the "
               "typing is done for you.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "The KERNAL's own tape routines run at once, outside the CPU, and the tape moves on by the time they would "
               "have taken: LOAD from tape in a fraction of the time, the bytes the same. A game's own loader runs as "
               "ever. It changes emulation, so movies and states record it.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the serial bus as device 4 (an MPS-801 or 803): what is sent to it (OPEN 4,4: PRINT#4) is "
               "written to a file, as the bytes sent. A sync setting: the printer answers on the bus.",
               false);
    s.add_bool("debug_register", "Test bench register",
               "VICE's test bench register: a program's write to $FDCF is its result (shown in the Debug memory domain). For "
               "running test programs; nothing is there on a real machine.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The TED's sound and the tape's.", 75, 0, 100);
    s.add_enum("display", "Monitor or TV",
               "What the machine is plugged into, and how the picture is drawn: a TV through the modulator (as most "
               "were), the Commodore 1702 monitor (its luma and chroma inputs), the 1084S, or clean (the TED's colours "
               "as measured, no monitor).",
               "TV", {{"TV", "TV through the modulator"}, {"1702", "Commodore 1702"}, {"1084S", "Commodore 1084S"},
                      {"Clean", "Clean (no monitor)"}});
    s.add_enum("palette", "Colours (clean)",
               "The colours of the clean picture: the TED's signal as measured (plus4emu's), Colodore's measured PAL "
               "colours, or YAPE's (both as VICE has them). A monitor or TV decodes the signal itself.",
               "Measured", {{"Measured", "Measured (plus4emu)"}, {"Colodore", "Colodore"}, {"Yape", "YAPE"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "C16Ntsc") return Model::C16Ntsc;
  if (v == "C116") return Model::C116;
  if (v == "C16_64K") return Model::C16_64K;
  if (v == "Plus4") return Model::Plus4;
  if (v == "Plus4Ntsc") return Model::Plus4Ntsc;
  if (v == "C232") return Model::C232;
  return Model::C16;
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e;
}

// The picture the clean output shows: the television's visible lines (after the vertical blanking's 15 lines from
// the sync, to its start) and the line from the end of the horizontal blanking to its start (TED columns 106 to 88:
// 384 pixels, 32 of border either side of the 320).
constexpr int kVisibleX = 16 * 4, kVisibleWidth = 96 * 4;
constexpr int kVisibleTop = 15;

class C16Core final : public Core,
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
                      private emu::Printer {
public:
  explicit C16Core(const CoreCreateParams& params) : controller_def_("Commodore 16 Controller") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    const auto get = [&](std::string_view id) { return params.firmware ? params.firmware(id) : std::nullopt; };
    const auto need = [&](std::string_view id, const char* what) {
      auto rom = get(id);
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    base_.model = model_;
    base_.ram_kb = c16::ram_kb(model_);
    base_.basic = need("c16.basic", "BASIC 3.5 ROM");
    base_.kernal = c16::is_ntsc(model_) ? need("c16.kernal.ntsc", "NTSC KERNAL ROM") : need("c16.kernal", "PAL KERNAL ROM");
    if (c16::is_plus4(model_)) {
      // the 3-plus-1 software (the Plus/4 boots without it, its F1 key and SYS 1525 then reach nothing)
      if (auto lo = get("c16.3plus1.lo"), hi = get("c16.3plus1.hi"); lo && hi) {
        base_.function_lo = std::move(*lo);
        base_.function_hi = std::move(*hi);
      }
    }
    const auto drive = sync.get_string("drive");
    if (drive == "1541") {
      if (auto rom = get("c16.1541")) {
        base_.drive_rom = std::move(*rom);
      } else if (auto ii = get("c16.1541ii")) {
        base_.drive_rom = std::move(*ii);
      } else {
        throw std::runtime_error("The 1541's DOS ROM is missing (c16.1541 or c16.1541ii): see the firmware manager, or "
                                 "choose no disk drive.");
      }
    } else if (drive == "1551") {
      base_.drive1551_rom = need("c16.1551", "1551 DOS ROM");
    } else if (drive == "1541II") {
      base_.drive_rom = need("c16.1541ii", "1541-II DOS ROM");
    } else if (drive == "Auto") {
      if (auto ii = get("c16.1541ii")) {
        base_.drive_rom = std::move(*ii);
      } else if (auto rom = get("c16.1541")) {
        base_.drive_rom = std::move(*rom);
      }
    }
    base_.accelerate_loaders = sync.get_bool("accelerate_loaders");
    base_.debug_register = sync.get_bool("debug_register");
    base_.printer = sync.get_bool("printer");
    program_load_ = sync.get_string("program_load");
    autostart_ = sync.get_bool("autostart");
    machine_ = std::make_unique<c16::Machine>(base_);
    build_controller();
    media_slots_.push_back({"tape", "Tape", {"tap", "wav", "csw", "wv", "prg", "p00"}});
    if (static_cast<bool>(gcr_drive())) {
      drive_slot_ = media_slots_.size();
      media_slots_.push_back({"drive8", "Drive 8", {"d64", "g64"}});
    }
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"bin", "rom", "crt"}});
    picture_.assign(static_cast<std::size_t>(kVisibleWidth) * c16::Ted::kFrameRows, 0xFF000000u);
    audio_.reserve(8192);
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.execute_frame();
    ++uptime_;
    if (autoload_.phase != 0 || !autoload_.keys.empty()) {
      service_autoload();
    }
    if (auto d = gcr_drive()) {
      steps_total_ += static_cast<std::uint64_t>(std::abs(d->take_steps()));
      if (d->take_bump()) {
        ++bumps_total_;
        ++steps_total_;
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
    if (monitor_) {
      const auto& mon = *monitor_;
      return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
    }
    // pixel aspect: the TED's dot clock (PAL 7.09 MHz, NTSC 7.16 MHz) against square pixels (PAL 7.375 MHz, NTSC
    // 6.136 MHz)
    const int h = visible_rows();
    const int vw = ntsc() ? kVisibleWidth * 6136 / 7159 : kVisibleWidth * 7375 / 7094;
    return {picture_.data(), kVisibleWidth, h, kVisibleWidth, vw, h, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    // the double clock over the frame: PAL 17734475 / 10 over 114 x 312, NTSC 14318180 / 8 over 114 x 262
    return ntsc() ? Rational{14'318'180, 8ULL * 114 * 262} : Rational{17'734'475, 10ULL * 114 * 312};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    const auto& display = s.get_string("display");
    const auto& colours = s.get_string("palette");
    palette_ = devices::ted_rgb_palette(ntsc(), colours == "Colodore" ? devices::TedPalette::Colodore
                                                : colours == "Yape"   ? devices::TedPalette::Yape
                                                                       : devices::TedPalette::Plus4emu);
    if (display == "Clean") {
      monitor_.reset();
      monitor_kind_.clear();
      return;
    }
    devices::TvDecoder::Params p;
    p.standard = ntsc() ? devices::TvDecoder::Standard::Ntsc : devices::TvDecoder::Standard::Pal;
    // the subcarrier against the TED's dot clock (the crystal / 2.5 PAL, / 2 NTSC): PAL 4.43361875 MHz at 7.0938
    // MHz is 5/8; NTSC 3.579545 MHz at 7.15909 MHz is 1/2
    p.subcarrier_num = ntsc() ? 1 : 5;
    p.subcarrier_den = ntsc() ? 2 : 8;
    p.pixel_hz = ntsc() ? 14'318'180.0 / 2.0 : 17'734'475.0 / 2.5;
    const bool tv = display == "TV";
    p.input = tv ? devices::TvDecoder::Input::Composite : devices::TvDecoder::Input::LumaChroma;
    if (tv) {
      p.luma_hz = 3'000'000.0;
      p.chroma_hz = 800'000.0;
    } else if (display == "1084S") {
      p.luma_hz = 5'200'000.0;
      p.chroma_hz = 1'000'000.0;
      p.aperture = 0.1f;
    } else {
      p.luma_hz = 5'000'000.0;
      p.chroma_hz = 1'000'000.0;
      p.aperture = 0.3f;
    }
    p.delay_line = !ntsc();
    decoder_.set_params(p);
    if (display != monitor_kind_ || !monitor_) {
      devices::CrtMonitor::Profile::Signal sig;
      sig.pixel_hz = static_cast<int>(p.pixel_hz);
      sig.line_pixels = c16::Ted::kFrameWidth;
      sig.field_lines = ntsc() ? 262 : 312;
      sig.sync_pixels = 8 * 4;  // (columns 90-98)
      sig.pal = !ntsc();
      sig.active_start = kVisibleX;
      sig.active_width = kVisibleWidth;
      sig.active_first_line = kVisibleTop;
      sig.active_lines = visible_rows();
      using Profile = devices::CrtMonitor::Profile;
      monitor_ = std::make_unique<devices::CrtMonitor>(display == "1084S" ? Profile::c1084s(sig)
                                                       : tv                ? Profile::tv(sig)
                                                                           : Profile::c1702(sig));
      monitor_kind_ = display;
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("c16", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.sync("uptime", uptime_);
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
        carts_.sync_state(ar, "c16/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          load_cartridge();
        }
        tapes_.sync_state(ar, "c16/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        disks_.sync_state(ar, "c16/drive8");
        if (ar.is_reading() && disks_.current() != in_drive_) {
          load_drive();
        }
        if (ar.is_reading() && !autoload_.disk.empty() && !disks_.current()) {
          insert_virtual_disk();
        }
        for (auto& e : disks_.entries()) {
          e.value->sync_writes(ar);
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
      case ServiceId::DriveActivity: return gcr_drive() ? static_cast<DriveActivity*>(this) : nullptr;
      case ServiceId::DiskInfo: return gcr_drive() ? static_cast<DiskInfo*>(this) : nullptr;
      case ServiceId::CartridgeInfo: return static_cast<CartridgeInfo*>(this);
      case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
      case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
      case ServiceId::Tracer: return static_cast<Tracer*>(this);
      case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
      case ServiceId::Printer: return machine_->has_printer() ? static_cast<emu::Printer*>(this) : nullptr;
      default: return nullptr;
    }
  }

private:
  // The drive on device 8: a 1541 on the serial bus or a 1551 on its parallel cable, as the core asks either.
  struct GcrDrive {
    devices::Cbm1541* d1541 = nullptr;
    devices::Cbm1551* d1551 = nullptr;
    explicit operator bool() const { return d1541 != nullptr || d1551 != nullptr; }
    const GcrDrive* operator->() const { return this; }
    void insert(std::shared_ptr<devices::GcrDisk> disk) const {
      d1541 != nullptr ? d1541->insert(std::move(disk)) : d1551->insert(std::move(disk));
    }
    void eject() const { d1541 != nullptr ? d1541->eject() : d1551->eject(); }
    [[nodiscard]] const std::shared_ptr<devices::GcrDisk>& disk() const {
      return d1541 != nullptr ? d1541->disk() : d1551->disk();
    }
    [[nodiscard]] bool led() const { return d1541 != nullptr ? d1541->led() : d1551->led(); }
    [[nodiscard]] bool motor() const { return d1541 != nullptr ? d1541->motor() : d1551->motor(); }
    [[nodiscard]] int half_track() const { return d1541 != nullptr ? d1541->half_track() : d1551->half_track(); }
    [[nodiscard]] int take_steps() const { return d1541 != nullptr ? d1541->take_steps() : d1551->take_steps(); }
    [[nodiscard]] bool take_bump() const { return d1541 != nullptr ? d1541->take_bump() : d1551->take_bump(); }
  };
  [[nodiscard]] GcrDrive gcr_drive() const { return {machine_->drive(), machine_->drive1551()}; }
  [[nodiscard]] bool ntsc() const { return c16::is_ntsc(model_); }
  // (the vertical blanking's 18 lines, and the line it starts in, black from its first pixel)
  [[nodiscard]] int visible_rows() const { return (ntsc() ? 262 : 312) - 19; }

  // ---- the picture ----

  void render() {
    const auto& ted = machine_->ted();
    if (monitor_) {
      render_signal();
      return;
    }
    const std::uint8_t* f = ted.frame().data();
    const int h = visible_rows();
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row = f + static_cast<std::ptrdiff_t>(y + kVisibleTop) * c16::Ted::kFrameWidth + kVisibleX;
      std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(y) * kVisibleWidth;
      for (int x = 0; x < kVisibleWidth; ++x) {
        out[x] = palette_[row[x] & 0x7F];
      }
    }
  }

  // The frame as the TED's signal (each colour's luma and chroma; black where it blanks), decoded by the TV's or
  // monitor's decoder, then drawn by its timebases from the TED's composite sync.
  void render_signal() {
    const auto& ted = machine_->ted();
    constexpr int w = c16::Ted::kFrameWidth;
    const int h = std::max(1, std::min(ted.frame_rows(), c16::Ted::kFrameRows));
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    sig_y_.resize(size);
    sig_u_.resize(size);
    sig_v_.resize(size);
    decoded_.resize(size);
    if (!signal_ready_ || signal_ntsc_ != ntsc()) {
      for (int i = 0; i < 128; ++i) {
        const auto s = devices::ted_signal(static_cast<std::uint8_t>(i), ntsc());
        yuv_[static_cast<std::size_t>(i)] = {s.y, s.u, s.v};
      }
      signal_ready_ = true;
      signal_ntsc_ = ntsc();
    }
    const auto& frame = ted.frame();
    const auto& flags = ted.frame_flags();
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const auto i = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
        const std::uint8_t fl = flags[static_cast<std::size_t>(y) * c16::Ted::kFlagsStride + static_cast<std::size_t>(x / 4)];
        if ((fl & (c16::Ted::kHBlank | c16::Ted::kVBlank | c16::Ted::kSync)) != 0) {
          sig_y_[i] = sig_u_[i] = sig_v_[i] = 0.0f;
          continue;
        }
        const auto& c = yuv_[frame[i] & 0x7F];
        sig_y_[i] = c[0];
        sig_u_[i] = c[1];
        sig_v_[i] = c[2];
      }
    }
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(w * ratio, 1.0);
    const double per_frame = std::fmod(per_line * h, 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, false, decoded_.data(), w);
    auto& mon = *monitor_;
    for (int y = 0; y < h; ++y) {
      const std::uint32_t* src = decoded_.data() + static_cast<std::size_t>(y) * w;
      const std::uint8_t* fl = flags.data() + static_cast<std::size_t>(y) * c16::Ted::kFlagsStride;
      for (int x = 0; x < w; ++x) {
        const std::uint8_t f = fl[x / 4];
        mon.video_clock(src[x], (f & c16::Ted::kSync) != 0, (f & c16::Ted::kVSync) != 0, true);
      }
    }
    mon.end_frame();
  }

  // ---- the controller ----

  void build_controller() {
    for (int p = 1; p <= 2; ++p) {
      for (const char* d : {"Up", "Down", "Left", "Right", "Button"}) {
        joy_[static_cast<std::size_t>(p - 1)].push_back(
            controller_def_.add_button("P" + std::to_string(p) + " " + d, "Joystick " + std::to_string(p)));
      }
    }
    for (const auto& k : c16::kKeys) {
      key_buttons_.push_back(controller_def_.add_button(k.control, "Keyboard"));
    }
    btn_prev_disk_ = controller_def_.add_button("Previous Disk", "Disk");
    btn_next_disk_ = controller_def_.add_button("Next Disk", "Disk");
    btn_power_ = controller_def_.add_button("Power", "Power");
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
      uptime_ = 0;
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
            select(0, *n);
          }
          break;
        case 6: m.deck.skip_block(true); break;
        case 7: m.deck.skip_block(false); break;
        default: break;
      }
    }
    for (int d = 0; d < 2; ++d) {
      const bool down = input.pressed(d == 0 ? btn_prev_disk_ : btn_next_disk_);
      const bool fresh = down && !held_[11 + static_cast<std::size_t>(d)];
      held_[11 + static_cast<std::size_t>(d)] = down;
      if (fresh && drive_slot_ != kNoSlot) {
        if (const auto n = disks_.neighbour(d == 1)) {
          select(drive_slot_, *n);
        }
      }
    }
    m.clear_keys();
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      if (!input.pressed(key_buttons_[i])) {
        continue;
      }
      const auto& k = c16::kKeys[i];
      if (k.row == c16::kShiftLock) {
        m.set_shift_lock(true);
      } else {
        m.set_key(k.row, k.bit, true);
      }
    }
    for (int p = 0; p < 2; ++p) {
      std::uint8_t bits = 0;
      const auto& b = joy_[static_cast<std::size_t>(p)];
      for (std::size_t i = 0; i < b.size(); ++i) {
        if (input.pressed(b[i])) {
          bits = static_cast<std::uint8_t>(bits | (1 << i));
        }
      }
      m.set_joystick(p, bits);
    }
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == cart_slot_) {
      auto cart = cartridge_from(image, name);
      const auto index = carts_.add(std::move(name), hash, std::move(cart));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == drive_slot_) {
      std::shared_ptr<devices::GcrDisk> disk;
      try {
        if (!devices::is_g64(image) && !devices::is_d64(image)) {
          throw std::runtime_error(name + " is not a disk image the 1541 reads (D64, G64)");
        }
        disk = std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image));
      } catch (const devices::GcrFormatError& e) {
        throw std::runtime_error(e.what());
      }
      formats_.push_back(devices::is_g64(image) ? "g64" : "d64");
      const auto index = disks_.add(std::move(name), hash, std::move(disk));
      if (!disks_.current()) {
        select(slot, index);
        if (autostart_ && autoload_.phase == 0) {
          autoload_ = {};
          autoload_.phase = kAutoTypeLoad;
        }
      }
      return index;
    }
    if (slot != 0) {
      throw std::out_of_range("no such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    const double hz = machine_->double_clock_hz();
    if (c16::is_c16_tap(image)) {
      try {
        blocks = c16::c16_tape_blocks(c16::c16_tap_half_waves(image, hz), hz);
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
    } else if (c64::is_program_file(image, name)) {
      autoload_ = {};
      autoload_.files = c64::program_files(image, name);
      if (program_load_ == "Disk" && static_cast<bool>(gcr_drive())) {
        autoload_.disk = c64::program_disk(autoload_.files);
        insert_virtual_disk();
        autoload_.phase = kAutoTypeLoad;
      } else {
        autoload_.phase = kAutoInject;
      }
    } else {
      try {
        blocks = devices::read_tape(image);  // (WAV, CSW)
        {
          // the datasette's read line is the signal inverted: a recording's positive half is the TED's low one
          // (TOSEC's WAVs load only this way round)
          for (auto& b : blocks) {
            b.initial_level = !b.initial_level;
            for (auto& l : b.levels) l = l != 0 ? 0 : 1;
          }
        }
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
    }
    const bool started = autoload_.phase != 0;
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
      if (autostart_ && !started && machine_->deck.loaded()) {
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
    } else if (slot == drive_slot_) {
      disks_.set_current(index);
      load_drive();
    } else if (slot == 0) {
      tapes_.set_current(index);
      load_tape();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == cart_slot_) {
      if (carts_.current() == index) select(slot, std::nullopt);
      carts_.remove(index);
      in_port_ = carts_.current();
    } else if (slot == drive_slot_) {
      if (disks_.current() == index) select(slot, std::nullopt);
      disks_.remove(index);
      if (index < formats_.size()) formats_.erase(formats_.begin() + static_cast<std::ptrdiff_t>(index));
      in_drive_ = disks_.current();
    } else if (slot == 0) {
      if (tapes_.current() == index) select(slot, std::nullopt);
      tapes_.remove(index);
      in_deck_ = tapes_.current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0             ? tapes_.names()
           : slot == drive_slot_ ? disks_.names()
           : slot == cart_slot_  ? carts_.names()
                                 : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0             ? tapes_.current()
           : slot == drive_slot_ ? disks_.current()
           : slot == cart_slot_  ? carts_.current()
                                 : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == 0) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{c16::write_c16_tap(machine_->deck.blocks(), machine_->double_clock_hz(), ntsc()), "tap"};
    }
    if (slot != drive_slot_ || index >= disks_.entries().size()) {
      return std::nullopt;
    }
    const auto& d = disks_.entries()[index].value;
    if (!d || !d->dirty) {
      return std::nullopt;
    }
    const bool d64 = index < formats_.size() && formats_[index] == "d64";
    if (d64 && devices::sectors_all_read(*d)) {
      return Written{devices::to_d64(*d), "d64"};
    }
    return Written{devices::to_g64(*d), "g64", d64, d64 ? "saved with its tracks as they are: it has sectors a D64 file can't hold" : ""};
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = slot == drive_slot_ ? disks_.current_entry() : nullptr;
    if (e == nullptr) return false;
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= machine_->deck.blocks().size()) return false;
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    machine_->tape_press_stop();
    if (const auto* e = tapes_.current_entry(); e != nullptr && !e->value.empty()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }
  void load_drive() {
    in_drive_ = disks_.current();
    auto d = gcr_drive();
    if (!d) {
      return;
    }
    if (const auto* e = disks_.current_entry()) {
      d->insert(e->value);
    } else {
      d->eject();
    }
  }
  void insert_virtual_disk() {
    if (auto d = gcr_drive()) {
      d->insert(std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(autoload_.disk)));
    }
  }

  // ---- cartridges ----

  // A cartridge's ROMs: C1 low ($8000) and high ($C000), each up to 16K. A plain image: 16K or less is the low ROM,
  // more the low then the high. VICE's CRT ("C264 CARTRIDGE"): its CHIP packets, bank 0 (C1 low) and 1 (C1 high).
  struct Cartridge {
    std::vector<std::uint8_t> lo, hi;
    std::string name;
  };
  static Cartridge cartridge_from(const std::vector<std::uint8_t>& image, const std::string& name) {
    Cartridge c;
    c.name = name;
    if (image.size() >= 0x40 && std::equal(image.begin(), image.begin() + 16, "C264 CARTRIDGE  ")) {
      std::size_t at = (static_cast<std::size_t>(image[0x10]) << 24) | (static_cast<std::size_t>(image[0x11]) << 16) |
                       (static_cast<std::size_t>(image[0x12]) << 8) | image[0x13];
      while (at + 16 <= image.size() && std::equal(image.begin() + static_cast<std::ptrdiff_t>(at),
                                                   image.begin() + static_cast<std::ptrdiff_t>(at) + 4, "CHIP")) {
        const std::size_t len = (static_cast<std::size_t>(image[at + 4]) << 24) | (image[at + 5] << 16) |
                                (image[at + 6] << 8) | image[at + 7];
        const std::size_t load = (static_cast<std::size_t>(image[at + 12]) << 8) | image[at + 13];
        const std::size_t size = (static_cast<std::size_t>(image[at + 14]) << 8) | image[at + 15];
        if (len < 16 || at + 16 + size > image.size()) {
          break;
        }
        const auto* data = image.data() + at + 16;
        auto& dst = load >= 0xC000 ? c.hi : c.lo;
        dst.assign(data, data + std::min<std::size_t>(size, 0x4000));
        at += len;
      }
      if (c.lo.empty() && c.hi.empty()) {
        throw std::runtime_error(name + ": the CRT has no ROMs this cartridge port maps");
      }
      return c;
    }
    if (image.empty() || image.size() > 0x8000) {
      throw std::runtime_error(name + " is not a C16/Plus/4 cartridge ROM (16K or 32K)");
    }
    c.lo.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(image.size(), 0x4000)));
    if (image.size() > 0x4000) {
      c.hi.assign(image.begin() + 0x4000, image.end());
    }
    return c;
  }
  // A cartridge goes in or out with the power off: the machine is built anew with it and powers on.
  void load_cartridge() {
    in_port_ = carts_.current();
    c16::Config c = base_;
    if (const auto* e = carts_.current_entry()) {
      c.cart_lo = e->value.lo;
      c.cart_hi = e->value.hi;
    }
    const int volume = 75;
    machine_ = std::make_unique<c16::Machine>(c);
    machine_->set_volume(volume_ >= 0 ? volume_ : volume);
    if (const auto* t = tapes_.current_entry(); t != nullptr && !t->value.empty()) {
      machine_->deck.load(t->value);
    }
    load_drive();
    hook_cpu();
    ram_domain_.reset();
    domain_ptrs_.clear();
  }

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    const auto* e = carts_.current_entry();
    if (e == nullptr) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = e->name;
    r.type = "ROM (C1)";
    r.rom = std::to_string((e->value.lo.size() + e->value.hi.size()) / 1024) + "K";
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override {
    CartridgeInfo::Live l;
    l.values.push_back({"ROM at $8000", std::to_string(machine_->rom_bank_lo())});
    l.values.push_back({"ROM at $C000", std::to_string(machine_->rom_bank_hi())});
    l.lines.push_back({"ROM", "The ROMs mapped in ($FF3E)", machine_->rom_selected()});
    return l;
  }

  // ---- program files' quick loading ----

  static constexpr int kAutoInject = 1;
  static constexpr int kAutoTypeLoad = 2;
  static constexpr int kAutoTypeRun = 3;
  static constexpr int kAutoTypeTapeLoad = 4;
  static constexpr std::uint64_t kDriveReadyFrames = 150;  // the 1541's start (its RAM test and reset), about 3 s
  struct AutoLoad {
    int phase = 0;
    int row = 0;
    std::vector<c64::ProgramFile> files;
    std::vector<std::uint8_t> disk;
    std::vector<std::uint8_t> keys;
  };
  // The KERNAL's screen editor: the cursor's row ($CD), the keyboard buffer ($0527, its count at $EF), the
  // screen at $0C00.
  static constexpr std::uint16_t kCursorRow = 0xCD, kKeyCount = 0xEF, kKeyBuffer = 0x0527, kScreen = 0x0C00;

  [[nodiscard]] bool basic_ready() const {
    const auto& m = *machine_;
    const int row = m.peek(kCursorRow);
    if (m.peek(kKeyCount) != 0 || row < 1 || row > 24) {
      return false;
    }
    static constexpr std::uint8_t kReady[] = {18, 5, 1, 4, 25, 46};  // "READY." in screen codes
    const auto at = static_cast<std::uint16_t>(kScreen + (row - 1) * 40);
    for (std::size_t i = 0; i < 6; ++i) {
      if ((m.peek(static_cast<std::uint16_t>(at + i)) & 0x7F) != kReady[i]) {
        return false;
      }
    }
    return true;
  }
  void type_keys(std::string_view keys) {
    autoload_.keys.insert(autoload_.keys.end(), keys.begin(), keys.end());
    feed_keys();
  }
  void feed_keys() {
    auto& m = *machine_;
    if (autoload_.keys.empty() || m.peek(kKeyCount) != 0) {
      return;
    }
    const std::size_t n = std::min<std::size_t>(8, autoload_.keys.size());
    for (std::size_t i = 0; i < n; ++i) {
      m.poke_ram(static_cast<std::uint16_t>(kKeyBuffer + i), autoload_.keys[i]);
    }
    m.poke_ram(kKeyCount, static_cast<std::uint8_t>(n));
    autoload_.keys.erase(autoload_.keys.begin(), autoload_.keys.begin() + static_cast<std::ptrdiff_t>(n));
  }
  void service_autoload() {
    if (!autoload_.keys.empty()) {
      feed_keys();
      return;
    }
    // (a disk's LOAD waits for the 1541 to finish its own start, as a person typing would: a LOAD sent before its DOS
    // answers the bus finds no drive)
    if (!basic_ready() || (autoload_.phase == kAutoInject && autoload_.files.empty()) ||
        (autoload_.phase == kAutoTypeLoad && uptime_ < kDriveReadyFrames)) {
      return;
    }
    auto& m = *machine_;
    if (autoload_.phase == kAutoInject) {
      // the first file at its address; BASIC's pointers past a BASIC program ($1001), as LOAD leaves them
      const auto& f = autoload_.files.front();
      const std::size_t n = std::min<std::size_t>(f.data.size(), 0x10000 - static_cast<std::size_t>(f.load));
      for (std::size_t i = 0; i < n; ++i) {
        m.poke_ram(static_cast<std::uint16_t>(f.load + i), f.data[i]);
      }
      const auto end = static_cast<std::uint16_t>(f.load + n);
      m.poke_ram(0x9D, static_cast<std::uint8_t>(end));
      m.poke_ram(0x9E, static_cast<std::uint8_t>(end >> 8));
      const std::uint16_t basic_start = static_cast<std::uint16_t>(m.peek(0x2B) | m.peek(0x2C) << 8);
      if (f.load == basic_start || f.load == 0x1001) {
        for (const int ptr : {0x2D, 0x2F, 0x31}) {
          m.poke_ram(static_cast<std::uint16_t>(ptr), static_cast<std::uint8_t>(end));
          m.poke_ram(static_cast<std::uint16_t>(ptr + 1), static_cast<std::uint8_t>(end >> 8));
        }
        type_keys("RUN\r");
      }
      autoload_.phase = 0;
      autoload_.files.clear();
    } else if (autoload_.phase == kAutoTypeTapeLoad) {
      autoload_.row = m.peek(kCursorRow);
      type_keys("LOAD\r");
      machine_->tape_press_play();
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeLoad) {
      autoload_.row = m.peek(kCursorRow);
      type_keys("LOAD\"*\",8,1\r");
      autoload_.phase = kAutoTypeRun;
    } else if (autoload_.phase == kAutoTypeRun && m.peek(kCursorRow) > autoload_.row + 1) {
      type_keys("RUN\r");
      autoload_.phase = 0;
      autoload_.files.clear();
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : machine_->deck.blocks()) {
      out.push_back(b.type == devices::TapeBlockType::Pause ? "Pause, " + std::to_string(b.pause_ms) + " ms"
                                                            : "Data, " + std::to_string(b.periods.size()) + " half waves");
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
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{c16::write_c16_tap({}, machine_->double_clock_hz(), ntsc()), "tap"};
  }

  // ---- DriveLight, DriveActivity, DiskInfo ----

  [[nodiscard]] bool disk_led() const { return gcr_drive() && gcr_drive().led(); }
  [[nodiscard]] bool light_on() const override {
    return disk_led() || (machine_->tape_motor() && machine_->deck.playing());
  }
  [[nodiscard]] std::string light_label() const override { return disk_led() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (const auto d = gcr_drive()) {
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
  [[nodiscard]] int disk_drives() const override { return static_cast<bool>(gcr_drive()) ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int /*drive*/) const override {
    const auto d = gcr_drive();
    return d ? DiskInfo::Live{d->half_track() / 2, d->motor()} : DiskInfo::Live{};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int /*drive*/) const override {
    const auto d = gcr_drive();
    const devices::GcrDisk* disk = d ? d->disk().get() : nullptr;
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

  // ---- Printer: what the printer on the serial bus took this frame (output only) ----

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed(); }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return c16::keyboard_rows(c16::is_plus4(model_) ? c16::Layout::Plus4
                              : model_ == Model::C116 ? c16::Layout::C116
                                                      : c16::Layout::C16);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {c16::is_plus4(model_) ? "plus4" : model_ == Model::C116 ? "c116" : "c16"};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks (the 7501) ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu();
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
  [[nodiscard]] std::string cpu_name() const override { return "7501"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek_fn(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "7501: PC, opcode, registers (A, X, Y, S, P), cycles, the TED's line.column";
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
    mem_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t port, std::uint8_t value)> hook) override {
    port_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    if (mem_hook_) {
      m.ram_access_hook = [this](std::uint16_t a, bool w) { mem_hook_(a, w); };
    } else {
      m.ram_access_hook = nullptr;
    }
    if (port_hook_) {
      m.io_write_hook = [this](std::uint16_t a, std::uint8_t v) { port_hook_(a, v); };
    } else {
      m.io_write_hook = nullptr;
    }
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
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%s Cy:%llu Ln:%03d.%03d", c.A, c.X, c.Y, c.S,
                      flags.c_str(), static_cast<unsigned long long>(machine_->cycles()), machine_->ted().video_line(),
                      machine_->ted().video_column());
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

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      auto& ram = machine_->ram();
      ram_domain_ = std::make_unique<ByteSpanDomain>(
          "Main RAM", std::span(ram.data(), static_cast<std::size_t>(machine_->ram_mask()) + 1));
      basic_domain_ = std::make_unique<ByteSpanDomain>(
          "BASIC ROM", std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().basic)), false);
      kernal_domain_ = std::make_unique<ByteSpanDomain>(
          "KERNAL ROM", std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().kernal)), false);
      domain_ptrs_ = {ram_domain_.get(), &bus_domain_, &ted_domain_, basic_domain_.get(), kernal_domain_.get()};
      if (machine_->config().debug_register) {
        debug_domain_ = std::make_unique<ByteSpanDomain>("Debug", machine_->debug_register());
        domain_ptrs_.push_back(debug_domain_.get());
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // The 7501's view as it maps memory now: RAM, the ROMs, the I/O and the TED's registers, read without side
  // effects; writes go to RAM (and the port and the registers through the machine).
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<c16::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<c16::Machine>& m_;
  };
  // The TED's registers ($FF00-$FF1F) as the CPU reads them.
  class TedDomain final : public MemoryDomain {
  public:
    explicit TedDomain(const std::unique_ptr<c16::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "TED"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x20; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->ted().peek(static_cast<int>(address & 0x1F));
    }
    void poke(std::uint64_t, std::uint8_t) override {}

  private:
    const std::unique_ptr<c16::Machine>& m_;
  };

  ControllerDefinition controller_def_;
  Model model_ = Model::C16;
  c16::Config base_;
  std::unique_ptr<c16::Machine> machine_;
  int volume_ = -1;
  std::array<std::uint32_t, 128> palette_{};
  std::vector<std::uint32_t> picture_;
  std::vector<std::int16_t> audio_;
  devices::TvDecoder decoder_;
  std::unique_ptr<devices::CrtMonitor> monitor_;
  std::string monitor_kind_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;
  std::array<std::array<float, 3>, 128> yuv_{};
  bool signal_ready_ = false, signal_ntsc_ = false;
  FrameCounters counters_;

  std::array<std::vector<std::size_t>, 2> joy_;
  std::vector<std::size_t> key_buttons_;
  std::vector<std::size_t> tape_buttons_;
  std::size_t btn_prev_disk_ = 0, btn_next_disk_ = 0, btn_power_ = 0, btn_reset_ = 0;
  std::array<bool, 13> held_{};  // power, reset, 9 tape, 2 disk

  static constexpr std::size_t kNoSlot = ~std::size_t{0};
  std::vector<MediaSlot> media_slots_;
  std::size_t drive_slot_ = kNoSlot, cart_slot_ = kNoSlot;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  MediaQueue<std::shared_ptr<devices::GcrDisk>> disks_;
  std::vector<std::string> formats_;  // each disk's format, for writing it back
  std::optional<std::size_t> in_drive_;
  MediaQueue<Cartridge> carts_;
  std::optional<std::size_t> in_port_;
  std::uint64_t steps_total_ = 0, bumps_total_ = 0;
  mutable const devices::GcrDisk* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;
  std::string program_load_ = "Inject";
  bool autostart_ = true;
  AutoLoad autoload_;
  std::uint64_t uptime_ = 0;  // frames since the power came on (in the state)

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, bool)> mem_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;

  std::unique_ptr<ByteSpanDomain> ram_domain_, basic_domain_, kernal_domain_, debug_domain_;
  BusDomain bus_domain_{machine_};
  TedDomain ted_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class C16Factory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"plus4", "Plus/4", "The Plus/4 with its built-in software (PAL).", {{"model", s("Plus4")}}},
        {"plus4-ntsc", "Plus/4 (NTSC)", "The American Plus/4.", {{"model", s("Plus4Ntsc")}}},
        {"c16", "Commodore 16", "The C16 with 16K (PAL).", {{"model", s("C16")}}},
        {"c16-ntsc", "Commodore 16 (NTSC)", "The American C16.", {{"model", s("C16Ntsc")}}},
        {"c16-64k", "Commodore 16 with 64K", "A C16 with a 64K upgrade.", {{"model", s("C16_64K")}}},
        {"c116", "Commodore 116", "The rubber-keyed C116.", {{"model", s("C116")}}},
        {"c232", "Commodore 232", "The C232 prototype (32K).", {{"model", s("C232")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"c16", "C16", "Commodore 16 and Plus/4", "Commodore 16/Plus 4", "Vitrine contributors",
                                "The C16, C116 and Plus/4: Commodore's TED machines, PAL and NTSC.", "Commodore", 1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 7501 (a 6502), 1.77 MHz", "MOS TED 7360", "MOS TED 7360", "16K",
         "cassette, 5.25-inch disk, cartridge"},
        {"C16_64K|Plus4|Plus4Ntsc", "", "", "", "64K", ""},
        {"C232", "", "", "", "32K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"c16.kernal", "KERNAL (PAL)", true,
         {{"7c7e07f016391174a557e790c4ef1cbe33512cdb", 16384, "KERNAL 318004-05", S::Ideal},
          {"3c77caf72914c1c0a0875b3a7f6935cd30c54201", 16384, "KERNAL 318004-01", S::Acceptable}}},
        {"c16.kernal.ntsc", "KERNAL (NTSC)", false,
         {{"a3d9e5be091b98de39a046ab167fb7632d053682", 16384, "KERNAL 318005-05", S::Ideal}}},
        {"c16.basic", "BASIC 3.5", true,
         {{"161c96b4ad20f3a4f2321808e37a5ded26a135dd", 16384, "BASIC 318006-01", S::Ideal}}},
        {"c16.3plus1.lo", "3-plus-1 ROM ($8000, Plus/4)", false,
         {{"3b69f6e7cb4c18bb08e203fb18b7dabfa853390f", 16384, "3-plus-1 317053-01", S::Ideal}}},
        {"c16.3plus1.hi", "3-plus-1 ROM ($C000, Plus/4)", false,
         {{"0ad7ac2db7da692d972e586ca0dfd747d82c7693", 16384, "3-plus-1 317054-01", S::Ideal}}},
        {"c16.1541ii", "1541-II DOS ROM", false,
         {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", 16384, "1541-II DOS 251968-03", S::Ideal}}},
        {"c16.1551", "1551 DOS ROM", false,
         {{"fae3c788ad9a6cc2dbdfbcf6c0264b2ca921d55e", 16384, "1551 DOS 318008-01", S::Ideal}}},
        {"c16.1541", "1541 DOS ROM", false,
         {{"ab16f56989b27d89babe5f89c5a8cb3da71a82f0", 16384, "1541 DOS 325302-01 + 901229-05", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<C16Core>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the keys sit on a UK PC keyboard (the Plus/4's legends: ESC on Escape, CLEAR/HOME on Home, the
    // function keys on F-less keys since the host has the F-keys)
    std::map<std::string, std::string> b{
        {"Key Escape", "Escape"},        {"Key Plus", "="},          {"Key Minus", "-"},
        {"Key Equal", "\\"},             {"Key Clear/Home", "Home"}, {"Key Insert/Delete", "Backspace, Delete"},
        {"Key Control", "Tab"},          {"Key At", "["},            {"Key Pound", "Insert"},
        {"Key Asterisk", "]"},           {"Key Run/Stop", "End"},    {"Key Shift Lock", "Caps Lock"},
        {"Key Colon", ";"},              {"Key Semicolon", "'"},     {"Key Return", "Return"},
        {"Key Commodore", "Left Ctrl"},  {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Comma", ","},              {"Key Period", "."},        {"Key Slash", "/"},
        {"Key Space", "Space"},          {"Key Cursor Up", "Up"},    {"Key Cursor Down", "Down"},
        {"Key Cursor Left", "Left"},     {"Key Cursor Right", "Right"},
        {"Key F1", "Page Up"},           {"Key F2", "Page Down"},    {"Key F3", "Right Ctrl"},
        {"Key Help", "Right Alt"},
        {"P1 Button", "Pad1 A"},         {"P2 Button", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    for (char c = 'A'; c <= 'Z'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    return b;
  }
};

} // namespace

const emu::CoreFactory& c16_factory() {
  static const C16Factory factory;
  return factory;
}

} // namespace vitrine::cores
