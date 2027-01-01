// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/ausnz/super80.cpp, super80.h, super80_m.cpp and super80_v.cpp
//               (copyright-holders Robbbert; BSD-3-Clause)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Dick Smith Super-80 range (docs/super80.md). The machine is a Z80 at 2 MHz with 16K, 32K or 48K of RAM
// at &0000, 12K of monitor/BASIC ROM at &C000, and a keyboard scanned through a Z80 PIO:
//   port &F0  bit 0 cassette output, bit 1 cassette relay (0 = on), bit 2 screen on (0 = off, giving the CPU its
//             full 2 MHz), bit 3 speaker, bit 5 cassette LED; on the R and V, bit 2 banks video/colour RAM and
//             bit 4 banks character ROM/PCG RAM;
//   port &F1  the video page (&FE00 default) and character set bit;
//   port &F2  bit 0 the cassette input, bits 4-7 the four motherboard DIP switches;
//   ports &F8-&FB (and mirrors) the Z80 PIO.
// The original's picture is fetched by DMA in the display half of each frame, halting the CPU, so an effective
// 1 MHz unless the monitor turns the screen off. The R and V replace that with an MC6845 driving 2K of video and
// colour RAM and 2K of PCG RAM at &F000-&FFFF.

#include "cores/super80/super80.h"

#include "common/hash.h"
#include "cores/super80/disks.h"
#include "cores/super80/keyboard.h"
#include "cores/super80/start_disk.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/program/super80_ql/super80_ql.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;

// ---- clocks ----
// The 12 MHz crystal gives the Z80 2 MHz (/6) and the video dots 6 MHz (/2). The machine makes a 50 Hz PAL frame:
// 40,000 T-states on the original (the display steals half while the screen is on); the 6845 models' frame is
// 110 characters x 312 raster lines at the 12 MHz / 7 character clock, 40,040 T-states.
constexpr int kCpuHz = 2'000'000;
constexpr int kFrameCycles = 40'000;
constexpr int kCrtcFrameCycles = 40'040;
constexpr int kCrtcCharsPerLine = 110;
constexpr int kCrtcLines = 312;
constexpr int kCrtcCharClockNum = 6, kCrtcCharClockDen = 7; // character clocks per CPU T-state

// The original's raster (MAME's screen geometry) and the 6845's.
constexpr int kScreenWidth = 384, kScreenHeight = 240;
constexpr int kCrtcWidth = kCrtcCharsPerLine * 7, kCrtcHeight = kCrtcLines;

// ---- ports, in the low byte ----
constexpr std::uint8_t kPortF0Base = 0xE0, kPortMirrorMask = 0x14; // &E0/E4/F0/F4 and its neighbours

// ---- the models ----
enum class Model : int { V12, V22, ElGraphix, Colour, R, V };

bool is_6845(Model m) { return m == Model::R || m == Model::V; }
Model model_of(std::string_view id) {
  if (id == "super80d")
    return Model::V22;
  if (id == "super80e")
    return Model::ElGraphix;
  if (id == "super80m")
    return Model::Colour;
  if (id == "super80r")
    return Model::R;
  if (id == "super80v")
    return Model::V;
  return Model::V12;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the original Super-80 V1.2 (48K, green screen, half-speed video DMA), V2.2 (the "
               "second monitor/BASIC ROM), El Graphix 4 (256 characters), the colour board (Super-80M with the "
               "8R0/V3.7 ROM and colour RAM), or the 6845 machines: the Super-80R (VDUEB) and Super-80V (enhanced "
               "VDUEB with the PCG and banked video/colour RAM).",
               "super80",
               {{"super80", "Super-80 V1.2"},
                {"super80d", "Super-80 V2.2"},
                {"super80e", "Super-80 El Graphix 4"},
                {"super80m", "Super-80M (colour)"},
                {"super80r", "Super-80R (VDUEB, 6845)"},
                {"super80v", "Super-80V (enhanced VDUEB, 6845/PCG)"}});
    s.add_enum("ram", "RAM",
               "The RAM fitted: 16K, 32K or 48K at &0000. (The M and the 6845 machines have their own high "
               "RAM/VRAM as well.)",
               "48", {{"16", "16K"}, {"32", "32K"}, {"48", "48K"}});
    s.add_enum("bios", "Monitor ROM version",
               "Which monitor/BASIC ROM of the model: the model's own by default, or another version MAME offers "
               "(the V2.2 and its MDS variants, the 8R0/V3.7/8R2-8R5 for the M, the MCE original/upgraded for the "
               "R).",
               "Automatic",
               {{"Automatic", "Automatic (the model's)"},
                {"V1.2", "V1.2"},
                {"V2.2", "V2.2"},
                {"MDS", "MDS (original)"},
                {"MDSUpgraded", "MDS (upgraded)"},
                {"ElGraphix4", "El Graphix 4"},
                {"8R0", "8R0"},
                {"V3.7", "V3.7"},
                {"8R2", "8R2"},
                {"8R3", "8R3"},
                {"8R4", "8R4"},
                {"8R5", "8R5"},
                {"MCE", "MCE (original)"},
                {"MCEUpgraded", "MCE (upgraded)"},
                {"V3.7v", "V3.7v"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the monitor's cassette loader waits for the next edge of the signal, the tape is moved on to "
               "just before it, every bit still read from the waveform with the count it would have had. Off, "
               "tapes load in real time.",
               true);
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape runs as the monitor turns the cassette relay on (port &F0 bit 1 low) and stops when it "
               "turns it off.",
               true);
    s.add_bool("autorun", "Autorun quickload",
               "A quickload image starts at &0000 as soon as it has been applied, as MAME's quickload does. Off, "
               "it is only placed in memory.",
               true);
    s.add_enum("disk_drives", "Disk drives",
               "The 5.25-inch drives fitted to the R or V's disk board: two or four.",
               "2", {{"2", "Two"}, {"4", "Four"}})
        .for_models({"super80r", "super80v"});
    s.add_bool("switch_a", "DIP switch A", "Motherboard DIP switch A (port &F2 bit 4; low when on).", true);
    s.add_bool("switch_b", "DIP switch B", "Motherboard DIP switch B (port &F2 bit 5; low when on).", false);
    s.add_bool("switch_c", "DIP switch C", "Motherboard DIP switch C (port &F2 bit 6; low when on).", false);
    s.add_bool("switch_d", "DIP switch D", "Motherboard DIP switch D (port &F2 bit 7; low when on).", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Speaker volume", "Port &F0 bit 3's speaker.", 75, 0, 100);
    s.add_int("tape_volume", "Tape monitor volume", "The cassette signal heard through the speaker.", 50, 0, 100);
    s.add_enum("colour", "Picture",
               "The picture's colours: the black-and-white or green monitor, or on the colour board (Super-80M, "
               "R, V) the colour RAM in RGB or composite palettes. The original models show white or green.",
               "Green",
               {{"Green", "Green screen"},
                {"White", "White"},
                {"Composite", "Colour (composite palette)"},
                {"RGB", "Colour (RGB palette)"}});
    s.add_bool("swap_char_gens", "Swap character generators",
               "On the Super-80M, exchange the 256-character and 128-character sets (MAME's Swap CharGens switch; "
               "off is MAME's default).",
               false);
    return s;
  }();
  return schema;
}

// MAME's super80m_palette: the RGB set (0-15) and the composite set (16-31).
constexpr std::array<std::uint32_t, 16> kPaletteRgb{
    0xFF000000u, 0xFF000000u, 0xFF00007Fu, 0xFF0000FFu, 0xFF007F00u, 0xFF00FF00u, 0xFF007F7Fu, 0xFF00FFFFu,
    0xFF7F0000u, 0xFFFF0000u, 0xFF7F007Fu, 0xFFFF00FFu, 0xFF7F7F00u, 0xFFFFFF00u, 0xFFBFBFBFu, 0xFFFFFFFFu};
constexpr std::array<std::uint32_t, 16> kPaletteComposite{
    0xFF000000u, 0xFF808080u, 0xFF0000FFu, 0xFFFFFF80u, 0xFF00FF00u, 0xFFFF80FFu, 0xFF00FFFFu, 0xFFFF4040u,
    0xFFFF0000u, 0xFF008080u, 0xFFFF00FFu, 0xFF80FF80u, 0xFFFFFF00u, 0xFF000080u, 0xFFFFFFFFu, 0xFF000000u};

std::uint32_t palette_colour(int index) {
  const int i = index & 0x1F;
  return i < 16 ? kPaletteRgb[static_cast<std::size_t>(i)] : kPaletteComposite[static_cast<std::size_t>(i - 16)];
}

constexpr std::uint32_t kGreen = 0xFF00FF00u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

struct Setup {
  Model model = Model::V12;
  int ram_kb = 48;
  int disk_drives = 2;
  std::vector<std::uint8_t> rom;     // 12K: the three ROMs at &C000
  std::vector<std::uint8_t> chargen; // 1K, 2K, 4K or (Super-80M) 0x1800
  bool accelerate = true;
  bool auto_tape = true;
  bool autorun = true;
  bool switch_a = true, switch_b = false, switch_c = false, switch_d = true;
};

std::vector<std::uint8_t> need_firmware(const CoreCreateParams& params, const char* id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error(std::string("The Super-80 needs its firmware ") + id + " (see the firmware manager).");
  }
  return std::move(*data);
}

void append(std::vector<std::uint8_t>& out, std::vector<std::uint8_t> more) {
  out.insert(out.end(), more.begin(), more.end());
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.model = model_of(sync.get_string("model"));
  s.ram_kb = std::stoi(sync.get_string("ram"));
  s.disk_drives = sync.get_string("disk_drives") == "4" ? 4 : 2;
  s.accelerate = sync.get_bool("accelerate_loaders");
  s.auto_tape = sync.get_bool("auto_tape");
  s.autorun = sync.get_bool("autorun");
  s.switch_a = sync.get_bool("switch_a");
  s.switch_b = sync.get_bool("switch_b");
  s.switch_c = sync.get_bool("switch_c");
  s.switch_d = sync.get_bool("switch_d");
  // The monitor reads switches C and D to choose the RAM top (D on: 48K; D off, C on: 32K; D off, C off: 16K).
  // When the RAM size is set and the switches were left at their defaults, set them to match the RAM fitted.
  if (s.ram_kb != 48 && !s.switch_c && s.switch_d) {
    s.switch_c = s.ram_kb == 32;
    s.switch_d = false;
  }
  const std::string& bios = sync.get_string("bios");
  const auto common = [&] {
    s.rom.clear();
    append(s.rom, need_firmware(params, "super80.u26", 0x1000));
    append(s.rom, need_firmware(params, "super80.u33", 0x1000));
    append(s.rom, need_firmware(params, "super80.u42", 0x1000));
  };
  switch (s.model) {
  case Model::V12:
    common();
    s.chargen = need_firmware(params, "super80.u27", 0x400);
    break;
  case Model::V22:
    s.rom.clear();
    if (bios == "MDS") {
      append(s.rom, need_firmware(params, "super80d.mds.u26", 0x1000));
    } else if (bios == "MDSUpgraded") {
      append(s.rom, need_firmware(params, "super80d.mds_upgraded.u26", 0x1000));
    } else {
      append(s.rom, need_firmware(params, "super80d.u26", 0x1000));
    }
    append(s.rom, need_firmware(params, "super80.u33", 0x1000));
    append(s.rom, need_firmware(params, "super80.u42", 0x1000));
    s.chargen = need_firmware(params, "super80d.u27", 0x800);
    break;
  case Model::ElGraphix:
    s.rom.clear();
    append(s.rom, need_firmware(params, "super80e.u26", 0x1000));
    append(s.rom, need_firmware(params, "super80.u33", 0x1000));
    append(s.rom, need_firmware(params, "super80.u42", 0x1000));
    s.chargen = need_firmware(params, "super80e.u27", 0x1000);
    break;
  case Model::Colour: {
    s.rom.clear();
    if (bios == "V3.7") {
      append(s.rom, need_firmware(params, "super80m.v37.u26", 0x1000));
      append(s.rom, need_firmware(params, "super80m.v37.u33", 0x1000));
      append(s.rom, need_firmware(params, "super80m.v37.u42", 0x1000));
    } else if (bios == "8R2" || bios == "8R3" || bios == "8R4" || bios == "8R5") {
      const char* id = bios == "8R2"   ? "super80m.8r2.u26"
                       : bios == "8R3" ? "super80m.8r3.u26"
                       : bios == "8R4" ? "super80m.8r4.u26"
                                       : "super80m.8r5.u26";
      append(s.rom, need_firmware(params, id, 0x1000));
      append(s.rom, need_firmware(params, "super80m.8r0.u33", 0x1000));
      append(s.rom, need_firmware(params, "super80m.8r0.u42", 0x1000));
    } else {
      append(s.rom, need_firmware(params, "super80m.8r0.u26", 0x1000));
      append(s.rom, need_firmware(params, "super80m.8r0.u33", 0x1000));
      append(s.rom, need_firmware(params, "super80m.8r0.u42", 0x1000));
    }
    append(s.chargen, need_firmware(params, "super80e.u27", 0x1000));
    append(s.chargen, need_firmware(params, "super80d.u27", 0x800));
    break;
  }
  case Model::R:
    s.rom.clear();
    append(s.rom, bios == "MCEUpgraded" ? need_firmware(params, "super80r.u26s", 0x1000)
                                        : need_firmware(params, "super80r.u26", 0x1000));
    append(s.rom, need_firmware(params, "super80.u33", 0x1000));
    append(s.rom, need_firmware(params, "super80.u42", 0x1000));
    s.chargen = need_firmware(params, "super80r.ic24", 0x800);
    break;
  case Model::V:
    s.rom.clear();
    append(s.rom, need_firmware(params, "super80v.u26", 0x1000));
    append(s.rom, need_firmware(params, "super80v.u33", 0x1000));
    append(s.rom, need_firmware(params, "super80v.u42", 0x1000));
    s.chargen = need_firmware(params, "super80r.ic24", 0x800);
    break;
  }
  return s;
}

// The MC6845's pins (the Super-80R/V wire no interrupt from them).
struct CrtcListener {
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

class Super80;

struct Link {
  Super80* m;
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

class Super80 final : public Core,
                      private MemoryDomains,
                      private MediaBay,
                      private OnScreenKeyboard,
                      private DriveLight,
                      private TapeDeckStatus,
                      private Debuggable,
                      private Disassembler,
                      private Tracer,
                      private ExecHooks {
  friend struct Link;

public:
  explicit Super80(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}), deck_(tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0),
        synth_(2048), controller_def_("Super-80 Controller") {
    frame_cycles_ = is_6845(setup_.model) ? kCrtcFrameCycles : kFrameCycles;
    ram_.assign(static_cast<std::size_t>(setup_.ram_kb) * 1024, 0);
    high_ram_.fill(0);
    vram_.assign(0x3000, 0);
    original_pixels_.assign(static_cast<std::size_t>(kScreenWidth) * kScreenHeight, 0xFF000000u);
    crtc_pixels_.assign(static_cast<std::size_t>(kCrtcWidth) * kCrtcHeight, 0xFF000000u);

    pio_.in_pa = [] { return static_cast<std::uint8_t>(0xFF); };
    pio_.in_pb = [this] {
      polled_ = true;
      return keyboard_columns();
    };
    pio_.out_pa = [this](std::uint8_t value) {
      keylatch_ = value;
      pio_.port_b_write(keyboard_columns());
      cpu_.FlagI = pio_.interrupt_request();
    };
    pio_.int_callback = [this](bool state) { cpu_.FlagI = state; };

    for (const auto& k : super80::matrix_keys()) {
      key_index_.push_back(
          controller_def_.add_button(std::string("Key ") + (std::string(k.control).substr(4)), "Keyboard"));
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    if (is_6845(setup_.model)) {
      btn_start_disk_ = controller_def_.add_button("Start Disk", "Disk Drives");
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    media_slots_.push_back({"tape", "Tape", {"wav", "csw"}});
    quickload_slot_ = media_slots_.size();
    media_slots_.push_back({"quickload", "Quickload", {"ql", "bin"}, false});
    if (is_6845(setup_.model)) {
      disks_.emplace(kCpuHz, setup_.disk_drives);
      disks_->attach(disk_bay_);
      for (const MediaSlot& slot : disk_bay_.slots()) {
        media_slots_.push_back(slot);
      }
    }

    synth_.set_rates(static_cast<double>(kCpuHz), kAudioSampleRate);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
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
    if (disks_) {
      const bool down = input.pressed(btn_start_disk_);
      if (down && !start_disk_held_) {
        std::copy(super80::kStartDisk.begin(), super80::kStartDisk.end(), ram_.begin());
        cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0);
      }
      start_disk_held_ = down;
    }
    read_controls(input);
    polled_ = false;
    apply_due_quickload();

    while (cpu_.TotalExecutedCycles < frame_cycles_) {
      const std::int64_t before = cpu_.TotalExecutedCycles;
      if (reset_held_) {
        advance_time(1);
        continue;
      }
      if (steal_cycles() && screen_on() && before >= frame_cycles_ / 2) {
        advance_time(frame_cycles_ - before);
        continue;
      }
      if (disks_ && dma_cycle()) {
        advance_time(1);
        continue;
      }
      cpu_.ExecuteOne();
      advance_timers(before, cpu_.TotalExecutedCycles);
    }

    if (is_6845(setup_.model)) {
      render_crtc(flags.render_video);
    } else {
      render_original(flags.render_video);
    }
    const auto cycles = static_cast<std::uint32_t>(frame_cycles_);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_cycles_;
    frame_base_ += frame_cycles_;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    if (is_6845(setup_.model)) {
      return {crtc_pixels_.data(), kCrtcWidth, kCrtcHeight, kCrtcWidth, kCrtcWidth, kCrtcWidth * 3 / 4, 1};
    }
    return {original_pixels_.data(), kScreenWidth, kScreenHeight, kScreenWidth, kScreenWidth, kScreenWidth * 3 / 4, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(frame_cycles_)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    colour_ = s.get_string("colour");
    swap_char_gens_ = s.get_bool("swap_char_gens");
    speaker_amp_ = static_cast<int>(s.get_int("volume")) * 8000 / 100;
    tape_amp_ = static_cast<int>(s.get_int("tape_volume")) * 4000 / 100;
  }

  void sync_state(StateArchive& ar) override {
    ar.section("super80", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("boot_shadow", boot_shadow_);
        ar.sync("portf0", portf0_);
        ar.sync("last_portf0", last_portf0_);
        ar.sync("vidpg", vidpg_);
        ar.sync("current_charset", current_charset_);
        ar.sync("keylatch", keylatch_);
        ar.sync("key_pressed", key_pressed_);
        ar.sync("motor", motor_);
        ar.sync("tape_out", tape_out_);
        ar.sync("speaker_level", speaker_level_);
        ar.sync("speaker_output", speaker_output_);
        ar.sync("tape_monitor_level", tape_monitor_level_);
        ar.sync("cass_next_time", cass_next_time_);
        ar.sync("tape_ahead", tape_ahead_);
        ar.sync("key_phase", key_phase_);
        ar.sync("crtc_phase", crtc_phase_);
        ar.sync("ack_vector", ack_vector_);
        ar.sync("last_fetch", last_fetch_);
        ar.sync_array("cass_data", std::span(cass_data_));
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("keyboard", std::span(matrix_rows_));
        ar.sync_vector("ram", ram_);
        ar.sync_vector("vram", vram_);
        ar.sync_array("high_ram", std::span(high_ram_));
      });
      pio_.sync_state(ar);
      crtc_.sync_state(ar);
      cpu_.sync_state(ar);
      synth_.sync_state(ar);
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "super80/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
        quickloads_.sync_state(ar, "super80/quickload");
        ar.sync("quickload_pending", quickload_pending_);
        ar.sync("quickload_apply_at", quickload_apply_at_);
      });
      if (disks_ && ar.section_version() >= 2) {
        disks_->sync_state(ar);
        ar.sync("dma_wait", dma_wait_);
        ar.sync("start_disk_held", start_disk_held_);
      }
      if (ar.is_reading()) {
        std::fill(original_pixels_.begin(), original_pixels_.end(), 0xFF000000u);
        std::fill(crtc_pixels_.begin(), crtc_pixels_.end(), 0xFF000000u);
      }
    });
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (boot_shadow_ && a < 0xC000) {
      if (a < 0x3000) {
        return a < setup_.rom.size() ? setup_.rom[a] : 0xFF;
      }
      return 0xFF;
    }
    if (a < ram_.size()) {
      return ram_[a];
    }
    if (a >= 0xC000 && a < 0xF000) {
      return setup_.rom[a - 0xC000];
    }
    if (setup_.model == Model::Colour) {
      if (a >= 0xF000) {
        return high_ram_[static_cast<std::size_t>(a - 0xF000)];
      }
      return 0xFF;
    }
    if (is_6845(setup_.model) && a >= 0xF000 && a < 0xF800) {
      const auto off = static_cast<std::size_t>(a - 0xF000);
      if (setup_.model == Model::R) {
        return vram_[off];
      }
      return (portf0_ & 0x04) != 0 ? vram_[off] : vram_[off + 0x1000];
    }
    if (is_6845(setup_.model) && a >= 0xF800) {
      const auto off = static_cast<std::size_t>(a - 0xF800);
      if (setup_.model == Model::R) {
        return vram_[off + 0x0800];
      }
      if ((portf0_ & 0x04) == 0) {
        return vram_[off + 0x1800];
      }
      if ((portf0_ & 0x10) != 0) {
        return vram_[off + 0x0800];
      }
      return off < setup_.chargen.size() ? setup_.chargen[off] : 0xFF;
    }
    return 0xFF;
  }

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  void write(std::uint16_t a, std::uint8_t v) {
    if (a < ram_.size()) {
      ram_[a] = v;
      return;
    }
    if (a >= 0xC000 && a < 0xF000) {
      return; // ROM
    }
    if (setup_.model == Model::Colour) {
      if (a >= 0xF000) {
        high_ram_[static_cast<std::size_t>(a - 0xF000)] = v;
      }
      return;
    }
    if (!is_6845(setup_.model)) {
      return;
    }
    if (a >= 0xF000 && a < 0xF800) {
      const auto off = static_cast<std::size_t>(a - 0xF000);
      if (setup_.model == Model::R) {
        vram_[off] = v;
      } else if ((portf0_ & 0x04) != 0) {
        vram_[off] = v;
      } else {
        vram_[off + 0x1000] = v;
      }
      return;
    }
    if (a >= 0xF800) {
      const auto off = static_cast<std::size_t>(a - 0xF800);
      if (setup_.model == Model::R) {
        vram_[off + 0x0800] = v;
        vram_[off + 0x2800] = v;
        return;
      }
      if ((portf0_ & 0x04) == 0) {
        vram_[off + 0x1800] = v;
        return;
      }
      vram_[off + 0x0800] = v;
      if ((portf0_ & 0x10) != 0) {
        vram_[off + 0x2800] = v;
      }
    }
  }

  void poke_bus(std::uint16_t a, std::uint8_t v) { write(a, v); }

  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (low == 0x10 && is_6845(setup_.model)) {
      int value = 0xFF;
      crtc_.read_port(0x0200, value);
      return static_cast<std::uint8_t>(value);
    }
    if (low == 0x11 && is_6845(setup_.model)) {
      int value = 0xFF;
      crtc_.read_port(0x0300, value);
      return static_cast<std::uint8_t>(value);
    }
    if (disks_ && super80::DiskBoard::decodes(low)) {
      return disks_->read(low, now());
    }
    if (low == 0xDC || (setup_.model == Model::ElGraphix && low == 0xBC)) {
      return 0xFF; // centronics status: no printer fitted
    }
    if (static_cast<std::uint8_t>(low & ~kPortMirrorMask) == kPortF0Base + 2) {
      return portf2_read();
    }
    if ((low & 0xF8) == 0xF8) {
      const auto value = pio_.read_alt(low & 3);
      cpu_.FlagI = pio_.interrupt_request();
      return value;
    }
    return 0xFF;
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (low == 0x10 && is_6845(setup_.model)) {
      crtc_.write_port(0x0000, v);
      return;
    }
    if (low == 0x11 && is_6845(setup_.model)) {
      crtc_.write_port(0x0100, v);
      return;
    }
    if (disks_ && super80::DiskBoard::decodes(low)) {
      disks_->write(low, v, now());
      return;
    }
    if (low == 0xDC || (setup_.model == Model::ElGraphix && low == 0xBC)) {
      return; // centronics data/strobe (no printer)
    }
    if (static_cast<std::uint8_t>(low & ~kPortMirrorMask) == kPortF0Base) {
      portf0_write(v);
      return;
    }
    if (static_cast<std::uint8_t>(low & ~kPortMirrorMask) == kPortF0Base + 1) {
      vidpg_ = static_cast<std::uint16_t>((v & 0xFEu) << 8);
      current_charset_ = (v & 0x01) != 0;
      return;
    }
    if ((low & 0xF8) == 0xF8) {
      pio_.write_alt(low & 3, v);
      cpu_.FlagI = pio_.interrupt_request();
    }
  }

  // The DMA controller: true for a T-state in which it has the bus.
  bool dma_cycle() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    if (!disks_->dma_due(now())) {
      return false;
    }
    devices::Z80Dma& dma = disks_->dma();
    const std::uint8_t value = dma.source_io() ? in(dma.source()) : read(dma.source());
    if (dma.transfers()) {
      if (dma.destination_io()) {
        out(dma.destination(), value);
      } else {
        write(dma.destination(), value);
      }
    }
    dma_wait_ = dma.complete(value) - 1;
    return true;
  }

  // ---- the keyboard and PIO ----

  [[nodiscard]] std::uint8_t keyboard_columns() {
    std::uint8_t data = 0xFF;
    for (int i = 0; i < 8; ++i) {
      if ((keylatch_ & (1u << i)) == 0) {
        data = static_cast<std::uint8_t>(data & matrix_rows_[static_cast<std::size_t>(i)]);
      }
    }
    key_pressed_ = 3;
    return data;
  }

  void timer_k() {
    if (key_pressed_ != 0) {
      --key_pressed_;
    } else {
      pio_.port_b_write(keyboard_columns());
      cpu_.FlagI = pio_.interrupt_request();
    }
  }

  void read_controls(const InputFrame& input) {
    matrix_rows_.fill(0xFF);
    const auto keys = super80::matrix_keys();
    for (std::size_t i = 0; i < keys.size(); ++i) {
      if (input.pressed(key_index_[i])) {
        matrix_rows_[keys[i].row] = static_cast<std::uint8_t>(matrix_rows_[keys[i].row] & ~(1u << keys[i].bit));
      }
    }
  }

  // ---- ports ----

  [[nodiscard]] std::uint8_t dsw_value() const {
    std::uint8_t v = 0;
    if (!setup_.switch_a)
      v |= 0x10;
    if (!setup_.switch_b)
      v |= 0x20;
    if (!setup_.switch_c)
      v |= 0x40;
    if (!setup_.switch_d)
      v |= 0x80;
    return v;
  }

  [[nodiscard]] std::uint8_t portf2_read() const {
    return static_cast<std::uint8_t>(dsw_value() | (cass_data_[2] & 0x07) | 0x08);
  }

  void portf0_write(std::uint8_t data) {
    const std::uint8_t changed = static_cast<std::uint8_t>(data ^ last_portf0_);
    portf0_ = data;
    const bool speaker = (data & 0x08) != 0;
    if (speaker != speaker_level_) {
      speaker_level_ = speaker;
      const int level = speaker ? speaker_amp_ : 0;
      add_synth_delta(static_cast<std::uint32_t>(std::clamp<std::int64_t>(cpu_.TotalExecutedCycles, 0, frame_cycles_)),
                      level - speaker_output_, level - speaker_output_);
      speaker_output_ = level;
    }
    if ((changed & 0x02) != 0) {
      cassette_motor((data & 0x02) != 0);
    }
    const bool out = (data & 0x01) == 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, tape_now());
    }
    last_portf0_ = data;
  }

  void cassette_motor(bool disabled) {
    const bool motor = !disabled; // bit 1 low: the relay is on
    if (motor == motor_) {
      return;
    }
    motor_ = motor;
    if (setup_.auto_tape && deck_.loaded()) {
      if (motor && !deck_.playing() && !deck_.recording()) {
        deck_.play();
      } else if (!motor && deck_.playing()) {
        deck_.stop(false);
      }
    }
  }

  // ---- the 40 kHz cassette sampler (MAME's kansas_r: the CD4046/LM311 circuit) ----

  void kansas_tick(std::int64_t tick_time) {
    ++cass_data_[1];
    const bool level = deck_.playing() && deck_.ear_bit(tick_time);
    const std::uint8_t wave = level ? 4 : 0;
    if (wave != cass_data_[0]) {
      if (wave != 0) {
        cass_data_[3] = static_cast<std::uint8_t>(cass_data_[3] ^ 0x02);
      }
      cass_data_[0] = wave;
      cass_data_[2] = static_cast<std::uint8_t>(((cass_data_[1] < 0x0D) ? 1 : 0) | wave | cass_data_[3]);
      cass_data_[1] = 0;
    }
    if (level != tape_monitor_level_) {
      if (!tape_accelerating_) {
        const int delta = level ? tape_amp_ : -tape_amp_;
        const auto at = static_cast<std::uint32_t>(
            std::clamp<std::int64_t>(tick_time - tape_ahead_ - frame_base_, 0, frame_cycles_));
        add_synth_delta(at, delta, delta);
      }
      tape_monitor_level_ = level;
    }
  }

  void advance_timers(std::int64_t from, std::int64_t to) {
    if (to > from) {
      const std::int64_t tape_to = frame_base_ + to + tape_ahead_;
      while (cass_next_time_ <= tape_to) {
        kansas_tick(cass_next_time_);
        cass_next_time_ += 50; // 2 MHz / 40 kHz
      }
      key_phase_ += (to - from) * 300;
      while (key_phase_ >= kCpuHz) {
        key_phase_ -= kCpuHz;
        timer_k();
      }
      if (is_6845(setup_.model)) {
        crtc_phase_ += (to - from) * kCrtcCharClockNum;
        while (crtc_phase_ >= kCrtcCharClockDen) {
          crtc_phase_ -= kCrtcCharClockDen;
          crtc_.clock();
        }
      }
    }
  }

  void advance_time(std::int64_t delta) {
    const std::int64_t before = cpu_.TotalExecutedCycles;
    cpu_.TotalExecutedCycles += delta;
    advance_timers(before, cpu_.TotalExecutedCycles);
  }

  void add_synth_delta(std::uint32_t time, int left, int right) { synth_.add_delta(time, left, right); }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  [[nodiscard]] std::int64_t tape_now() const { return now() + tape_ahead_; }
  [[nodiscard]] bool screen_on() const { return is_6845(setup_.model) || (portf0_ & 0x04) != 0; }
  [[nodiscard]] bool steal_cycles() const { return !is_6845(setup_.model); }

  // ---- video: the original's DMA display and the 6845 machines ----

  void render_original(bool render) {
    if (!render) {
      return;
    }
    std::fill(original_pixels_.begin(), original_pixels_.end(), 0xFF000000u);
    if (!screen_on()) {
      return;
    }
    const bool colour_board = setup_.model == Model::Colour;
    const bool colour_ram = colour_board && (colour_ == "RGB" || colour_ == "Composite");
    const int base = colour_ == "Composite" ? 16 : 0;
    const bool white_fg = colour_ == "White";
    const int left = (kScreenWidth - 32 * 8) / 2;
    const int top = (kScreenHeight - 16 * 10) / 2;
    std::uint16_t ma = vidpg_;
    for (int row = 0; row < 16; ++row) {
      for (int ra = 0; ra < 10; ++ra) {
        const int y = top + row * 10 + ra;
        if (y >= kScreenHeight) {
          continue;
        }
        auto* line = original_pixels_.data() + static_cast<std::size_t>(y) * kScreenWidth;
        for (int col = 0; col < 32; ++col) {
          const auto mem = static_cast<std::uint16_t>(ma + col);
          const std::uint8_t chr = read(mem);
          int fg = white_fg ? 15 : 5;
          int bg = 0;
          if (colour_ram) {
            const std::uint8_t colbyte = read(static_cast<std::uint16_t>(0xFE00 | (mem & 0x01FF)));
            fg = base + (colbyte & 0x0F);
            bg = base + (colbyte >> 4);
          }
          const std::size_t index = static_cast<std::size_t>(((ra & 8) >> 3) | ((ra & 7) << 1));
          std::uint8_t gfx = 0;
          switch (setup_.model) {
          case Model::V12: {
            std::uint8_t c = chr & 0x7F;
            if (c >= 0x61 && c <= 0x7A) {
              c &= 0x1F;
            } else {
              c &= 0x3F;
            }
            const std::size_t off = (static_cast<std::size_t>(c) << 4) | index;
            gfx = off < setup_.chargen.size() ? setup_.chargen[off] : 0;
            break;
          }
          case Model::V22: {
            const std::size_t off = (static_cast<std::size_t>(chr & 0x7F) << 4) | index;
            gfx = off < setup_.chargen.size() ? setup_.chargen[off] : 0;
            if ((chr & 0x80) != 0) {
              gfx = static_cast<std::uint8_t>(~gfx);
            }
            break;
          }
          case Model::ElGraphix: {
            const std::size_t off = (static_cast<std::size_t>(chr) << 4) | index;
            gfx = off < setup_.chargen.size() ? setup_.chargen[off] : 0;
            break;
          }
          case Model::Colour: {
            const bool cgen = current_charset_ ^ !swap_char_gens_;
            if (cgen) {
              const std::size_t off = (static_cast<std::size_t>(chr) << 4) | index;
              gfx = off < setup_.chargen.size() ? setup_.chargen[off] : 0;
            } else {
              const std::size_t off = 0x1000u + ((static_cast<std::size_t>(chr & 0x7F) << 4) | index);
              gfx = off < setup_.chargen.size() ? setup_.chargen[off] : 0;
              if ((chr & 0x80) != 0) {
                gfx = static_cast<std::uint8_t>(~gfx);
              }
            }
            break;
          }
          default:
            break;
          }
          const std::uint32_t fg_col = colour_board ? palette_colour(fg) : (white_fg ? kWhite : kGreen);
          const std::uint32_t bg_col = colour_board ? palette_colour(bg) : 0xFF000000u;
          const int x = left + col * 8;
          if (x >= 0 && x + 8 <= kScreenWidth) {
            for (int b = 0; b < 8; ++b) {
              line[x + b] = ((gfx >> (7 - b)) & 1u) != 0 ? fg_col : bg_col;
            }
          }
        }
      }
      ma = static_cast<std::uint16_t>(ma + 32);
    }
  }

  void render_crtc(bool render) {
    if (!render) {
      return;
    }
    std::fill(crtc_pixels_.begin(), crtc_pixels_.end(), 0xFF000000u);
    const int columns = crtc_.reg(1);
    const int rows = crtc_.reg(6);
    const int scanlines = (crtc_.reg(9) & 0x1F) + 1;
    const int start = ((crtc_.reg(12) & 0x3F) << 8) | crtc_.reg(13);
    const int cursor_addr = ((crtc_.reg(14) & 0x3F) << 8) | crtc_.reg(15);
    const int cstart = crtc_.reg(10) & 0x1F;
    const int cend = crtc_.reg(11) & 0x1F;
    const int blink_mode = (crtc_.reg(10) >> 5) & 0x03;
    bool cursor_blink = true;
    if (blink_mode == 1) {
      cursor_blink = false;
    } else if (blink_mode == 2) {
      cursor_blink = (counters_.frame & 0x08) != 0;
    } else if (blink_mode == 3) {
      cursor_blink = (counters_.frame & 0x10) != 0;
    }
    if (columns <= 0 || rows <= 0 || scanlines <= 0) {
      return;
    }
    const bool colour_ram = colour_ == "RGB" || colour_ == "Composite";
    const int base = colour_ == "Composite" ? 16 : 0;
    const bool white_fg = colour_ == "White";
    const int left = std::max(0, (kCrtcWidth - columns * 7) / 2);
    const int top = std::max(0, (kCrtcHeight - rows * scanlines) / 2);
    for (int row = 0; row < rows; ++row) {
      for (int line = 0; line < scanlines; ++line) {
        const int y = top + row * scanlines + line;
        if (y >= kCrtcHeight) {
          break;
        }
        auto* out = crtc_pixels_.data() + static_cast<std::size_t>(y) * kCrtcWidth;
        for (int col = 0; col < columns; ++col) {
          const int mem = (start + row * columns + col) & 0x0FFF;
          std::uint8_t chr = vram_[static_cast<std::size_t>(mem)];
          std::uint8_t inv = 0;
          if (cursor_blink && mem == cursor_addr && line >= cstart && line <= cend) {
            inv = 0xFF;
          }
          int fg = white_fg ? 15 : 5;
          int bg = 0;
          if (colour_ram) {
            const std::uint8_t colbyte = vram_[static_cast<std::size_t>(mem + 0x1000)];
            fg = base + (colbyte & 0x0F);
            bg = base + (colbyte >> 4);
          }
          if ((portf0_ & 0x10) == 0 && (chr & 0x80) != 0) {
            inv ^= 0xFF;
            chr = static_cast<std::uint8_t>(chr & 0x7F);
          }
          std::uint8_t gfx = 0;
          if ((chr & 0x80) != 0) {
            const std::size_t off = static_cast<std::size_t>(0x2000 | ((chr << 4) | line));
            gfx = off < vram_.size() ? static_cast<std::uint8_t>(vram_[off] ^ inv) : inv;
          } else {
            const std::size_t off = static_cast<std::size_t>((chr << 4) | line);
            gfx = off < setup_.chargen.size() ? static_cast<std::uint8_t>(setup_.chargen[off] ^ inv) : inv;
          }
          const std::uint32_t fg_col = palette_colour(fg);
          const std::uint32_t bg_col = palette_colour(bg);
          const int x = left + col * 7;
          if (x >= 0 && x + 7 <= kCrtcWidth) {
            for (int b = 0; b < 7; ++b) {
              out[x + b] = ((gfx >> (7 - b)) & 1u) != 0 ? fg_col : bg_col;
            }
          }
        }
      }
    }
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x100) == 0 ? 0x00 : 0xFF;
    }
    high_ram_.fill(0);
    std::fill(vram_.begin(), vram_.end(), static_cast<std::uint8_t>(0));
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    crtc_.hard_reset();
    synth_.clear();
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    pio_.reset();
    boot_shadow_ = true;
    portf0_ = 0;
    last_portf0_ = 0;
    vidpg_ = 0xFE00;
    current_charset_ = false;
    keylatch_ = 0xFF;
    key_pressed_ = 0;
    matrix_rows_.fill(0xFF);
    motor_ = false;
    tape_out_ = true;
    speaker_level_ = false;
    speaker_output_ = 0;
    tape_monitor_level_ = false;
    cass_data_.fill(0);
    tape_ahead_ = 0;
    cass_next_time_ = tape_now() + 50;
    key_phase_ = 0;
    crtc_phase_ = 0;
    ack_vector_ = 0xFF;
    last_fetch_ = 0;
    cpu_.FlagI = false;
    if (deck_.playing()) {
      deck_.stop(false);
    }
    if (is_6845(setup_.model)) {
      crtc_.hard_reset();
    }
    synth_.clear();
    dma_wait_ = 0;
    if (disks_) {
      disks_->reset(now());
    }
  }

  // ---- tape and quickload media ----

  struct TapeLink final : devices::TapeHost {
    explicit TapeLink(Super80* machine) : m(machine) {}
    Super80* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->tape_now(); }
  };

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
    default:
      break;
    }
    next_sync_reset();
  }

  void next_sync_reset() { cass_next_time_ = tape_now() + 50; }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_reset();
  }

  void apply_due_quickload() {
    if (!quickload_pending_ || now() < quickload_apply_at_) {
      return;
    }
    quickload_pending_ = false;
    const auto* e = quickloads_.current_entry();
    if (e == nullptr) {
      return;
    }
    const auto& memory = e->value.memory;
    const auto size = std::min<std::size_t>(memory.size(), ram_.size());
    std::copy_n(memory.begin(), size, ram_.begin());
    if (setup_.autorun) {
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0);
    }
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == 0) {
      std::vector<devices::TapeBlock> blocks;
      try {
        if (devices::is_wav(image)) {
          blocks = devices::read_wav(image);
        } else if (devices::is_csw(image)) {
          blocks = devices::read_csw(image);
        } else {
          throw std::runtime_error("Not a Super-80 tape: a WAV or CSW");
        }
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
    if (slot == quickload_slot_) {
      devices::QuickloadImage img;
      try {
        img = devices::read_super80_quickload(image);
      } catch (const std::runtime_error& e) {
        throw std::runtime_error(e.what());
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = quickloads_.add(std::move(name), hash, std::move(img));
      if (!quickloads_.current()) {
        select(slot, index);
      }
      return index;
    }
    return disk_bay_.add(slot - kDiskSlots, std::move(image), std::move(name));
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      if (index != tapes_.current()) {
        tapes_.set_current(index);
        load_tape();
      }
      return;
    }
    if (slot == quickload_slot_) {
      quickloads_.set_current(index);
      if (index.has_value()) {
        quickload_pending_ = true;
        quickload_apply_at_ = now() + 3 * kCpuHz;
      } else {
        quickload_pending_ = false;
        quickload_apply_at_ = -1;
      }
      return;
    }
    disk_bay_.select(slot - kDiskSlots, index);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
      return;
    }
    if (slot == quickload_slot_) {
      if (quickloads_.current() == index) {
        select(slot, std::nullopt);
      }
      quickloads_.remove(index);
      return;
    }
    disk_bay_.remove(slot - kDiskSlots, index);
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.names();
    }
    return slot == quickload_slot_ ? quickloads_.names() : disk_bay_.queue(slot - kDiskSlots);
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.current();
    }
    return slot == quickload_slot_ ? quickloads_.current() : disk_bay_.current(slot - kDiskSlots);
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.stop(false);
    deck_.set_current_block(static_cast<int>(position));
    next_sync_reset();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(std::max(deck_.current_block(), 0)))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == 0 && tapes_.current() == index && deck_.has_recordings()) {
      return Written{devices::write_csw(deck_.blocks()), "csw"};
    }
    return slot >= kDiskSlots ? disk_bay_.written(slot - kDiskSlots, index) : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return slot >= kDiskSlots ? disk_bay_.write_protected(slot - kDiskSlots) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    return slot >= kDiskSlots && disk_bay_.set_write_protected(slot - kDiskSlots, on);
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot >= kDiskSlots ? disk_bay_.merge_files(slot - kDiskSlots, files) : std::nullopt;
  }

  // ---- TapeDeckStatus and DriveLight ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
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
  [[nodiscard]] bool light_on() const override { return disk_light() || deck_.playing() || deck_.recording(); }
  [[nodiscard]] std::string light_label() const override { return disk_light() ? "Disk" : "Tape"; }
  [[nodiscard]] bool disk_light() const { return disks_ && disks_->station().light_on(); }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return super80::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"super80"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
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
            {"Port F0", portf0_, 8},
            {"Port F2", portf2_read(), 8},
            {"Video page", vidpg_, 16},
            {"Key latch", keylatch_, 8}};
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
    if (name == "Port F0") {
      portf0_ = static_cast<std::uint8_t>(v8);
      return true;
    }
    if (name == "Video page") {
      vidpg_ = v16;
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
    return [this](std::uint16_t a) { return peek_bus(a); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Super80* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->poke_bus(static_cast<std::uint16_t>(a), v); }
  };
  struct CrtcDomain final : MemoryDomain {
    Super80* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "CRTC Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 32; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->crtc_.reg(static_cast<int>(a)); }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      high_domain_.rebind(high_ram_);
      vram_domain_.rebind(vram_);
      chargen_domain_.rebind(setup_.chargen);
      bus_domain_.m = this;
      crtc_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &high_domain_, &vram_domain_, &chargen_domain_, &crtc_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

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
    case ServiceId::DriveActivity:
      return disks_ ? static_cast<DriveActivity*>(&disks_->station()) : nullptr;
    case ServiceId::DiskInfo:
      return disks_ ? static_cast<DiskInfo*>(&disks_->station()) : nullptr;
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

private:
  void acknowledge() {
    if (pio_.interrupt_request()) {
      ack_vector_ = pio_.acknowledge();
    } else {
      ack_vector_ = 0xFF;
    }
    cpu_.FlagI = pio_.interrupt_request();
  }

  // Loader acceleration: the monitor's loader (C066 in the V1.2/V2.2/El Graphix/R ROMs, C066 in the M/V ones)
  // samples the PLL output at its own software delay loops and polls port &F2 for the leader's edges. While the
  // tape runs, skip the delay loops' idle time (moving the tape on by the same time, with the 40 kHz PLL sampler
  // still stepping), and move the tape ahead to the next PLL transition when it is waiting for one.
  void on_exec_fetch(std::uint16_t a) {
    if (!setup_.accelerate || !deck_.playing()) {
      return;
    }
    const auto byte_at = [this](std::uint16_t address) { return read(address); };
    if (byte_at(a) == 0x7E && byte_at(a + 1) == 0x7E && byte_at(a + 2) == 0x10 && byte_at(a + 3) == 0xFC) {
      const int count = cpu_.Regs[Cpu::B] == 0 ? 256 : cpu_.Regs[Cpu::B];
      const std::int64_t delay = 27 * count - 5; // two LD A,(HL) and DJNZ per pass (the last DJNZ 8 T-states)
      cpu_.Regs[Cpu::A] = read(cpu_.reg16(Cpu::L, Cpu::H));
      cpu_.Regs[Cpu::B] = 0;
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(a + 4));
      advance_tape_cycles(delay);
      return;
    }
    const std::uint8_t b0 = byte_at(a), b1 = byte_at(a + 1), b2 = byte_at(a + 2), b3 = byte_at(a + 3),
                       b4 = byte_at(a + 4);
    const bool in_f2 = (b0 == 0xED && b1 == 0x78) || (b0 == 0xDB && b1 == 0xF2);
    if (in_f2 && b2 == 0xA3 && (b3 == 0x28 || b3 == 0x20) && b4 == 0xFB && cpu_.Regs[Cpu::E] == 1) {
      const bool want_one = b3 == 0x28; // JR Z waits for a one, JR NZ for a zero
      if (((cass_data_[2] & 1) != 0) == want_one) {
        return;
      }
      const bool was = tape_accelerating_;
      tape_accelerating_ = true;
      for (std::int64_t waited = 0; waited < 60'000'000; waited += 50) {
        const std::int64_t end = tape_now() + 50;
        while (cass_next_time_ <= end) {
          kansas_tick(cass_next_time_);
          cass_next_time_ += 50;
        }
        tape_ahead_ += 50;
        if (!deck_.playing() || ((cass_data_[2] & 1) != 0) == want_one) {
          break;
        }
      }
      tape_accelerating_ = was;
      cpu_.Regs[Cpu::A] = want_one ? 1 : 0;
      cpu_.Regs[Cpu::F] = want_one ? 0x10 : 0x54;
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(a + 5));
    }
  }

  // The tape moved on `cycles` at once (accelerated loader passes), with the 40 kHz sampler still run.
  void advance_tape_cycles(std::int64_t cycles) {
    if (cycles <= 0) {
      return;
    }
    const std::int64_t end = tape_now() + cycles;
    const bool was = tape_accelerating_;
    tape_accelerating_ = true;
    while (cass_next_time_ <= end) {
      kansas_tick(cass_next_time_);
      cass_next_time_ += 50;
    }
    tape_ahead_ += cycles;
    tape_accelerating_ = was;
  }

  Setup setup_;
  Cpu cpu_;
  devices::Z80Pio pio_;
  CrtcListener crtc_listener_;
  Crtc crtc_{Crtc::Type::Type2, crtc_listener_};
  TapeLink tape_link_{this};
  devices::TapeDeck deck_;
  devices::StereoSynth synth_;
  ControllerDefinition controller_def_;

  // media
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<devices::QuickloadImage> quickloads_;
  std::optional<std::size_t> in_deck_;
  bool quickload_pending_ = false;
  std::int64_t quickload_apply_at_ = -1;
  std::size_t quickload_slot_ = 1;
  std::vector<MediaSlot> media_slots_;
  static constexpr std::size_t kDiskSlots = 2; // after the tape and the quickload
  std::optional<super80::DiskBoard> disks_;    // the R and the V have it
  SlotBay disk_bay_;
  int dma_wait_ = 0;

  // memory
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x1000> high_ram_{};
  std::vector<std::uint8_t> vram_;
  std::vector<std::uint32_t> original_pixels_, crtc_pixels_;

  // controls
  std::vector<std::size_t> key_index_;
  std::vector<std::size_t> tape_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0, btn_start_disk_ = 0;
  std::array<std::uint8_t, 8> matrix_rows_{};
  std::array<bool, 6> tape_held_{};
  bool power_held_ = false, reset_held_ = false, start_disk_held_ = false;

  // machine state
  std::int64_t frame_base_ = 0;
  int frame_cycles_ = kFrameCycles;
  bool boot_shadow_ = true;
  std::uint8_t portf0_ = 0, last_portf0_ = 0;
  std::uint16_t vidpg_ = 0xFE00;
  bool current_charset_ = false;
  std::uint8_t keylatch_ = 0xFF, key_pressed_ = 0;
  bool motor_ = false, tape_out_ = true;
  bool speaker_level_ = false;
  int speaker_output_ = 0;
  int speaker_amp_ = 6000, tape_amp_ = 2000;
  bool tape_monitor_level_ = false;
  std::array<std::uint8_t, 4> cass_data_{};
  std::int64_t cass_next_time_ = 0;
  std::int64_t tape_ahead_ = 0;
  bool tape_accelerating_ = false;
  std::int64_t key_phase_ = 0;
  std::int64_t crtc_phase_ = 0;
  std::uint8_t ack_vector_ = 0xFF, last_fetch_ = 0;

  // settings
  std::string colour_ = "Green";
  bool swap_char_gens_ = false;

  bool polled_ = false;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  // debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain high_domain_{"High RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain chargen_domain_{"Character ROM", {}, false};
  SystemBusDomain bus_domain_;
  CrtcDomain crtc_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  if (m->boot_shadow_ && (a & 0xC000) == 0xC000) {
    m->boot_shadow_ = false;
  }
  const auto v = m->read(a);
  if (m->last_fetch_ == 0xED && v == 0x4D) {
    m->pio_.reti();
    m->cpu_.FlagI = m->pio_.interrupt_request();
  }
  m->last_fetch_ = v;
  return v;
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
std::uint8_t Link::FetchDB() { return m->ack_vector_; }
void Link::OnExecFetch(std::uint16_t a) { m->on_exec_fetch(a); }
void Link::IRQACKCallback() { m->acknowledge(); }

class Super80Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"super80",
                                "",
                                "Dick Smith Super-80",
                                "Dick Smith Super-80",
                                "Vitrine contributors",
                                "The Dick Smith Super-80 V1.2, V2.2, El Graphix 4, colour (8R0/V3.7) and the 6845 "
                                "Super-80R/VDUEB and Super-80V, with quickload programs and cassette tapes.",
                                "Dick Smith", 1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 2 MHz", "discrete logic", "beeper", "48K", "cassette"},
        {"super80r|super80v", "", "Motorola 6845 CRTC", "", "", "5.25-inch disks, cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"super80.u26",
         "Super-80 V1.2 monitor/BASIC ROM (u26, 4K)",
         true,
         {{"2c4fcd943aa9bf7419d58fbc0e28ffb89ef22e0b", 4096, "super80.u26 (V1.2)", S::Ideal}}},
        {"super80.u33",
         "Super-80 monitor/BASIC ROM (u33, 4K)",
         true,
         {{"2179a61f80372cd49e122ad3364773451531ae85", 4096, "super80.u33", S::Ideal}}},
        {"super80.u42",
         "Super-80 BASIC ROM (u42, 4K)",
         true,
         {{"d644ca3b399c1a8902f365c6095e0bbdcea6733b", 4096, "super80.u42", S::Ideal}}},
        {"super80.u27",
         "Super-80 V1.2 character generator (2513 PROM, 1K)",
         true,
         {{"3667b97c6136da4761937958f281609690af4081", 1024, "super80.u27", S::Ideal}}},
        {"super80d.u26",
         "Super-80 V2.2 monitor/BASIC ROM (u26, 4K)",
         false,
         {{"87b94cc101a5948ce590211c68272e27f4cbe95a", 4096, "super80d.u26", S::Ideal}}},
        {"super80d.u27",
         "Super-80 V2.2 character generator (2716 EPROM, 2K)",
         false,
         {{"8096f21c914fa76df5d23f74b1f7f83bd8645783", 2048, "super80d.u27", S::Ideal}}},
        {"super80d.mds.u26",
         "Super-80 MDS original monitor ROM (u26, 4K)",
         false,
         {{"b47298ee028924612e9728bb2debd0f47399add7", 4096, "super80f.u26", S::Ideal}}},
        {"super80d.mds_upgraded.u26",
         "Super-80 MDS upgraded monitor ROM (u26, 4K)",
         false,
         {{"69d7627033d62bd4e886ccc136e89f1524d38f47", 4096, "super80g.u26", S::Ideal}}},
        {"super80e.u26",
         "Super-80 El Graphix 4 monitor/BASIC ROM (u26, 4K)",
         false,
         {{"3ae30b3cab599fca77d5e461f3ec1acf404caf07", 4096, "super80e.u26", S::Ideal}}},
        {"super80e.u27",
         "Super-80 El Graphix 4 character generator (2732 EPROM, 4K)",
         false,
         {{"ffaa6d6a2c5dacc5a6651514e6707175a32e83e8", 4096, "super80e.u27", S::Ideal}}},
        {"super80m.8r0.u26",
         "Super-80M 8R0 monitor ROM (u26, 4K)",
         false,
         {{"750d984abc013a3344628300288f6d1ba140a95f", 4096, "s80-8r0.u26", S::Ideal}}},
        {"super80m.8r0.u33",
         "Super-80M 8R0 monitor ROM (u33, 4K)",
         false,
         {{"4951b127888c1f3153004cc9fb386099b408f52c", 4096, "s80-8r0.u33", S::Ideal}}},
        {"super80m.8r0.u42",
         "Super-80M 8R0 BASIC ROM (u42, 4K)",
         false,
         {{"fe26b54dec14e1c4911d996c9ebd084a38dcb691", 4096, "s80-8r0.u42", S::Ideal}}},
        {"super80m.v37.u26",
         "Super-80M V3.7 monitor ROM (u26, 4K)",
         false,
         {{"1765105df4e4af83d56cafb88e158ed462d4709e", 4096, "s80-v37.u26", S::Ideal}}},
        {"super80m.v37.u33",
         "Super-80M V3.7 monitor ROM (u33, 4K)",
         false,
         {{"0a2c25834074ce44bf12ac8532b4add492bcf950", 4096, "s80-v37.u33", S::Ideal}}},
        {"super80m.v37.u42",
         "Super-80M V3.7 BASIC ROM (u42, 4K)",
         false,
         {{"f43fc47ddb5c12bffffa63488301cd5eb386cc9a", 4096, "s80-v37.u42", S::Ideal}}},
        {"super80m.8r2.u26",
         "Super-80M 8R2 monitor ROM (u26, 4K)",
         false,
         {{"15647614be9300cdd2956da913e83234c36b36a9", 4096, "s80-8r2.u26", S::Ideal}}},
        {"super80m.8r3.u26",
         "Super-80M 8R3 monitor ROM (u26, 4K)",
         false,
         {{"c53f8eef82e8f943642f6ddfc2cb1bfdc32d25ca", 4096, "s80-8r3.u26", S::Ideal}}},
        {"super80m.8r4.u26",
         "Super-80M 8R4 monitor ROM (u26, 4K)",
         false,
         {{"f26b5ecc33fd44b05b1f199d79e0f072ec8d0e23", 4096, "s80-8r4.u26", S::Ideal}}},
        {"super80m.8r5.u26",
         "Super-80M 8R5 monitor ROM (u26, 4K)",
         false,
         {{"f352d54e84e94bf299726dc3af4eb7b2d06d317c", 4096, "s80-8r5.u26", S::Ideal}}},
        {"super80r.u26",
         "Super-80R MCE original monitor ROM (u26, 4K)",
         false,
         {{"8e275ecf5141b93f86e45ff8a735b965ea3e8d44", 4096, "super80r.u26", S::Ideal}}},
        {"super80r.u26s",
         "Super-80R MCE upgraded monitor ROM (u26, 4K)",
         false,
         {{"b3f4667633e0a4eb8577e39b5bd22e1f0bfbc0a9", 4096, "super80s.u26", S::Ideal}}},
        {"super80r.ic24",
         "Super-80R/V 6845 character generator (2716 EPROM, 2K)",
         false,
         {{"7ba613d70a37a6b738dcd80c2bb9988ff1f011ef", 2048, "s80hmce.ic24", S::Ideal}}},
        {"super80v.u26",
         "Super-80V V3.7v monitor ROM (u26, 4K)",
         false,
         {{"ef66af9c44c651c65a21d5bda939ffa100078c08", 4096, "s80-v37v.u26", S::Ideal}}},
        {"super80v.u33",
         "Super-80V V3.7v monitor ROM (u33, 4K)",
         false,
         {{"04f355bea3470a7d9ea23bb2811f6af7d81dc400", 4096, "s80-v37v.u33", S::Ideal}}},
        {"super80v.u42",
         "Super-80V V3.7v BASIC ROM (u42, 4K)",
         false,
         {{"57b0264c805da99234ab5e8e028fca456851a4f9", 4096, "s80-v37v.u42", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Super80>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key ESC", "Escape"},
        {"Key Backspace", "Backspace"},
        {"Key TAB", "Tab"},
        {"Key Line Feed", "Keypad Enter"},
        {"Key CTRL", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key LOCK", "CapsLock"},
        {"Key REPT", "Left Alt"},
        {"Key BRK", "Pause"},
        {"Key RETURN", "Return, Keypad Enter"},
        {"Key DEL", "Delete"},
        {"Key Space", "Space"},
        {"Key At", "`"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Backslash", "\\"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Fire", "Insert"},
    };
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

const emu::CoreFactory& super80_factory() {
  static const Super80Factory factory;
  return factory;
}

} // namespace vitrine::cores
