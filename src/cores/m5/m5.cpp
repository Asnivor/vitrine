// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sord M5 (1983). Vitrine's own, written from the machine's manual and the monitor ROM's own code (read at
// &1598-&17C0 for the cassette, the CTC init at &1C2 and the keyboard scan), with MAME's m5 driver (BSD-3-Clause)
// read for the ports, the memory expansion modules and the input map. See docs/m5.md.
//
// The machine: a Z80 at 3.58 MHz (the 10.738636 MHz master / 3) interrupted only through a Z80 CTC; a TMS9928A
// (NTSC, Japan) or TMS9929A (PAL, Europe) on the master clock / 2, 16K of VRAM, its /INT pin clocking CTC channel
// 3; an SN76489A on the CPU clock; 4K of internal RAM at &7000 and a cartridge slot at &2000; a keyboard on
// ports &30-&37 (active high), joysticks on &37; a cassette and a Centronics port on port &50.

#include "cores/m5/m5.h"

#include "common/hash.h"
#include "cores/m5/keyboard.h"
#include "cores/m5/m5_tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Sn76489;
using devices::Tms9918;
using devices::Z80Ctc;

// ---- clocks: a 3.579545 MHz CPU (the 10.738636 MHz master, three times NTSC's colour subcarrier, / 3) and the
// VDP on the master's half (5.369 MHz dots) ----
constexpr std::uint64_t kMasterNum = 118'125'000, kMasterDen = 11; // 10.738636... MHz
constexpr double kCpuHzExact = static_cast<double>(kMasterNum) / static_cast<double>(kMasterDen) / 3.0;
constexpr int kCpuHz = 3'579'545;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; } // the first cycle at or after

// The CTC channel 2 clock (the master / 24) against the CPU: one edge every 8 CPU cycles.
constexpr int kCtc2Divider = 8;
// The monitor's cassette timing: the delay at &7019 is &21, and the save routine's half-period is ~560 CPU cycles
// for a 1 bit (2x for a 0). Kept in 3.5 MHz T-states, the tape deck's reference.
constexpr double kHalfOneCpu = 560.0;
constexpr double kHalfOneTstates = kHalfOneCpu * 3'500'000.0 / kCpuHzExact;
// Loader acceleration plays the tape at this multiple of its real speed: the monitor's loader calibrates its
// bit threshold from the leader and reads every bit from the faster signal, in a fraction of the time.
constexpr double kTapeTurbo = 1.5;

enum class Model { Japan, Europe };
enum class Expansion { None, EM5, KBI64 };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Sord M5 as sold in Japan (NTSC, 60 Hz, the Japanese monitor ROM) or in Europe (PAL, 50 Hz).",
               "Japan", {{"Japan", "Sord M5 (Japan, NTSC)"}, {"Europe", "Sord M5 (Europe, PAL)"}});
    s.add_enum("expansion", "Memory expansion",
               "The RAM module in the expansion port: none (the machine's own 4K), Sord's EM-5 (32K at &8000), "
               "or the EM-64/64KBI 64K module, whose ROM/RAM switch is port &6C. The 64KBF and 64KRX need their "
               "own ROMs, which are not here.",
               "None", {{"None", "None (4K)"}, {"EM5", "EM-5 (32K)"}, {"64KBI", "EM-64/64KBI (64K)"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the monitor turns the cassette's motor on and off (port &50 bit 1).",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the monitor's loader waits for the tape's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time.", true);
    s.add_bool("printer", "Printer", "A printer on the Centronics port, printing to a file.", false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The VDP's colours: from TI's data manual's levels, MEMU's, or black and white (the luminance).",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_int("sn_volume", "Sound volume", "The SN76489A's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

const char* monitor_id(Model m) { return m == Model::Europe ? "m5.monitor_eu" : "m5.monitor_jp"; }

struct Setup {
  Model model = Model::Japan;
  Expansion expansion = Expansion::None;
  std::vector<std::uint8_t> monitor; // 8K
  bool pal = false;
};

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.model = sync.get_string("model") == "Europe" ? Model::Europe : Model::Japan;
  s.pal = s.model == Model::Europe;
  const auto& e = sync.get_string("expansion");
  s.expansion = e == "EM5" ? Expansion::EM5 : e == "64KBI" ? Expansion::KBI64 : Expansion::None;
  auto rom = params.firmware ? params.firmware(monitor_id(s.model)) : std::nullopt;
  if (!rom || rom->size() != 0x2000) {
    throw std::runtime_error(std::string("The Sord M5 needs its monitor ROM (") + monitor_id(s.model) +
                             "): see the firmware manager.");
  }
  s.monitor = std::move(*rom);
  return s;
}

class M5;

struct Link {
  M5* m;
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

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right"};

class M5 final : public Core,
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
                 private CartridgeInfo {
  friend struct Link;

public:
  explicit M5(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        vdp_(setup_.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9928A, 16384),
        tape_link_{[this] {
          TapeLink l;
          l.m = this;
          return l;
        }()},
        deck_(tape_link_, kCpuHzExact / 3'500'000.0 /
                             (params.sync_settings.get_bool("accelerate_loaders") ? kTapeTurbo : 1.0)),
        controller_def_("Sord M5 Controller") {
    ram_.assign(0x1000, 0);
    empty_.assign(0x1000, 0xFF);
    if (setup_.expansion == Expansion::EM5) {
      xram_.assign(0x8000, 0);
    } else if (setup_.expansion == Expansion::KBI64) {
      xram_.assign(0x10000, 0);
    }
    const auto& sync = params.sync_settings;
    auto_tape_ = sync.get_bool("auto_tape");
    printer_fitted_ = sync.get_bool("printer");
    printed_.reserve(kPrintedRoom);

    for (std::size_t row = 0; row < m5::kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        if (m5::kMatrix[row][bit] != nullptr) {
          key_index_[row][bit] = static_cast<int>(controller_def_.add_button(m5::kMatrix[row][bit], "Keyboard"));
        }
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 4; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick");
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    ctc_.set_trigger_clock(2, kCtc2Divider, 0);
    sn_.reset(true);
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);
    vdp_frame_end_ = vdp_.frame_dots();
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
      reset_machine(); // the machine comes out of reset as the button is let go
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
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      cpu_.ExecuteOne();
    }
    sync();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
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

  [[nodiscard]] VideoView video() const override {
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    return {vdp_.pixels(), w, h, w, setup_.pal ? w * 206 / 75 : w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kMasterNum, kMasterDen * 2 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    sn_.set_volume(static_cast<int>(s.get_int("sn_volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("m5", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("reset_held", reset_held_);
        ar.sync("power_held", power_held_);
        ar.sync("ram_mode", ram_mode_);
        ar.sync("tape_out", tape_out_);
        ar.sync("tape_level", tape_level_);
        ar.sync("motor", motor_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_strobe", printer_strobe_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync("ack_vector", ack_vector_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync_array("stick", std::span(stick_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_vector("xram", xram_);
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "m5/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      ctc_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
      if (ar.is_reading()) {
        rebuild_map();
      }
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    const auto p = static_cast<std::size_t>(a >> 12);
    return read_[p][a & 0xFFF];
  }

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    const auto p = static_cast<std::size_t>(a >> 12);
    if (auto* w = write_[p]) {
      w[a & 0xFFF] = v;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    switch (p & 0xF0) {
    case 0x00:
      return ctc_.read(p & 3, t);
    case 0x10:
      if ((p & 1) == 0) {
        const auto v = vdp_.read_data(dot_of(t));
        next_sync_ = t;
        return v;
      } else {
        const auto v = vdp_.read_status(dot_of(t));
        next_sync_ = t; // (the interrupt line drops)
        return v;
      }
    case 0x20:
      return 0xFF;
    case 0x30: {
      polled_ = true;
      const auto row = static_cast<std::size_t>(p & 7);
      if (row < m5::kMatrix.size()) {
        return matrix_[row];
      }
      return static_cast<std::uint8_t>(stick_[0] | (stick_[1] << 4));
    }
    case 0x50:
      return status();
    case 0x60:
      if (p == 0x6C) {
        return static_cast<std::uint8_t>(ram_mode_ & 1);
      }
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    switch (p & 0xF0) {
    case 0x00:
      ctc_.write(p & 3, v, t);
      next_sync_ = t;
      return;
    case 0x10:
      if ((p & 1) == 0) {
        vdp_.write_data(v, dot_of(t));
      } else {
        vdp_.write_control(v, dot_of(t));
      }
      next_sync_ = t;
      return;
    case 0x20:
      sn_catch_up(t);
      sound_latch_ = v;
      sn_write_ = true;
      return;
    case 0x40:
      printer_data_ = v;
      return;
    case 0x50:
      com_write(v, t);
      return;
    case 0x60:
      if (p == 0x6C) {
        set_ram_mode(v);
      }
      return;
    default:
      return;
    }
  }

  // ---- the devices' clocks, brought up to the CPU ----

  void sync() {
    const auto t = now();
    ctc_.run_to(t);
    vdp_.run_to(dot_of(t));
    ctc_.set_trigger(3, !vdp_.interrupt(), t); // (the /INT pin: low while the chip interrupts)
    std::int64_t tape_next = Z80Ctc::kNever;
    if (deck_.playing()) {
      tape_level_ = deck_.ear_bit(t);
      const auto to_edge = deck_.cycles_to_next_edge(t);
      if (to_edge >= 0) {
        tape_next = t + std::max<std::int64_t>(to_edge, 1);
      }
    }
    cpu_.FlagI = interrupt_line();
    next_sync_ = std::min({ctc_.next_event(), cycle_of(vdp_.next_event()), tape_next});
    next_sync_ = std::max(next_sync_, t + 1);
  }

  [[nodiscard]] bool interrupt_line() const { return ctc_.interrupt_request(); }

  void acknowledge() {
    ctc_.run_to(now());
    ack_vector_ = ctc_.interrupt_request() ? ctc_.acknowledge() : 0xFF;
    cpu_.FlagI = interrupt_line();
    next_sync_ = now();
  }
  void reti() {
    ctc_.reti();
    next_sync_ = now();
  }

  // The SN76489A runs on the CPU clock / 16: it takes the latched byte on the tick after the write.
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

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    std::fill(xram_.begin(), xram_.end(), 0xFF);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    sn_.reset(true);
    ctc_.reset();
    ram_mode_ = 0;
    ack_vector_ = 0xFF;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    ctc_.reset();
    ram_mode_ = 0;
    motor_ = false;
    rebuild_map();
    next_sync_ = now();
  }

  // ---- the memory map ----

  void map_cart() {
    // The cartridge ROM at &2000 (up to 20K, &2000-&6FFF): each 4K page it fills.
    const std::size_t pages = std::min<std::size_t>(5, cart_.size() / 0x1000);
    for (std::size_t p = 0; p < pages; ++p) {
      read_[2 + p] = cart_.data() + p * 0x1000;
      write_[2 + p] = nullptr;
    }
  }

  void rebuild_map() {
    for (std::size_t p = 0; p < read_.size(); ++p) {
      read_[p] = empty_.data();
      write_[p] = nullptr;
    }
    // the monitor ROM at &0000-&1FFF
    read_[0] = setup_.monitor.data();
    read_[1] = setup_.monitor.data() + 0x1000;
    // the machine's own 4K RAM at &7000-&7FFF
    read_[7] = ram_.data();
    write_[7] = ram_.data();
    if (setup_.expansion == Expansion::EM5) {
      map_cart();
      for (std::size_t p = 8; p < 16; ++p) {
        read_[p] = xram_.data() + (p - 8) * 0x1000;
        write_[p] = xram_.data() + (p - 8) * 0x1000;
      }
      return;
    }
    if (setup_.expansion == Expansion::KBI64) {
      // 64KBI (EM-64): the module's 64K RAM is visible everywhere except the monitor and the internal 4K; port
      // &6C bit 0 pages the monitor and cartridge out (RAM only).
      if ((ram_mode_ & 1) == 0) {
        map_cart();
        for (std::size_t p : {2u, 3u, 4u, 5u, 6u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u}) {
          if (read_[p] == empty_.data()) { // (not taken by the cartridge)
            read_[p] = xram_.data() + p * 0x1000;
            write_[p] = xram_.data() + p * 0x1000;
          }
        }
      } else {
        for (std::size_t p = 0; p < 16; ++p) {
          if (p == 7) {
            continue; // the internal 4K stays
          }
          read_[p] = xram_.data() + p * 0x1000;
          write_[p] = xram_.data() + p * 0x1000;
        }
      }
      return;
    }
    map_cart();
  }

  void set_ram_mode(std::uint8_t v) {
    if (setup_.expansion != Expansion::KBI64) {
      return;
    }
    if ((v & 1) == (ram_mode_ & 1)) {
      return;
    }
    ram_mode_ = v & 1;
    rebuild_map();
  }

  // ---- port &50: the cassette's input and the Centronics status; its output and the motor ----

  [[nodiscard]] std::uint8_t status() {
    std::uint8_t v = 0;
    if (deck_.playing() && deck_.ear_bit(now())) {
      v |= 1; // cassette input
    }
    if (printer_busy_) {
      v |= 2;
    }
    return v;
  }

  void com_write(std::uint8_t v, std::int64_t t) {
    const bool out = (v & 1) != 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, t);
    }
    // the printer's strobe is the same line (active low): a byte goes on the falling edge
    const bool strobe = !out;
    if (strobe && !printer_strobe_ && printer_fitted_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(printer_data_);
    }
    printer_strobe_ = strobe;
    const bool motor = (v & 2) != 0;
    if (motor != motor_) {
      motor_ = motor;
      if (auto_tape_ && deck_.loaded()) {
        if (motor && !deck_.playing() && !deck_.recording()) {
          deck_.play();
        } else if (!motor && deck_.playing()) {
          deck_.stop(false);
        }
      }
      next_sync_ = t;
    }
  }

  // ---- the joysticks and keyboard ----

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < m5::kMatrix.size(); ++row) {
      std::uint8_t bits = 0;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int b = key_index_[row][bit];
        if (b >= 0 && input.pressed(static_cast<std::size_t>(b))) {
          bits = static_cast<std::uint8_t>(bits | (1u << bit));
        }
      }
      matrix_[row] = bits;
    }
    for (std::size_t p = 0; p < 2; ++p) {
      std::uint8_t v = 0;
      for (std::size_t b = 0; b < 4; ++b) {
        if (input.pressed(stick_index_[p][b])) {
          v = static_cast<std::uint8_t>(v | (1u << b));
        }
      }
      stick_[p] = v;
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    M5* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  void tape_button(int b) {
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
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_ = now();
  }

  // ---- MediaBay: the cartridge and the tape ----

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == kCartSlot) {
      // pad to 4K so each page is whole
      const std::size_t padded = (image.size() + 0xFFF) & ~std::size_t{0xFFF};
      image.resize(padded, 0xFF);
      cart_ = std::move(image);
      cart_name_ = std::move(name);
      rebuild_map();
      power_on();
      return 0;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this M5");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = m5::is_m5_cas(image) ? m5::read_m5_cas(image, kHalfOneTstates) : devices::read_tape(image);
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

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kCartSlot) {
      if (!index && !cart_.empty()) {
        cart_.clear();
        cart_name_.clear();
        rebuild_map();
        power_on();
      }
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kCartSlot) {
      select(slot, std::nullopt);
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
    if (slot == kCartSlot) {
      return cart_.empty() ? std::vector<std::string>{} : std::vector<std::string>{cart_name_};
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kCartSlot) {
      return cart_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- CartridgeInfo ----
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (cart_.empty()) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart_name_;
    r.type = "Plain ROM";
    r.rom = std::to_string(cart_.size() / 1024) + "K";
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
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
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return deck_.playing(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return m5::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"m5"}; }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = kCpuHz;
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
    M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto p = static_cast<std::size_t>((a & 0xFFFF) >> 12);
      if (m->write_[p] != nullptr) {
        m->write_[p][a & 0xFFF] = v;
      }
    }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartDomain final : MemoryDomain {
    const M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_.size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < m->cart_.size() ? m->cart_[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bios_domain_.rebind(setup_.monitor);
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      cart_domain_.m = this;
      vdp_regs_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &bios_domain_, &cart_domain_, &vdp_regs_domain_};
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
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  Tms9918 vdp_;
  Z80Ctc ctc_;
  Sn76489 sn_;
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> ram_, empty_, xram_;
  std::vector<std::uint8_t> cart_;
  std::string cart_name_;
  std::array<const std::uint8_t*, 16> read_{};
  std::array<std::uint8_t*, 16> write_{};
  std::uint8_t ram_mode_ = 0;
  // the keyboard (active high) and joysticks
  std::array<std::uint8_t, 7> matrix_{};
  std::array<std::uint8_t, 2> stick_{};
  bool tape_out_ = false, tape_level_ = false, motor_ = false;
  std::uint8_t printer_data_ = 0;
  bool printer_strobe_ = false, printer_busy_ = false;
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  std::int64_t sn_cycle_ = 0;
  std::uint8_t ack_vector_ = 0xFF;
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the tape
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 7> key_index_{};
  std::array<std::array<std::size_t, 4>, 2> stick_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // the printer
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
  std::uint8_t last_fetch_ = 0;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain bios_domain_{"Monitor ROM", {}, false};
  CartDomain cart_domain_;
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"cart", "Cartridge", {"bin", "rom"}, false},
                                      {"tape", "Tape", {"cas", "wav", "csw", "tzx"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  const auto v = m->read(a);
  // RETI (ED 4D), seen on the bus by the daisy chain as the CPU fetches it
  if (v == 0x4D && m->last_fetch_ == 0xED) {
    m->reti();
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
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return m->ack_vector_; }
void Link::IRQACKCallback() { m->acknowledge(); }
void Link::OnExecFetch(std::uint16_t /*a*/) {}

class M5Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"m5",
                                "",
                                "Sord M5",
                                "Sord M5",
                                "Vitrine contributors",
                                "The Sord M5 home computer (Japan or Europe): BASIC-I/G/F and game cartridges, "
                                "and tapes on its cassette deck.",
                                "Sord"};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"m5.monitor_jp",
         "Sord M5 monitor ROM, Japanese (8K: sordjap.ic21)",
         false,
         {{"b0a4b3658fde68cb1f344dfb095bac16a78e9b3e", 8192, "sordjap.ic21 (MAME's m5)", S::Ideal}}},
        {"m5.monitor_eu",
         "Sord M5 monitor ROM, European (8K: sordint.ic21)",
         false,
         {{"ac042c4ae8272ad6abe09ae83492ef9a0026d0b2", 8192, "sordint.ic21 (MAME's m5p)", S::Ideal}}},
        {"m5.fd5",
         "FD-5 disk unit ROM (16K: its own Z80 and uPD765; optional)",
         false,
         {{"b729500d3d2b2e807d384d44b76ea5ad23996f4a", 16384, "sordfd5.rom (MAME's m5)", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<M5>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Func", "Tab"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Underscore", "`"},
        {"Key Backslash", "Backspace"},
        {"Key At", "["},
        {"Key Left Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Right Bracket", "\\"},
        {"Key Comma", ","},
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
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& m5_factory() {
  static const M5Factory factory;
  return factory;
}

} // namespace vitrine::cores
