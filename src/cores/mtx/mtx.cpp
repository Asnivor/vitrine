// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Memotech MTX500, MTX512 and RS128, Vitrine's own. References (read for the behaviour): the MTX500/512
// Service Manual and Operators Manual; MEMU by Andy Key and Bill Brendling (public domain, the Unlicense) for
// the memory map rules, the keyboard, the tape and the ports; MAME's mtx driver (BSD-3-Clause) for the ports
// and the keyboard matrix. The ROMs' own code was read for the tape format and the CTC's use. See docs/mtx.md.

#include "cores/mtx/mtx.h"

#include "common/hash.h"
#include "common/least.h"
#include "cores/mtx/cfx.h"
#include "cores/mtx/crt80.h"
#include "cores/mtx/keyboard.h"
#include "cores/mtx/mtx_tape.h"
#include "cores/mtx/sdx.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/program/mtx_run/mtx_run.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Tms9918;
using devices::Z80Ctc;

// ---- clocks: a 4 MHz CPU, and the TMS9929A on its own 10.6875 MHz crystal (5.34375 MHz dots) ----
constexpr int kCpuHz = 4'000'000;
constexpr std::int64_t kDotsPerCycleNum = 171, kDotsPerCycleDen = 128; // 5.34375 / 4
constexpr int kBaudDivider = 13; // CTC channels 1 and 2 count 4 MHz / 13 (the DART's baud clock)

constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * kDotsPerCycleNum / kDotsPerCycleDen; }
constexpr std::int64_t cycle_of(std::int64_t dot) {
  return (dot * kDotsPerCycleDen + kDotsPerCycleNum - 1) / kDotsPerCycleNum; // the first cycle at or after
}

constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kBlock = 0x4000;

enum class Model : int { Mtx500, Mtx512, Rs128 };

const std::vector<SettingOption>& ram_options() {
  static const std::vector<SettingOption> o = {{"32", "32K"},   {"64", "64K"},   {"128", "128K"},
                                               {"192", "192K"}, {"256", "256K"}, {"320", "320K"},
                                               {"384", "384K"}, {"448", "448K"}, {"512", "512K"}};
  return o;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The MTX model.", "MTX512",
               {{"MTX500", "MTX500 (32K)"}, {"MTX512", "MTX512 (64K)"}, {"RS128", "RS128 (128K)"}});
    s.add_enum("ram", "Memory",
               "The RAM fitted: the model's own (32K, 64K or 128K), or more on a memory expansion board (Memotech's "
               "and others' went to 512K, in 16K blocks paged by port 0).",
               "64", ram_options());
    s.add_enum("country", "Keyboard country",
               "The country code the keyboard's links give (port 6 bits 2-3): MTX BASIC's character set and messages "
               "follow it.",
               "English", {{"English", "English"}, {"French", "French"}, {"German", "German"}, {"Swedish", "Swedish"}});
    s.add_enum("joysticks", "Joysticks",
               "Which of the two joystick ports have a joystick in them. The right one reads as the cursor keys and "
               "HOME (fire), the left one in the keyboard's last row.",
               "Both", {{"None", "None"}, {"Right", "Right port"}, {"Left", "Left port"}, {"Both", "Both ports"}});
    s.add_enum("vdp_timing", "VDP access timing",
               "How the video chip serves the CPU's VRAM reads and writes. Real: at its own access slots, so a program "
               "that writes faster than the chip allows (about one access every 8 us in the graphics modes) loses "
               "bytes, as on the machine. Ideal: every access at once, as most emulators do.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the ROM turns the cassette's motor on and off (port &1F).", true);
    s.add_bool(
        "accelerate_loaders", "Accelerate loaders",
        "While the ROM's loader waits for the tape's next edge, the tape is moved on to just before it (the "
        "half-cycles it doesn't time) or the passes of its timing loop are made at once (with their count): every "
        "bit is still read from the signal, in a fraction of the time. Off, it loads in real time.",
        true);
    s.add_bool("flash_load", "Flash loading",
               "The ROM's tape loads (LOAD) take each record straight into memory without playing it. Off, the tape "
               "plays in real time, as on the machine.",
               false);
    s.add_enum(
        "disk_system", "Disk system",
        "A disk system: the SDX (a floppy controller on the expansion connector, its ROM in ROM slot 5: MTX "
        "BASIC's USER commands load and save on disk), or the SDX with CP/M (its CP/M boot ROM in slot 4, which "
        "boots CP/M 2.2 from drive A at power-on, and the 80-column board and its monitor), or the CFX (a "
        "CompactFlash card on an 82C55 at &6C-&6F, its ROM in slots 4 and 5, with the 80-column board), or the FDX "
        "(Memotech's disk box: the FDCX1 controller at &40-&47, an FD1791 with DMA, its boot PROM in slot 4, which "
        "boots CP/M from drive A at power-on, and the 80-column board), or the single-drive FDX without CP/M (the "
        "FDCX1 and its BASIC ROM in slot 5, whose USER commands reach type 03 disks). The SDX "
        "is fitted by default (BASIC starts as without it; USER DIR and the like reach the disk); without its ROM "
        "the machine starts with no disk system, and says so.",
        "SDX",
        {{"None", "None"},
         {"SDX", "SDX (BASIC)"},
         {"CPM", "SDX with CP/M and the 80-column board"},
         {"FDX", "FDX (its FDCX1 controller and boot PROM, CP/M, the 80-column board)"},
         {"FDXBASIC", "FDX without CP/M (the single-drive FDX: its FDCX1 and BASIC ROM)"},
         {"CFX", "CFX (CompactFlash, CP/M) and the 80-column board"}});
    s.add_enum("disk_drives", "Disk drives", "How many drives the disk system has (its links tell the ROM).", "2",
               {{"1", "One"}, {"2", "Two"}});
    s.add_enum("silicon_disc", "Silicon Disc",
               "A Silicon Disc: a RAM disc on ports &50-&53 (Memotech's, for CP/M's drive F:), of 512K or 8M, empty "
               "(formatted) at power-on. Its contents are part of the machine's state.",
               "None", {{"None", "None"}, {"512K", "512K"}, {"8M", "8M"}});
    s.add_enum("silicon_discs", "Silicon Discs", "How many Silicon Discs of that size: the second is at ports &54-&57, and so on.",
               "1", {{"1", "One"}, {"2", "Two"}, {"3", "Three"}, {"4", "Four"}});
    s.add_bool("printer", "Printer",
               "A printer on the parallel port, printing to a file (the GUI keeps each print job in userdata/printer). "
               "Without it the port reads as out of paper.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The TMS9929A's colours: from the data manual's levels, MEMU's (Andy Key's, from the machine as he "
               "remembered it), or black and white (the luminance alone).",
               "Datasheet",
               {{"Datasheet", "TMS9929A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_enum("screen", "Screen",
               "Which picture to show when the 80-column board is fitted: its monitor once CP/M has set it up (auto), "
               "the TV (the VDP's picture), or the monitor.",
               "Auto", {{"Auto", "Auto"}, {"TV", "TV (VDP)"}, {"Monitor", "80-column monitor"}});
    s.add_enum("signal", "Signal",
               "The picture as the TMS9929A's colours (clean), or as a TV shows the MTX's PAL composite signal (its "
               "luminance and colour-difference levels on the colour subcarrier, decoded through the TV's filters and "
               "delay line: colour smears a little and fine detail fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "PAL composite (a TV)"}});
    s.add_int("sound_volume", "Sound volume", "The SN76489A's volume.", 75, 0, 100);
    for (int ch = 0; ch < 4; ++ch) {
      const auto n = std::to_string(ch);
      const auto name = ch < 3 ? "Tone " + std::to_string(ch + 1) : std::string("Noise");
      s.add_int("gain_" + n, name + " level", name + "'s level in the mix, in percent.", 100, 0, 200);
    }
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  return v == "MTX500" ? Model::Mtx500 : v == "RS128" ? Model::Rs128 : Model::Mtx512;
}

class Mtx;

struct Link {
  Mtx* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Button"};

class Mtx final : public Core,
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
                  private DriveActivity,
                  private DiskInfo {
  friend struct Link;

public:
  explicit Mtx(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("MTX Controller") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    const int ram_kb = std::stoi(sync.get_string("ram"));
    blocks_ = std::clamp(ram_kb / 16, 2, 32);
    ram_.assign(static_cast<std::size_t>(blocks_) * kBlock, 0);
    vapour_.assign(kRomSize, 0);
    high_.assign(kRomSize, 0xFF);

    const auto need = [&](const char* id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != kRomSize) {
        throw std::runtime_error(std::string("The MTX needs its ") + what + " (" + id + "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    os_ = need("mtx.os", "OS ROM");
    rom_[0] = need("mtx.basic", "BASIC ROM");
    rom_[1] = need("mtx.assem", "assembler ROM");
    std::string disk = sync.get_string("disk_system");
    if (disk == "SDX" && !(params.firmware && params.firmware("mtx.sdx"))) {
      // (the default: without the SDX's ROM, tape only rather than no machine)
      disk = "None";
      if (params.message) {
        params.message("The SDX's ROM (mtx.sdx) is missing: no disk system. See the firmware manager.");
      }
    }
    if (disk == "CFX") {
      cfx_ = std::make_unique<mtx::Cfx>();
      auto rom = params.firmware ? params.firmware("mtx.cfx") : std::nullopt;
      if (!rom || rom->empty() || rom->size() > 2 * kRomSize) {
        throw std::runtime_error("The CFX needs its ROM (mtx.cfx): see the firmware manager.");
      }
      rom->resize(2 * kRomSize, 0xFF);
      rom_[4].assign(rom->begin(), rom->begin() + kRomSize);
      rom_[5].assign(rom->begin() + kRomSize, rom->end());
      cfx_slot_ = media_slots_.size();
      media_slots_.push_back({"cf", "CompactFlash", {"img", "bin", "hdf", "cf"}, false});
    }
    if (disk == "SDX" || disk == "CPM") {
      sdx_ = std::make_unique<mtx::Sdx>(kCpuHz);
      sdx_->set_drive_count(sync.get_string("disk_drives") == "1" ? 1 : 2);
      rom_[5] = need("mtx.sdx", "SDX ROM");
      media_slots_.push_back({"disk1", "Drive A", devices::with_flux_extensions({"mfloppy", "mfl", "img", "dsk"})});
      media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"mfloppy", "mfl", "img", "dsk"})});
    }
    if (disk == "FDX" || disk == "FDXBASIC") {
      sdx_ = std::make_unique<mtx::Sdx>(kCpuHz, mtx::Sdx::Wiring::Fdcx1);
      sdx_->set_drive_count(sync.get_string("disk_drives") == "1" ? 1 : 2);
      sdx_->set_dma(
          this, [](void* m, std::uint16_t a) { return static_cast<Mtx*>(m)->read(a); },
          [](void* m, std::uint16_t a, std::uint8_t v) { static_cast<Mtx*>(m)->write(a, v); });
      if (disk == "FDX") {
        rom_[4] = need("mtx.fdx", "FDX boot PROM");
      } else {
        // (two 8K builds on one 27128, three bytes apart: the first)
        auto rom = params.firmware ? params.firmware("mtx.fdxbas") : std::nullopt;
        if (!rom || rom->size() < kRomSize) {
          throw std::runtime_error("The MTX needs its FDX BASIC ROM (mtx.fdxbas): see the firmware manager.");
        }
        rom_[5].assign(rom->begin(), rom->begin() + kRomSize);
      }
      media_slots_.push_back({"disk1", "Drive A", devices::with_flux_extensions({"mfloppy", "mfl", "img", "dsk"})});
      media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"mfloppy", "mfl", "img", "dsk"})});
    }
    if (disk == "CPM" || disk == "CFX" || disk == "FDX") { // (the FDX without CP/M has no 80-column board)
      crt80_ = std::make_unique<mtx::Crt80>();
    }
    if (disk == "CPM") {
      rom_[4] = need("mtx.cpm", "CP/M boot ROM");
    }
    if (crt80_) {
      if (auto font = params.firmware ? params.firmware("mtx.80col") : std::nullopt; font && font->size() >= 4096) {
        crt80_->set_font(*font);
      }
    }
    for (auto& r : rom_) {
      if (r.empty()) {
        r = high_;
      }
    }
    rom_slot_ = media_slots_.size();
    media_slots_.push_back({"rom", "ROM board (slot 2)", {"rom", "bin"}});
    run_slot_ = media_slots_.size();
    media_slots_.push_back({"run", "Program (.RUN)", {"run"}, false});

    const auto& c = sync.get_string("country");
    country_ = static_cast<std::uint8_t>((c == "French" ? 1 : c == "German" ? 2 : c == "Swedish" ? 3 : 0) << 2);
    const auto& j = sync.get_string("joysticks");
    right_stick_ = j == "Right" || j == "Both";
    left_stick_ = j == "Left" || j == "Both";
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");
    auto_tape_ = sync.get_bool("auto_tape");
    flash_load_ = sync.get_bool("flash_load");
    accelerate_ = sync.get_bool("accelerate_loaders");
    printer_fitted_ = sync.get_bool("printer");
    if (const auto& sd = sync.get_string("silicon_disc"); sd != "None") {
      // filled with &E5: an empty CP/M directory, as if formatted (its RAM is new at power-on: no utility needed)
      sidisc_ptr_.assign(static_cast<std::size_t>(sync.get_string("silicon_discs").front() - '0'), 0);
      sidisc_size_ = sd == "8M" ? 8u << 20 : 512u << 10;
      sidisc_.assign(sidisc_ptr_.size() * sidisc_size_, 0xE5);
    }
    printed_.reserve(kPrintedRoom);

    for (std::size_t row = 0; row < mtx::kMatrix.size(); ++row) {
      for (std::size_t col = 0; col < 10; ++col) {
        if (mtx::kMatrix[row][col] != nullptr) {
          key_index_[row][col] = static_cast<int>(controller_def_.add_button(mtx::kMatrix[row][col], "Keyboard"));
        }
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 5; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        p == 0 ? "Joystick (right port)" : "Joystick (left port)");
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    vdp_frame_end_ = vdp_.frame_dots();
    if (model_ == Model::Rs128) {
      // the RS128's RS232 board: a Z80 DART, its channels clocked by CTC channels 1 and 2's ZC/TO
      dart_ = std::make_unique<devices::Z80Dart>();
      dart_->set_transmit_listener(
          [](void* context, int channel, std::uint8_t byte) {
            auto* m = static_cast<Mtx*>(context);
            if (m->printer_fitted_ && m->printed_.size() < kPrintedRoom) {
              m->printed_.push_back(byte);
            }
            (void)channel;
          },
          this);
      for (int channel = 0; channel < 2; ++channel) {
        // MAME's mtx.cpp does not wire modem lines; the Z80 DART takes CTS and DCD active when ready.
        dart_->set_cts(channel, printer_fitted_);
        dart_->set_dcd(channel, printer_fitted_);
      }
      ctc_.set_zero_count_listener(
          [](void* context, int channel, std::int64_t) {
            auto* m = static_cast<Mtx*>(context);
            if (channel == 1 || channel == 2) {
              m->dart_->clock(channel - 1);
            }
          },
          this);
    }
    ctc_.set_trigger_clock(1, kBaudDivider, 0);
    ctc_.set_trigger_clock(2, kBaudDivider, 0);
    synth_.set_rates(kCpuHz, kAudioSampleRate);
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
      reset_machine(); // the machine comes out of reset as the keys are let go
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

    const auto frame_end = cycle_of(vdp_frame_end_) - frame_base_;
    while (cpu_.TotalExecutedCycles < frame_end) {
      if (now() >= next_sync_) {
        sync();
      }
      if (reset_held_) {
        // the reset keys held: the CPU waits; the rest of the machine runs on
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      cpu_.ExecuteOne();
    }
    sync();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
    if (sdx_) {
      sdx_->catch_up(now());
    }
    if (crt80_) {
      crt80_->render(counters_.frame);
    }
    if (composite_ && flags.render_video && !show_monitor()) {
      decode_tv();
    }
    sn_catch_up(now());
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    sn_cycle_ -= frame_end;
    vdp_frame_end_ += vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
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

  [[nodiscard]] bool show_monitor() const {
    return crt80_ && (screen_ == Screen::Monitor || (screen_ == Screen::Auto && crt80_->programmed()));
  }

  [[nodiscard]] VideoView video() const override {
    if (show_monitor()) {
      // the monitor: 640 dots across a 4:3 picture
      const int h = crt80_->height();
      return {crt80_->pixels(),   mtx::Crt80::kWidth, h,
              mtx::Crt80::kWidth, mtx::Crt80::kWidth, mtx::Crt80::kWidth * 3 / 4};
    }
    // a TMS9929A dot is 236/171 of a square pixel at PAL's 576 lines (7.375 MHz): 284 dots show 4:3 with 294 lines
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto* pixels = composite_ && !decoded_.empty() ? decoded_.data() : vdp_.pixels();
    return {pixels, w, h, w, w * 236 * 2 / 171, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    // 5.34375 MHz / (342 x 313)
    return Rational{static_cast<std::uint64_t>(kCpuHz * kDotsPerCycleNum),
                    static_cast<std::uint64_t>(kDotsPerCycleDen * vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    composite_ = s.get_string("signal") == "Composite";
    if (composite_) {
      devices::TvDecoder::Params p;
      p.standard = devices::TvDecoder::Standard::Pal;
      p.subcarrier_num = kSubcarrierNum; // 4.43 MHz against 5.34 MHz dots
      p.subcarrier_den = kSubcarrierDen;
      p.pixel_hz = 5'343'750.0;
      p.luma_hz = 3'000'000.0; // through the TV's tuner
      p.chroma_hz = 800'000.0;
      p.delay_line = true;
      p.chroma_scale = 1.0f;
      decoder_.set_params(p);
      const auto size =
          static_cast<std::size_t>(Tms9918::kVisibleWidth) * static_cast<std::size_t>(vdp_.visible_lines());
      sig_y_.resize(size); // (room made here: run_frame allocates nothing)
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
    const auto& screen = s.get_string("screen");
    screen_ = screen == "TV" ? Screen::Tv : screen == "Monitor" ? Screen::Monitor : Screen::Auto;
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    sn_.set_volume(static_cast<int>(s.get_int("sound_volume")));
    for (int ch = 0; ch < 4; ++ch) {
      sn_.set_channel_gain(ch, static_cast<int>(s.get_int("gain_" + std::to_string(ch))));
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("mtx", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("iobyte", iobyte_);
        ar.sync("subpage", subpage_);
        ar.sync("drive", drive_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_strobe", printer_strobe_);
        ar.sync("tape_out", tape_out_);
        ar.sync("tape_level", tape_level_);
        ar.sync("last_bus", last_bus_);
        ar.sync("last_fetch", last_fetch_);
        ar.sync("ack_vector", ack_vector_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("ram", std::span(ram_));
        // a .RUN program still waiting for BASIC (kept whole: it is small) and which ROM board is in
        ar.sync("run_pending", run_pending_);
        ar.sync_vector("run_image", run_image_);
        std::uint64_t rom_hash =
            rom_[2].data() == high_.data() || rom_name_.empty() ? 0 : fnv1a64(std::as_bytes(std::span(rom_[2])));
        const auto mine = rom_hash;
        ar.sync("rom_board", rom_hash);
        if (ar.is_reading() && rom_hash != mine) {
          throw emu::StateError("this state has a different ROM board in slot 2");
        }
        if (ar.is_reading()) {
          page();
        }
      });
      if (sdx_) {
        ar.section("disks", 1, [&] {
          sdx_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "mtx/disk" + std::to_string(d + 1));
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
      if (crt80_) {
        crt80_->sync_state(ar);
      }
      if (cfx_) {
        cfx_->sync_state(ar);
      }
      if (!sidisc_.empty()) {
        ar.section("silicon_disc", 1, [&] {
          ar.sync("ptr", sidisc_ptr_.front());
          if (sidisc_ptr_.size() > 1) {
            ar.sync_array("ptrs", std::span(sidisc_ptr_).subspan(1));
          }
          ar.sync_array("data", std::span(sidisc_));
        });
      }
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "mtx/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
        stream_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      ctc_.sync_state(ar);
      if (dart_) {
        dart_->sync_state(ar);
      }
      vdp_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const { return read_[a >> 13][a & (kRomSize - 1)]; }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true); // (the debugger's Write watchpoints)
    }
    const auto slot = static_cast<std::size_t>(a >> 13);
    if (slot == 0 && (iobyte_ & 0x80) == 0) {
      // a write to the OS ROM's 8K in ROM mode sets the ROM board's subpage
      subpage_ = v;
      page();
      return;
    }
    write_[slot][a & (kRomSize - 1)] = v;
  }

  std::uint8_t in(std::uint16_t port) {
    const auto t = now();
    switch (port & 0xFF) {
    case 0x00: // the printer's strobe (raised: MEMU's sense)
      printer_strobe_ = true;
      return 0xFF;
    case 0x01: {
      const auto v = vdp_.read_data(dot_of(t));
      next_sync_ = t;
      return v;
    }
    case 0x02: {
      const auto v = vdp_.read_status(dot_of(t));
      next_sync_ = t; // (the interrupt line may have dropped)
      return v;
    }
    case 0x03:
      // the sound chip's strobe: the byte latched at port 6 goes into the SN76489A. Nothing drives the bus: the
      // CPU reads what was last on it (IN A,(3) reads 3, as Pothole Pete relies on, MEMU found)
      sn_catch_up(t);
      sn_write_ = true;
      return last_bus_;
    case 0x04: {
      // the printer's status (BUSY, /ERROR, PE, SLCT); the strobe falls, and a byte strobed goes out
      if (printer_strobe_ && printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(printer_data_);
      }
      printer_strobe_ = false;
      return printer_fitted_ ? 0x0A : 0x04;
    }
    case 0x05:
    case 0x06: {
      polled_ = true;
      std::uint16_t sense = 0x3FF;
      for (std::size_t row = 0; row < 8; ++row) {
        if ((drive_ & (1u << row)) == 0) {
          sense &= matrix_[row];
        }
      }
      if ((port & 0xFF) == 0x05) {
        return static_cast<std::uint8_t>(sense);
      }
      // columns 8 and 9, the country code; bits 4-7 read 0 (MEMU, after Claus Baekkel)
      return static_cast<std::uint8_t>(((sense >> 8) & 0x03) | country_);
    }
    case 0x08:
    case 0x09:
    case 0x0A:
    case 0x0B:
      return ctc_.read(port & 3, t);
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      if (dart_) {
        ctc_.run_to(t);
        const auto v = dart_->read((port >> 1) & 1, (port & 1) != 0);
        next_sync_ = t;
        return v;
      }
      return 0xFF;
    default: {
      if (const auto unit = silicon_unit(port); unit < sidisc_ptr_.size()) {
        return read_silicon(unit, port & 3);
      }
      std::uint8_t v = 0xFF;
      if (cfx_ && cfx_->read(port & 0xFF, v)) {
        return v;
      }
      if (sdx_ && sdx_->read(port & 0xFF, t, v)) {
        return v;
      }
      if (crt80_ && crt80_->read(port & 0xFF, v)) {
        return v;
      }
      return 0xFF;
    }
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = now();
    switch (port & 0xFF) {
    case 0x00:
      iobyte_ = v;
      page();
      return;
    case 0x01:
      vdp_.write_data(v, dot_of(t));
      next_sync_ = t;
      return;
    case 0x02:
      vdp_.write_control(v, dot_of(t));
      next_sync_ = t;
      return;
    case 0x03: { // the cassette output (bit 0)
      const bool level = (v & 1) != 0;
      if (level != tape_out_) {
        tape_out_ = level;
        deck_.record_level(level, t);
      }
      return;
    }
    case 0x04:
      printer_data_ = v;
      return;
    case 0x05:
      drive_ = v;
      return;
    case 0x06:
      sound_latch_ = v;
      return;
    case 0x08:
    case 0x09:
    case 0x0A:
    case 0x0B:
      ctc_.write(port & 3, v, t);
      next_sync_ = t;
      return;
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F:
      if (dart_) {
        ctc_.run_to(t);
        dart_->write((port >> 1) & 1, (port & 1) != 0, v);
      }
      next_sync_ = t;
      return;
    case 0x1F:
      // the cassette's remote motor: &AA on, &55 off (MTX BASIC's LOAD and SAVE switch it round each record)
      if (auto_tape_ && tape_loaded()) {
        if (v == 0xAA && !tape_playing() && !deck_.recording()) {
          tape_play();
        } else if (v == 0x55 && tape_playing()) {
          tape_stop();
        }
        next_sync_ = t;
      }
      return;
    default:
      if (const auto unit = silicon_unit(port); unit < sidisc_ptr_.size()) {
        write_silicon(unit, port & 3, v);
        return;
      }
      if (cfx_ && cfx_->write(port & 0xFF, v)) {
        return;
      }
      if (sdx_ && sdx_->write(port & 0xFF, v, t)) {
        return;
      }
      if (crt80_) {
        crt80_->write(port & 0xFF, v);
      }
      return;
    }
  }

private:
  // ---- the Silicon Discs, at ports &50 to &5F ----

  // Which one a port belongs to; past the last where it is none's.
  static std::size_t silicon_unit(std::uint16_t port) {
    return (port & 0xF0) == 0x50 ? (port >> 2) & 3U : ~std::size_t{0};
  }
  std::uint8_t& silicon_byte(std::size_t unit) {
    auto& at = sidisc_ptr_[unit];
    if (at >= sidisc_size_) {
      at = 0;
    }
    return sidisc_[unit * sidisc_size_ + at++];
  }
  // The sector's address (128-byte sectors) reads back; the last port is the data, stepping on.
  std::uint8_t read_silicon(std::size_t unit, int port) {
    switch (port) {
    case 0:
      return static_cast<std::uint8_t>(sidisc_ptr_[unit] >> 7);
    case 1:
      return static_cast<std::uint8_t>(sidisc_ptr_[unit] >> 15);
    case 2:
      return 0xFF;
    default:
      return silicon_byte(unit);
    }
  }
  // Setting either byte of the sector's address starts at the sector's first byte (MEMU's reading).
  void write_silicon(std::size_t unit, int port, std::uint8_t v) {
    auto& at = sidisc_ptr_[unit];
    switch (port) {
    case 0:
      at = (at & ~0x7FFFu) | (static_cast<std::uint32_t>(v) << 7);
      break;
    case 1:
      at = (at & ~0x7F807Fu) | (static_cast<std::uint32_t>(v) << 15);
      break;
    case 2:
      return;
    default:
      silicon_byte(unit) = v;
      return;
    }
    at &= ~0x7Fu;
  }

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
      return static_cast<TapeDeckStatus*>(this);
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
    case ServiceId::DriveActivity:
      return sdx_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return sdx_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the TV: the TMS9929A's Y, R-Y and B-Y levels (its data manual's, in hundredths of the luminance's swing,
  // the colour differences about 47) as a PAL encoder puts them on the subcarrier, and a TV's decoding ----
  static constexpr int kSubcarrierNum = 53, kSubcarrierDen = 64; // 4.4336 / 5.34375 = 0.8297, about 53/64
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
      // (U and V scaled so the decoder's matrix gives back R = Y + (R-Y), B = Y + (B-Y) on a flat field)
      sig_y_[i] = static_cast<float>(l[0]) / 100.0f;
      sig_u_[i] = static_cast<float>(l[2] - 47) / 100.0f * (0.493111f / 1.772f);
      sig_v_[i] = static_cast<float>(l[1] - 47) / 100.0f * (0.877283f / 1.402f);
    }
    const double ratio = static_cast<double>(kSubcarrierNum) / kSubcarrierDen;
    const double per_line = std::fmod(Tms9918::kLineDots * ratio, 1.0);
    const double per_frame = std::fmod(per_line * vdp_.lines(), 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (counters_.frame & 1) != 0,
                    decoded_.data(), w);
  }

  // ---- the devices' clocks, brought up to the CPU ----

  // Everything that runs beside the CPU, up to now: the CTC's timers, the video chip (its interrupt is CTC
  // channel 0's trigger), the tape (each edge a pulse on channel 3's), and the interrupt line.
  void sync() {
    const auto t = now();
    ctc_.run_to(t);
    vdp_.run_to(dot_of(t));
    ctc_.set_trigger(0, !vdp_.interrupt(), t); // (the /INT pin: low while the chip interrupts)
    std::int64_t tape_next = Z80Ctc::kNever;
    if (using_stream_) {
      if (stream_.playing()) {
        const bool level = stream_.level(t);
        if (level != tape_level_) {
          tape_level_ = level;
          ctc_.pulse_trigger(3, t);
        }
        tape_next = std::max(stream_.next_edge(), t + 1);
      }
    } else if (deck_.playing()) {
      const bool level = deck_.ear_bit(t);
      if (level != tape_level_) {
        tape_level_ = level;
        ctc_.pulse_trigger(3, t);
      }
      const auto to_edge = deck_.cycles_to_next_edge(t);
      if (to_edge >= 0) {
        tape_next = t + std::max<std::int64_t>(to_edge, 1);
      }
    }
    cpu_.FlagI = interrupt_line();
    next_sync_ = least(ctc_.next_event(), cycle_of(vdp_.next_event()), tape_next);
    next_sync_ = std::max(next_sync_, t + 1);
  }

  // The SN76489A runs on the 4 MHz clock divided by 16: it takes the latched byte on the tick after the strobe.
  void sn_catch_up(std::int64_t t) {
    while (frame_base_ + sn_cycle_ + 16 <= t) {
      sn_cycle_ += 16;
      const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(sn_cycle_, 0));
      if (sn_write_ && chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
        chip_log_.push_back({at, SoundChipLog::Kind::Sn76489, 0, sound_latch_});
      }
      sn_.tick(sn_write_, sound_latch_, synth_, at);
      sn_write_ = false;
    }
  }

  // ---- the interrupt daisy chain: the CTC alone (the RS128's DART comes after it) ----

  void acknowledge() {
    ctc_.run_to(now());
    if (ctc_.interrupt_request()) {
      ack_vector_ = ctc_.acknowledge();
    } else if (dart_ && ctc_.ieo(true) && dart_->interrupt_request()) {
      ack_vector_ = dart_->acknowledge();
    } else {
      ack_vector_ = 0xFF; // (nothing answers: the bus floats)
    }
    cpu_.FlagI = interrupt_line();
    next_sync_ = now();
  }
  // /INT: the CTC's request, or the DART's when the CTC's IEO lets it through.
  [[nodiscard]] bool interrupt_line() const {
    return ctc_.interrupt_request() || (dart_ && ctc_.ieo(true) && dart_->interrupt_request());
  }
  void reti() {
    // the first device in the chain with a channel in service takes it
    if (!ctc_.ieo(true) || !dart_) {
      ctc_.reti();
    } else {
      dart_->reti();
    }
    next_sync_ = now();
  }

  // ---- power and reset ----

  void power_on() {
    // RAM at power-on: a fixed pattern (&00 and &FF in alternate 256-byte runs), so runs repeat
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x100) == 0 ? 0x00 : 0xFF;
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    sn_.reset(false);
    ctc_.reset();
    subpage_ = 0;
    reset_machine();
  }

  // The reset keys: the CPU and the CTC are reset and the memory map goes back to ROM mode, page 0 (MAME's).
  void reset_machine() {
    cpu_.ResetLine();
    ctc_.reset();
    if (dart_) {
      dart_->reset();
      for (int channel = 0; channel < 2; ++channel) {
        dart_->set_cts(channel, printer_fitted_);
        dart_->set_dcd(channel, printer_fitted_);
      }
    }
    if (cfx_) {
      cfx_->reset();
    }
    if (sdx_) {
      sdx_->reset(now());
    }
    if (crt80_) {
      crt80_->reset();
    }
    iobyte_ = 0;
    page();
    next_sync_ = now();
  }

  // ---- the memory map (port 0, the IOBYTE; the Operators Manual's rules, as MEMU implements them) ----
  //
  // ROM mode (bit 7 clear): &0000-&1FFF the OS ROM, &2000-&3FFF ROM R (bits 4-6), &4000-&BFFF RAM page P
  // (bits 0-3) as 16K blocks 2P+2 (&4000) and 2P+1 (&8000). CP/M mode (bit 7 set): &0000-&BFFF all RAM, blocks
  // 3, 2 and 1 for page 0, else 3P+1, 3P+2 and 3P+3. &C000-&FFFF is block 0 always. A block not fitted reads &FF.
  void map_block(std::size_t section, int block) {
    for (std::size_t half = 0; half < 2; ++half) {
      const auto s = section * 2 + half;
      if (block < blocks_) {
        auto* p = ram_.data() + static_cast<std::size_t>(block) * kBlock + half * kRomSize;
        read_[s] = p;
        write_[s] = p;
      } else {
        read_[s] = high_.data();
        write_[s] = vapour_.data();
      }
    }
  }

  void page() {
    const int p = iobyte_ & 0x0F;
    map_block(3, 0);
    if ((iobyte_ & 0x80) != 0) {
      if (p == 0) {
        map_block(0, 3);
        map_block(1, 2);
        map_block(2, 1);
      } else {
        map_block(0, 3 * p + 1);
        map_block(1, 3 * p + 2);
        map_block(2, 3 * p + 3);
      }
      return;
    }
    read_[0] = os_.data();
    write_[0] = vapour_.data();
    read_[1] = rom_page((iobyte_ >> 4) & 7);
    write_[1] = vapour_.data();
    map_block(1, 2 * p + 2);
    map_block(2, 2 * p + 1);
  }

  [[nodiscard]] const std::uint8_t* rom_page(int r) const {
    const auto& rom = rom_[static_cast<std::size_t>(r)];
    if (rom.size() <= kRomSize) {
      return rom.data();
    }
    // a ROM board with subpages (ROM 2): 8K each, chosen by the last write to the OS ROM's space
    const auto pages = rom.size() / kRomSize;
    return rom.data() + (subpage_ % pages) * kRomSize;
  }

  // ---- input ----

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < 8; ++row) {
      std::uint16_t bits = 0x3FF;
      for (std::size_t col = 0; col < 10; ++col) {
        const int i = key_index_[row][col];
        if (i >= 0 && input.pressed(static_cast<std::size_t>(i))) {
          bits = static_cast<std::uint16_t>(bits & ~(1u << col));
        }
      }
      matrix_[row] = bits;
    }
    const auto held = [&](std::size_t p, std::size_t b) { return input.pressed(stick_index_[p][b]); };
    if (right_stick_) {
      // the right port: the cursor keys and HOME, column 7 of rows 2 (up), 3 (left), 4 (right), 5 (fire), 6 (down)
      const std::array<std::pair<std::size_t, std::size_t>, 5> map = {{{2, 0}, {6, 1}, {3, 2}, {4, 3}, {5, 4}}};
      for (const auto& [row, b] : map) {
        if (held(0, b)) {
          matrix_[row] = static_cast<std::uint16_t>(matrix_[row] & ~0x80u);
        }
      }
    }
    if (left_stick_) {
      // the left port: row 7, left 0, right 1, up 2, down 3, fire 8
      const std::array<std::pair<unsigned, std::size_t>, 5> map = {{{2, 0}, {3, 1}, {0, 2}, {1, 3}, {8, 4}}};
      for (const auto& [bit, b] : map) {
        if (held(1, b)) {
          matrix_[7] = static_cast<std::uint16_t>(matrix_[7] & ~(1u << bit));
        }
      }
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Mtx* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  // The tape is a deck of records (WAV, CSW, TZX), or a .MTX file played as a stream (mtx_tape.h).
  [[nodiscard]] bool tape_loaded() const { return using_stream_ ? stream_.loaded() : deck_.loaded(); }
  [[nodiscard]] bool tape_playing() const { return using_stream_ ? stream_.playing() : deck_.playing(); }
  void tape_play() {
    if (using_stream_) {
      stream_.play(now());
    } else {
      deck_.play();
    }
    next_sync_ = now();
  }
  void tape_stop() {
    if (using_stream_) {
      stream_.stop(now());
    } else {
      deck_.stop(false); // (a transport running down: the gap after a record is still there)
    }
    next_sync_ = now();
  }

  void tape_button(int b) {
    if (using_stream_) {
      switch (b) {
      case 0:
        stream_.play(now());
        break;
      case 1:
        stream_.stop(now());
        break;
      case 2:
      case 4:
        stream_.rewind();
        break;
      default:
        break;
      }
      next_sync_ = now();
      return;
    }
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
    using_stream_ = e != nullptr && !e->value.mtx.empty();
    stream_.eject();
    deck_.eject();
    if (e != nullptr) {
      if (using_stream_) {
        stream_.load(e->value.mtx);
      } else {
        deck_.load(e->value.blocks);
      }
    }
    next_sync_ = now();
  }

  // Flash loading: at the ROM's record reader (&0AAE: LD A,D : OR E : RET Z; HL the destination, DE the
  // length) during a LOAD (&FD68 set, &FD67 clear: not a VERIFY, not a SAVE), with a .MTX file in, the bytes
  // come straight from the file where the head is, and the reader leaves through its own exit (&0B06: the CTC
  // reset, the motor off). The tape ends up where playing the records would have left it.
  static constexpr std::uint16_t kRecordReader = 0x0AAE, kRecordExit = 0x0B06;
  void on_exec_fetch(std::uint16_t a) {
    if (run_pending_ && a == kBasicKeyboard && (iobyte_ & 0xF0) == 0) [[unlikely]] {
      run_program();
    }
    if (flash_load_ && a == kRecordReader && (iobyte_ & 0x80) == 0 && read(kRecordReader) == 0x7A) [[unlikely]] {
      flash_load();
    }
    if (accelerate_ && (a == kEdgeWait || a == kEdgeTime) && (iobyte_ & 0x80) == 0) {
      accelerate(a);
    }
  }

  // Loader acceleration: the ROM's tape loader (&0A6B) waits for an edge (JR NC,$ at &0A70: the handler at &0A53
  // flips the carry), then times the next half-cycle by counting passes of DEC A : JP C,&0A72 (14 cycles each)
  // until the following edge. At the wait, the tape is moved on to just before its edge (the half it waits through
  // isn't timed); at the timing loop, the passes before the edge are made at once: A and R step as they would, and
  // the tape moves on by their time. The edge, the interrupt and the loop's last passes then happen as on the
  // machine, so every bit is read from the signal with the count it would have had.
  static constexpr std::uint16_t kEdgeWait = 0x0A70, kEdgeTime = 0x0A72;
  static constexpr int kPass = 14, kMargin = 40;
  void accelerate(std::uint16_t a) {
    if (!tape_playing() || !cpu_.IFF1() || cpu_.FlagI) {
      return;
    }
    const bool carry = (cpu_.Regs[Cpu::F] & 1) != 0;
    if (a == kEdgeWait
            ? (read(a) != 0x30 || read(a + 1) != 0xFE || carry)
            : (read(a) != 0x3D || read(a + 1) != 0xDA || read(a + 2) != 0x72 || read(a + 3) != 0x0A || !carry)) {
      return;
    }
    const auto t = now();
    const auto edge = tape_next_edge(t);
    if (edge == Z80Ctc::kNever || edge - t <= kMargin + kPass) {
      return;
    }
    if (a == kEdgeWait) {
      tape_advance(t, edge - t - kMargin);
    } else {
      const auto passes = (edge - t - kMargin) / kPass;
      const int r = cpu_.Regs[Cpu::R];
      cpu_.Regs[Cpu::A] = static_cast<std::uint8_t>(cpu_.Regs[Cpu::A] - passes);
      cpu_.Regs[Cpu::R] = static_cast<std::uint8_t>((r & 0x80) | ((r + 2 * passes) & 0x7F)); // two M1s a pass
      tape_advance(t, passes * kPass);
    }
    ++accelerated_;
    next_sync_ = t;
  }

  // The tape's next edge (CPU cycles), and the tape moved on by `cycles` short of it.
  [[nodiscard]] std::int64_t tape_next_edge(std::int64_t t) {
    if (using_stream_) {
      stream_.level(t);
      return stream_.next_edge();
    }
    const auto to_edge = deck_.cycles_to_next_edge(t);
    return to_edge < 0 ? Z80Ctc::kNever : t + to_edge;
  }
  void tape_advance(std::int64_t t, std::int64_t cycles) {
    if (using_stream_) {
      stream_.advance(t, cycles);
    } else {
      deck_.advance(t, cycles);
    }
  }

  void flash_load() {
    if (!using_stream_ || !stream_.loaded() || stream_.playing() || read(0xFD68) == 0 || read(0xFD67) != 0) {
      return;
    }
    const auto length = static_cast<std::size_t>(cpu_.reg16(Cpu::E, Cpu::D));
    if (length == 0 || stream_.position() + length > stream_.data().size()) {
      return; // (past the end: left to the ROM, which waits for a record that never comes, as on the machine)
    }
    auto dest = cpu_.reg16(Cpu::L, Cpu::H);
    for (const auto byte : stream_.take(length)) {
      write(dest, byte);
      dest = static_cast<std::uint16_t>(dest + 1);
    }
    cpu_.set_reg16(Cpu::L, Cpu::H, dest);
    cpu_.set_reg16(Cpu::E, Cpu::D, 0);
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, kRecordExit);
    ++flash_loads_;
    next_sync_ = now();
  }

  // ---- a .RUN file: a program put straight into memory and run (MEMU's and MAME's quickload) ----
  //
  // Its four-byte header gives where it goes and its length; the rest is the code. It goes in once MTX BASIC has
  // started (when BASIC first reads the keyboard, at &3627 in ROM 0, as MEMU waits for it), in ROM mode with page
  // 0, and runs from its first byte with interrupts as BASIC left them (as USER RUN does on the machine).
  static constexpr std::uint16_t kBasicKeyboard = 0x3627;

  void run_program() {
    run_pending_ = false;
    if (run_image_.size() < 4) {
      return;
    }
    const auto base = static_cast<std::uint16_t>(run_image_[0] | (run_image_[1] << 8));
    const auto length = static_cast<std::size_t>(run_image_[2] | (run_image_[3] << 8));
    iobyte_ = 0;
    page();
    for (std::size_t i = 0; i < length && 4 + i < run_image_.size(); ++i) {
      write(static_cast<std::uint16_t>(base + i), run_image_[4 + i]);
    }
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, base);
    next_sync_ = now();
  }

  // ---- MediaBay: the tape ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const { return sdx_ && (slot == 1 || slot == 2); }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    sdx_->drive(static_cast<int>(d)).disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (cfx_ && slot == cfx_slot_) {
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      cfx_->insert(std::move(image), std::move(name), hash);
      return 0;
    }
    if (slot == run_slot_) {
      static_cast<void>(devices::read_mtx_run(image));
      run_image_ = std::move(image);
      run_name_ = std::move(name);
      run_pending_ = true;
      next_sync_ = now();
      return 0;
    }
    if (slot == rom_slot_) {
      if (image.empty() || image.size() % kRomSize != 0 || image.size() > 256 * kRomSize) {
        throw std::runtime_error("Not an MTX ROM: a ROM board's image is 8K, or a multiple of it (its subpages)");
      }
      rom_[2] = std::move(image);
      rom_name_ = std::move(name);
      page();
      return 0;
    }
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = mtx::load_mtx_disk(image, name);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - 1;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this MTX");
    }
    TapeMedia media;
    const auto lower = [](std::string s) {
      std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return s;
    };
    const auto ext = lower(name.substr(name.rfind('.') == std::string::npos ? name.size() : name.rfind('.') + 1));
    try {
      if (ext == "mtx") {
        if (image.size() < 18) {
          throw std::runtime_error("Not an MTX tape: shorter than its name record");
        }
        media.mtx = image;
      } else {
        media.blocks = devices::read_tape(image);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(media));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == rom_slot_ && !index) {
      rom_[2] = high_;
      rom_name_.clear();
      page();
      return;
    }
    if (disk_slot(slot)) {
      sdx_->catch_up(now());
      disks_[slot - 1].set_current(index);
      load_drive(slot - 1);
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (cfx_ && slot == cfx_slot_) {
      cfx_->eject();
      return;
    }
    if (slot == rom_slot_ || slot == run_slot_) {
      if (slot == rom_slot_) {
        select(slot, std::nullopt);
      } else {
        run_name_.clear();
        run_image_.clear();
        run_pending_ = false;
      }
      return;
    }
    if (disk_slot(slot)) {
      auto& q = disks_[slot - 1];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - 1] = q.current();
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (cfx_ && slot == cfx_slot_) {
      return cfx_->loaded() ? std::vector<std::string>{cfx_->name()} : std::vector<std::string>{};
    }
    if (slot == rom_slot_) {
      return rom_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{rom_name_};
    }
    if (slot == run_slot_) {
      return run_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{run_name_};
    }
    if (disk_slot(slot)) {
      return disks_[slot - 1].names();
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (cfx_ && slot == cfx_slot_) {
      return cfx_->loaded() ? std::optional<std::size_t>(0) : std::nullopt;
    }
    if (slot == rom_slot_) {
      return rom_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    if (slot == run_slot_) {
      return run_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    if (disk_slot(slot)) {
      return disks_[slot - 1].current();
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - 1].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - 1].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || using_stream_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded() && !using_stream_
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (cfx_ && slot == cfx_slot_) {
      const auto* img = cfx_->image();
      if (img == nullptr || index != 0 || img->written_sectors() == 0) {
        return std::nullopt;
      }
      const auto dot = cfx_->name().rfind('.');
      return Written{img->contents(), dot == std::string::npos ? std::string("img") : cfx_->name().substr(dot + 1)};
    }
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - 1];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *q.entries()[index].value;
      if (auto captured = devices::written_capture(disk, q.entries()[index].name)) {
        return captured;
      }
      if (q.entries()[index].name.ends_with(".dsk")) {
        return Written{devices::edsk_from_flux(disk), "dsk"};
      }
      return devices::checked_disk(disk, mtx::mfloppy_from_flux(disk), "mfloppy",
                                   [](auto d) { return mtx::load_mtx_disk(d, "disk.mfloppy"); });
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    if (const auto* entry = tapes_.current_entry()) {
      const auto dot = entry->name.rfind('.');
      if (dot != std::string::npos) {
        std::string ext = entry->name.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == "mtx") {
          if (const auto image = mtx::write_mtx_tape(deck_.blocks())) {
            return Written{*image, "mtx"};
          }
        }
      }
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return tape_loaded(); }
  [[nodiscard]] bool playing() const override { return tape_playing(); }
  [[nodiscard]] int current_block() const override { return using_stream_ ? 0 : deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    if (using_stream_) {
      const auto name = mtx::mtx_tape_name(stream_.data());
      return {(name.empty() ? std::string("MTX file") : "MTX file: " + name) + ", " +
              std::to_string(stream_.data().size()) + " bytes"};
    }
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
  // (a .MTX file: its bytes at about 3 periods a bit, its records' leaders aside)
  [[nodiscard]] double position_seconds() const override {
    if (using_stream_) {
      return static_cast<double>(stream_.position()) * 24.0 * kPeriodSeconds;
    }
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    if (using_stream_) {
      return static_cast<double>(stream_.data().size()) * 24.0 * kPeriodSeconds;
    }
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  static constexpr double kPeriodSeconds = static_cast<double>(mtx::kPeriodCycles) / kCpuHz;
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveActivity and DiskInfo: the SDX's drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < sdx_->drive_count(); ++d) {
      const auto& drive = sdx_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return sdx_->drive_count(); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = sdx_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = sdx_->drive(drive).disk.get();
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

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return tape_playing() || (sdx_ && sdx_->busy()); }
  [[nodiscard]] std::string light_label() const override { return sdx_ && sdx_->busy() ? "Disk" : "Tape"; }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return mtx::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"mtx"}; }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = kCpuHz;
    c.sn_feedback = 0x0003; // (the SN76489A: the AN's taps, its output two stages later: the same sequence)
    c.sn_width = 15;
    c.sn_flags = 1;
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
    if (chip != SoundChipLog::Kind::Sn76489) {
      return {};
    }
    const auto b = sn_.restore_bytes();
    return {b.begin(), b.end()};
  }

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
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"IOBYTE", iobyte_, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    if (name == "A") {
      c.Regs[C::A] = v8;
      return true;
    }
    if (name == "F") {
      c.Regs[C::F] = v8;
      return true;
    }
    if (name == "AF") {
      c.set_reg16(C::F, C::A, v16);
      return true;
    }
    if (name == "BC") {
      c.set_reg16(C::C, C::B, v16);
      return true;
    }
    if (name == "DE") {
      c.set_reg16(C::E, C::D, v16);
      return true;
    }
    if (name == "HL") {
      c.set_reg16(C::L, C::H, v16);
      return true;
    }
    if (name == "IX") {
      c.set_reg16(C::Ixl, C::Ixh, v16);
      return true;
    }
    if (name == "IY") {
      c.set_reg16(C::Iyl, C::Iyh, v16);
      return true;
    }
    if (name == "SP") {
      c.set_reg16(C::SPl, C::SPh, v16);
      return true;
    }
    if (name == "PC") {
      c.set_reg16(C::PCl, C::PCh, v16);
      return true;
    }
    if (name == "I") {
      c.Regs[C::I] = v8;
      return true;
    }
    if (name == "R") {
      c.Regs[C::R] = v8;
      return true;
    }
    if (name == "IOBYTE") {
      iobyte_ = static_cast<std::uint8_t>(v8);
      page();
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t a) { return read(a); };
  }

  // ---- MemoryDomains: RAM, the ROMs, the CPU's view, the video RAM ----

  struct SystemBusDomain final : MemoryDomain {
    Mtx* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->read(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto s = static_cast<std::size_t>((a & 0xFFFF) >> 13);
      if (m->write_[s] != m->vapour_.data()) {
        m->write_[s][a & (kRomSize - 1)] = v;
      }
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      os_domain_.rebind(os_);
      basic_domain_.rebind(rom_[0]);
      assem_domain_.rebind(rom_[1]);
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &os_domain_, &basic_domain_, &assem_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Cpu cpu_;
  Z80Ctc ctc_;
  std::unique_ptr<devices::Z80Dart> dart_;
  std::vector<std::uint8_t> sidisc_;      // the Silicon Discs' RAM (when fitted), one after the other
  std::uint32_t sidisc_size_ = 0;         // of each
  std::vector<std::uint32_t> sidisc_ptr_; // where each is
  Tms9918 vdp_{Tms9918::Model::Tms9929A, 16384};
  devices::Sn76489 sn_;
  devices::StereoSynth synth_;
  Model model_ = Model::Mtx512;
  int blocks_ = 4;
  std::vector<std::uint8_t> ram_, os_, vapour_, high_;
  std::array<std::vector<std::uint8_t>, 8> rom_;
  std::array<const std::uint8_t*, 8> read_{};
  std::array<std::uint8_t*, 8> write_{};
  std::uint8_t iobyte_ = 0, subpage_ = 0;
  std::uint8_t drive_ = 0xFF, country_ = 0;
  std::array<std::uint16_t, 8> matrix_{0x3FF, 0x3FF, 0x3FF, 0x3FF, 0x3FF, 0x3FF, 0x3FF, 0x3FF};
  bool right_stick_ = true, left_stick_ = true;
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  std::int64_t sn_cycle_ = 0; // the SN76489A has ticked up to here (in this frame's cycles)
  std::uint8_t printer_data_ = 0;
  bool printer_strobe_ = false;
  bool tape_out_ = false, tape_level_ = false;
  std::uint8_t last_bus_ = 0xFF, last_fetch_ = 0, ack_vector_ = 0xFF;
  std::int64_t frame_base_ = 0;    // the cycles of the frames before this one
  std::int64_t vdp_frame_end_ = 0; // the dot at which this frame ends
  std::int64_t next_sync_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the tape
  static constexpr std::size_t kTapeSlot = 0;
  // the ROM board in ROM slot 2 (media: its image), and a .RUN program waiting for BASIC
  std::size_t rom_slot_ = 0, run_slot_ = 0;
  std::string rom_name_, run_name_;
  std::vector<std::uint8_t> run_image_;
  bool run_pending_ = false;
  // the disk system (when fitted): the SDX, its drives' queues, and the 80-column board
  std::unique_ptr<mtx::Sdx> sdx_;
  std::unique_ptr<mtx::Crt80> crt80_;
  std::unique_ptr<mtx::Cfx> cfx_;
  std::size_t cfx_slot_ = 1000;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  // the TV's decoder (cosmetic: not state)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;
  enum class Screen { Auto, Tv, Monitor };
  Screen screen_ = Screen::Auto;
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, 4'000'000.0 / 3'500'000.0}; // tape timings are 3.5 MHz T-states
  struct TapeMedia {
    std::vector<std::uint8_t> mtx;          // a .MTX file (played as a stream)
    std::vector<devices::TapeBlock> blocks; // or a deck's records
  };
  MediaQueue<TapeMedia> tapes_;
  std::optional<std::size_t> in_deck_;
  mtx::MtxTapeStream stream_;
  bool using_stream_ = false; // (follows the medium in)
  bool auto_tape_ = true, flash_load_ = false, accelerate_ = true;
  std::uint64_t flash_loads_ = 0;
  std::uint64_t accelerated_ = 0; // (edges the loader acceleration skipped to: not state)
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 10>, 8> key_index_ = [] {
    std::array<std::array<int, 10>, 8> a{};
    for (auto& row : a) {
      row.fill(-1);
    }
    return a;
  }();
  std::array<std::array<std::size_t, 5>, 2> stick_index_{};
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
  ByteSpanDomain os_domain_{"OS ROM", {}, false};
  ByteSpanDomain basic_domain_{"BASIC ROM", {}, false};
  ByteSpanDomain assem_domain_{"Assembler ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"mtx", "wav", "csw", "tzx"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  const auto v = m->read(a);
  // RETI (ED 4D), seen on the bus by the daisy chain as the CPU fetches it
  if (v == 0x4D && m->last_fetch_ == 0xED) {
    m->reti();
  }
  m->last_fetch_ = v;
  m->last_bus_ = v;
  return v;
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  // the CPU's data reads (not its opcode fetches): the debugger's Read watchpoints
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  const auto v = m->read(a);
  m->last_bus_ = v;
  return v;
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  m->last_bus_ = v;
  m->write(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  const auto v = m->in(port);
  m->last_bus_ = v;
  return v;
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) {
  m->last_bus_ = v;
  m->out(port, v);
}
std::uint8_t Link::FetchDB() { return m->ack_vector_; }
void Link::IRQACKCallback() { m->acknowledge(); }
void Link::OnExecFetch(std::uint16_t a) {
  if (m->flash_load_ || m->run_pending_ || (m->accelerate_ && m->tape_playing())) [[unlikely]] {
    m->on_exec_fetch(a);
  }
}

class MtxFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Memotech ");
    presets.push_back({"mtx512-tape",
                       "Memotech MTX512 on cassette",
                       "The MTX512 with no disk system.",
                       {{"model", emu::SettingValue(std::string("MTX512"))},
                        {"disk_system", emu::SettingValue(std::string("None"))}}});
    presets.push_back({"mtx512-fdx",
                       "Memotech MTX512 with the FDX",
                       "The MTX512 with the FDX disk system and CP/M.",
                       {{"model", emu::SettingValue(std::string("MTX512"))},
                        {"disk_system", emu::SettingValue(std::string("FDX"))}}});
    presets.push_back({"rs128-silicon",
                       "Memotech RS128 with a Silicon Disc",
                       "The RS128 with a 512K Silicon Disc.",
                       {{"model", emu::SettingValue(std::string("RS128"))},
                        {"silicon_disc", emu::SettingValue(std::string("512K"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mtx",     "", "Memotech MTX", "Memotech MTX", "Vitrine contributors", "The Memotech MTX500, MTX512 and RS128.",
        "Memotech", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Texas Instruments TMS9929A", "Texas Instruments SN76489A", "64K",
         "cassette, disk (WD1793)"},
        {"MTX500", "", "", "", "32K", ""},
        {"RS128", "", "", "", "128K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"mtx.os",
         "MTX OS ROM (8K)",
         true,
         {{"3804503a58f0bcdea96bb6488833782ebd03976d", 8192, "OS ROM (mtx1a.9h, UK)", KnownDump::Status::Ideal},
          {"8c950051b830e5e0c41072d6bd893151acd3839d", 8192, "OS ROM MTX2A (German MTX500, primrosebank)",
           KnownDump::Status::Acceptable}}},
        {"mtx.basic",
         "MTX BASIC ROM (8K, ROM 0)",
         true,
         {{"c49782a82a7f068c1195cd967882ba9edd546eaf", 8192, "BASIC ROM (mtx1b.8h, UK)", KnownDump::Status::Ideal},
          {"3ec1f7f476a21ca3206012ded22198c020b47f7d", 8192, "BASIC ROM MTX2B (German MTX500, primrosebank)",
           KnownDump::Status::Acceptable}}},
        {"mtx.assem",
         "MTX assembler ROM (8K, ROM 1)",
         true,
         {{"d1882c4ea61a68b1715bd634ded5603e18a99c5f", 8192, "ASSEM ROM (mtx1c.10h)", KnownDump::Status::Ideal}}},
        {"mtx.sdx",
         "SDX ROM (8K, ROM 5: the SDX's BASIC extension, for the disk systems)",
         false,
         {{"96482bf5ef318d45aa7d329c6cfb27306c817f94", 8192, "SDX type 07 (MEMU's)", KnownDump::Status::Ideal},
          {"05c89db8e39ec3165b4620432f48e1d59abe10dd", 8192, "SDX BASIC type 07 (sdxbas07, MAME's)",
           KnownDump::Status::Acceptable},
          {"f08e6a8cffbb3ca39633be6e9958bec85d1e5981", 8192, "SDX BASIC type 03 (sdxbas03, MAME's)",
           KnownDump::Status::Acceptable},
          {"ac51a59bd7cd33b87bfd75c47f0aba3044d024ab", 8192,
           "SDX BASIC type 07, Memotech's own (checksum 1F97, primrosebank; MEMU's has Andy Key's fixes)",
           KnownDump::Status::Acceptable}}},
        {"mtx.cpm",
         "CP/M boot ROM (8K, ROM 4: boots CP/M from the SDX)",
         false,
         {{"1f2b9aa2178c937a357fc28b31a617ad47c8fee0", 8192, "CP/M boot type 07 (MEMU's)", KnownDump::Status::Ideal},
          {"c633ce1054b45afda53116e0c6e272a1ae6a2155", 8192, "SDX CP/M type 07 (sdxcpm07, MAME's)",
           KnownDump::Status::Acceptable}}},
        {"mtx.fdx",
         "FDX boot PROM (8K, ROM 4: the FDX's bootstrap, its FDCX1 disc handler and CP/M boot)",
         false,
         {{"0e83561dec5cdd6ca51d6b0854e29b4adeb545d8", 8192, "FDX01-V03, 6/4/84 (checksum C91E, primrosebank)",
           KnownDump::Status::Ideal},
          {"4671ee49bb96262b0468f7122a49bf2588170903", 8192, "FDX02-V03 (checksum E435, primrosebank)",
           KnownDump::Status::Acceptable}}},
        {"mtx.fdxbas",
         "FDX BASIC ROM (16K, two 8K builds; the first in ROM 5: the single-drive FDX's USER commands, type 03)",
         false,
         {{"e631ae09828ee61a46698548dee109bf8be06029", 16384, "Single-disk FDX (checksum 7E63, primrosebank)",
           KnownDump::Status::Ideal}}},
        {"mtx.cfx",
         "CFX ROM (up to 16K, ROM slots 4 and 5: for the CFX)",
         false,
         {{"704c67929ba44e878662db51cd34d49dd5c1d3be", 15381, "CFX (MEMU's)", KnownDump::Status::Ideal},
          {"3973016bbbd36ac958915e187f26816ec431ef87", 15100, "CFX Duo 15 build 153 (MAME's)",
           KnownDump::Status::Ideal},
          {"33a7f503a84602aaf93ba61f55a3e4d5dbb223ce", 15100, "CFX Duo 15 build 151 (MAME's)",
           KnownDump::Status::Acceptable},
          {"3e8dcc3d88158e0dc30d7d9ecec7e427883f7171", 16384, "CFX Duo 12 build 103 (MAME's)",
           KnownDump::Status::Acceptable}}},
        {"mtx.80col",
         "80-column board character PROMs (8K, graphics then alpha; or the 4K alpha alone; without them, MEMU's "
         "drawing of the characters)",
         false,
         {{"ff94cd006de82ec501647eb0bcc2fe36ec1b03bb", 8192,
           "the graphics and alpha PROMs together (80char_0743, checksum 0743, primrosebank)",
           KnownDump::Status::Ideal},
          {"f84883f79bed34501e5828336894fad929bddbb5", 4096, "80z_7a.bin (alpha, MAME's)", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mtx>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "MTX500") {
      return {{"ram", std::string("32")}};
    }
    if (model == "RS128") {
      return {{"ram", std::string("128")}};
    }
    return {{"ram", std::string("64")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key F3", "F3"},
        {"Key F4", "F4"},
        {"Key F5", "F5"},
        {"Key F6", "F6"},
        {"Key F7", "F7"},
        {"Key F8", "F8"},
        {"Key ESC", "Escape"},
        {"Key BS", "Backspace"},
        {"Key CTRL", "Left Ctrl, Right Ctrl"},
        {"Key Alpha Lock", "CapsLock"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key RET", "Return"},
        {"Key Space", "Space"},
        {"Key Line Feed", "Right Alt"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Backslash", "\\"},
        {"Key At", "["},
        {"Key Left Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Right Bracket", "#"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Underscore", "`"},
        // the editing pad: the PC's keypad, its arrows and its editing keys
        {"Key Page", "Keypad 7, Page Up"},
        {"Key EOL", "Keypad 8, End"},
        {"Key BRK", "Keypad 9"},
        {"Key TAB", "Keypad 4, Tab"},
        {"Key Up", "Keypad 5, Up"},
        {"Key DEL", "Keypad 6, Delete"},
        {"Key Left", "Keypad 1, Left"},
        {"Key Home", "Keypad 2, Home"},
        {"Key Right", "Keypad 3, Right"},
        {"Key INS", "Keypad 0, Insert"},
        {"Key Down", "Keypad ., Down"},
        {"Key CLS", "Keypad Enter"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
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

const emu::CoreFactory& mtx_factory() {
  static const MtxFactory factory;
  return factory;
}

} // namespace vitrine::cores
