// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/mame/casio/pv2000.cpp (the machine's port wiring, keyboard matrix and cassette interface)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Casio PV-2000 (1983), Vitrine's own. Written from MAME's pv2000 driver (BSD-3-Clause: the machine's
// wiring and input ports) and the BIOS's own code, disassembled for the keyboard scan, the VDP's NMI, the
// keyboard-change IRQ and the cassette routines. See docs/pv2000.md.
//
// The machine: a Z80 at 3.579545 MHz (the 7.15909 MHz crystal / 2); a TMS9928A on a 10.738635 MHz crystal
// (5.3693175 MHz dots, memory-mapped at &4000/&4001, 16K of VRAM, NTSC 60 Hz), its /INT wired to the Z80's
// /NMI; 4K of RAM at &7000; a 16K BIOS at &0000; an 8K or 16K cartridge at &C000; an SN76489A on the CPU
// clock at port &40; and a cassette interface controlled by port &00 (bit 0 the motor) and port &60 (bit 0
// data). Keyboard columns are selected by port &20, read as a high nibble on port &10 and a low nibble on
// port &20; the modifiers (Color, Func, Shift) are on port &40. A key pressed while column &0F is selected
// raises the maskable interrupt, which the BIOS handles in mode 0 (RST 38, the keyboard/echo handler).

#include "cores/pv2000/pv2000.h"

#include "common/hash.h"
#include "cores/pv2000/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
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
using devices::Sn76489;
using devices::Tms9918;

// ---- clocks: the CPU crystal 7.15909 MHz / 2 = 3.579545 MHz; the VDP's 5.3693175 MHz dots are exactly
// 3/2 of the CPU clock (VDP crystal 10.738635 MHz / 2) ----
constexpr int kCpuHz = 3'579'545;
constexpr double kCpuHzExact = 3'579'545.0;
constexpr std::uint64_t kCpuCrystal = 7'159'090;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; } // the first cycle at or after

constexpr std::size_t kRamSize = 0x1000;
constexpr std::uint16_t kRamBase = 0x7000; // and a memory cartridge's follows it, from 0x8000
constexpr std::uint16_t kVdpBase = 0x4000;
constexpr std::uint16_t kCartBase = 0xC000;
constexpr std::size_t kCart8K = 0x2000;
constexpr std::size_t kCart16K = 0x4000;

// The cassette interface's bit clock. Each port &60 access (the ROM's IN in its bit routine and the OUT that
// follows it) is paced to the clock: two ticks make a bit cell. The fast mode (port &00 bit 2, the BIOS
// filename's "(F)" option) is four times the slow mode: 300 and 1200 baud, about 11,958 and 2,990 CPU cycles
// a bit. The same tick reads and writes: tapes (CSW and WAV alike) play back at their recorded speed.
constexpr std::int64_t kTapeTickSlow = 5'979;
constexpr std::int64_t kTapeTickFast = 1'495;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The Casio PV-2000 (\"Rakuga\"), NTSC (60 Hz).", "PV2000",
               {{"PV2000", "Casio PV-2000"}});
    s.add_enum("memory_cartridge", "Memory cartridge",
               "Casio's extra memory for BASIC, in the slot beside the game cartridge's.", "none",
               {{"none", "None (4K)"}, {"or104", "OR-104 (4K more)"}, {"or116", "OR-116 (16K more)"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the BIOS turns the cassette's motor on and off (port &00 bit 0).",
               true);
    s.add_enum("vdp_timing", "VDP access timing",
               "How the video chip serves the CPU's VRAM reads and writes. Real: at its own access slots, so a "
               "program that writes faster than the chip allows loses bytes, as on the machine. Ideal: every "
               "access at once.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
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
    s.add_enum("signal", "Signal",
               "The picture as the VDP's colours (clean), or as a TV shows the composite signal (colour smears a "
               "little and fine detail fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
    s.add_int("sn_volume", "SN76489A volume", "The SN76489A's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

const char* const kTapeButtonNames[] = {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block",
                                        "Record Tape"};
constexpr std::size_t kTapeButtonCount = 6;

class Pv2000;

struct Link {
  Pv2000* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Pv2000 final : public Core,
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
                     private CartridgeInfo {
  friend struct Link;

public:
  explicit Pv2000(const CoreCreateParams& params)
      : cpu_(Link{this}), vdp_(Tms9918::Model::Tms9928A, 16384),
        tape_link_{[this] {
          TapeLink l;
          l.m = this;
          return l;
        }()},
        deck_(tape_link_, kCpuHzExact / 3'500'000.0), controller_def_("Casio PV-2000 Controller") {
    const auto& sync = params.sync_settings;
    auto rom = params.firmware ? params.firmware("pv2000.bios") : std::nullopt;
    if (!rom || rom->size() != 0x4000) {
      throw std::runtime_error("The Casio PV-2000 needs its BIOS (pv2000.bios): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    const std::string& more = sync.get_string("memory_cartridge");
    ram_.assign(kRamSize + (more == "or104" ? 0x1000u : more == "or116" ? 0x4000u : 0u), 0);
    auto_tape_ = sync.get_bool("auto_tape");
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");

    for (auto& col : key_index_) {
      col.fill(-1);
    }
    for (std::size_t col = 0; col < pv2000::kMatrix.size(); ++col) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = pv2000::kMatrix[col][bit];
        if (name != nullptr) {
          const bool joystick = name[0] == 'P' || std::string_view(name).starts_with("Attack ");
          key_index_[col][bit] = static_cast<int>(controller_def_.add_button(name, joystick ? "Joystick" : "Keyboard"));
        }
      }
    }
    for (std::size_t i = 0; i < pv2000::kModifiers.size(); ++i) {
      mod_index_[i] = static_cast<int>(controller_def_.add_button(pv2000::kModifiers[i], "Keyboard"));
    }
    for (std::size_t i = 0; i < kTapeButtonCount; ++i) {
      tape_buttons_.push_back(controller_def_.add_button(kTapeButtonNames[i], "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    sn_.reset(true);
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);
    vdp_frame_end_ = vdp_.frame_dots();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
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
        // the reset key held: the CPU waits; the rest of the machine runs on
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
    if (composite_ && flags.render_video) {
      decode_tv();
    }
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
    // the TMS9928A's picture and its borders: 284 dots (13 + 256 + 15) by 243 lines (27 + 192 + 24) at 60 Hz,
    // drawn on a 4:3 NTSC screen as 284 x 243 doubled to 486 lines
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto* pixels = composite_ && !decoded_.empty() ? decoded_.data() : vdp_.pixels();
    return {pixels, w, h, w, w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    // dots: the VDP crystal 10.738635 MHz / 2; a frame is 342 x 262 dots
    return Rational{3 * kCpuCrystal, 4 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    composite_ = s.get_string("signal") == "Composite";
    if (composite_) {
      devices::TvDecoder::Params params;
      params.standard = devices::TvDecoder::Standard::Ntsc;
      params.input = devices::TvDecoder::Input::Composite;
      // the subcarrier against the 5.369 MHz dots: NTSC's is exactly 2/3 of it
      params.subcarrier_num = 2;
      params.subcarrier_den = 3;
      params.pixel_hz = kCpuHzExact * 1.5;
      params.luma_hz = 2'800'000.0;
      params.chroma_hz = 800'000.0;
      params.delay_line = false;
      params.chroma_scale = 1.0f;
      decoder_.set_params(params);
      const auto size =
          static_cast<std::size_t>(Tms9918::kVisibleWidth) * static_cast<std::size_t>(vdp_.visible_lines());
      sig_y_.resize(size);
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
    sn_.set_volume(static_cast<int>(s.get_int("sn_volume")));
  }

  void decode_tv() {
    // TI's TMS9918A data manual Y, R-Y and B-Y levels, as used by the shared TMS9918 cores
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
    const auto to = devices::TvDecoder::differences(decoder_.params().standard);
    const auto* idx = vdp_.colour_indices();
    for (std::size_t i = 0; i < size; ++i) {
      const auto& level = kLevels[idx[i] & 15];
      sig_y_[i] = static_cast<float>(level[0]) / 100.0f;
      sig_u_[i] = static_cast<float>(level[2] - 47) / 100.0f * to.u;
      sig_v_[i] = static_cast<float>(level[1] - 47) / 100.0f * to.v;
    }
    const double ratio = 2.0 / 3.0;
    const double per_line = std::fmod(Tms9918::kLineDots * ratio, 1.0);
    const double per_frame = std::fmod(per_line * vdp_.lines(), 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (counters_.frame & 1) != 0,
                    decoded_.data(), w);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("pv2000", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("keyb_column", keyb_column_);
        ar.sync("irq_line", irq_line_);
        ar.sync("last_key", last_key_pressed_);
        ar.sync("last_vdp_int", last_vdp_int_);
        ar.sync("cass_conf", cassette_conf_);
        ar.sync("tape_wav", tape_wav_);
        ar.sync("motor", motor_);
        ar.sync("tape_out", tape_out_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync("tape_tick", tape_tick_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync("mods", mods_);
        ar.sync_array("ram", std::span(ram_));
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "pv2000/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) {
    if (a < 0x4000) {
      return rom_[a];
    }
    if (a == kVdpBase || a == kVdpBase + 1) {
      const auto t = now();
      const auto dot = dot_of(t);
      const auto v = a == kVdpBase ? vdp_.read_data(dot) : vdp_.read_status(dot);
      next_sync_ = t;
      return v;
    }
    if (a >= kRamBase && a < kRamBase + ram_.size()) {
      return ram_[a - kRamBase];
    }
    if (a >= kCartBase && !cart_.empty()) {
      return cart_[(a - kCartBase) & (cart_.size() - 1)];
    }
    return 0xFF;
  }

  // The debugger's own view, without the VDP's or the tape's side effects.
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const {
    if (a < 0x4000) {
      return rom_[a];
    }
    if (a == kVdpBase) {
      return 0xFF;
    }
    if (a == kVdpBase + 1) {
      return vdp_.status();
    }
    if (a >= kRamBase && a < kRamBase + ram_.size()) {
      return ram_[a - kRamBase];
    }
    if (a >= kCartBase && !cart_.empty()) {
      return cart_[(a - kCartBase) & (cart_.size() - 1)];
    }
    return 0xFF;
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true); // (the debugger's write watchpoints)
    }
    if (a >= kRamBase && a < kRamBase + ram_.size()) {
      ram_[a - kRamBase] = v;
      return;
    }
    if (a == kVdpBase) {
      const auto t = now();
      vdp_.write_data(v, dot_of(t));
      next_sync_ = t;
      return;
    }
    if (a == kVdpBase + 1) {
      const auto t = now();
      vdp_.write_control(v, dot_of(t));
      next_sync_ = t;
      return;
    }
  }

  // Every access to the cassette's data port is paced to the interface's bit clock (two ticks a bit).
  void tape_clock_tick() {
    const auto t = now();
    if (t < tape_tick_) {
      cpu_.TotalExecutedCycles += tape_tick_ - t;
    }
    const bool fast = (cassette_conf_ & 0x04) != 0;
    const auto period = fast ? kTapeTickFast : kTapeTickSlow;
    tape_tick_ = now() + period;
  }

  std::uint8_t in(std::uint16_t port) {
    switch (port & 0xFF) {
    case 0x00: // the cassette configuration is write-only
      return 0xFF;
    case 0x10: { // the keyboard column's high nibble (bits 4-7), in the low four bits
      polled_ = true;
      const auto column = static_cast<std::size_t>(keyb_column_ & 0x0F);
      return column < 9 ? static_cast<std::uint8_t>((matrix_[column] >> 4) & 0x0F) : 0;
    }
    case 0x20: { // the keyboard column's low nibble (bits 0-3), upper bits high
      polled_ = true;
      const auto column = static_cast<std::size_t>(keyb_column_ & 0x0F);
      return static_cast<std::uint8_t>(0xF0 | (column < 10 ? (matrix_[column] & 0x0F) : 0));
    }
    case 0x40: // the modifiers (Color, Func, Shift), upper bits high
      polled_ = true;
      return static_cast<std::uint8_t>(0xF0 | (mods_ & 0x07));
    case 0x60: { // the cassette's data in: bit 0 data, bit 1 high and bit 2 low (the ROM checks both)
      tape_clock_tick();
      const bool level = deck_.playing() && deck_.ear_bit(now());
      return static_cast<std::uint8_t>(2 | (level ? 1 : 0));
    }
    case 0x90: // the parallel printer's status: ready
      return 0x00;
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = now();
    switch (port & 0xFF) {
    case 0x00: { // the cassette: bit 0 runs the motor (the other bits select the tape's mode)
      cassette_conf_ = static_cast<std::uint8_t>(v & 0x0F);
      const bool motor = (v & 0x01) != 0;
      if (motor != motor_) {
        motor_ = motor;
        if (motor) {
          tape_tick_ = t;
          // bit 3 selects the tape's direction: set on LOAD (port &00 = &09/&0D), clear on SAVE (&03/&07)
          const bool reading = (cassette_conf_ & 0x08) != 0;
          if (reading && auto_tape_ && deck_.loaded() && !deck_.playing() && !deck_.recording()) {
            deck_.play();
          }
        } else if (deck_.playing()) {
          deck_.stop(false);
        }
        next_sync_ = t;
      }
      return;
    }
    case 0x20: // the keyboard column; a write also clears the keyboard-change interrupt
      keyb_column_ = static_cast<std::uint8_t>(v & 0x0F);
      irq_line_ = false;
      next_sync_ = t;
      return;
    case 0x40: // the SN76489A
      sn_catch_up(t);
      sound_latch_ = v;
      sn_write_ = true;
      return;
    case 0x60: { // the cassette's data out (bit 0), paced by the bit clock
      tape_clock_tick();
      const bool level = (v & 0x01) != 0;
      if (level != tape_out_) {
        tape_out_ = level;
        if (deck_.recording()) {
          deck_.record_level(level, now());
        }
      }
      return;
    }
    default:
      return;
    }
  }

  // ---- the devices' clocks, brought up to the CPU ----

  void sync() {
    const auto t = now();
    vdp_.run_to(dot_of(t));
    const bool vdp_int = vdp_.interrupt();
    if (vdp_int != last_vdp_int_) {
      // The VDP's /INT is the Z80's /NMI (rising edge); while column &0F is selected it also samples the
      // keyboard and raises the maskable interrupt when the pressed key changes (MAME's pv2000_vdp_interrupt).
      cpu_.SetNonMaskableInterrupt(vdp_int);
      if (keyb_column_ == 0x0F) {
        std::uint8_t key_pressed = 0;
        for (std::size_t column = 0; column < 9; ++column) {
          key_pressed = static_cast<std::uint8_t>(key_pressed | matrix_[column]);
        }
        if (key_pressed != 0 && last_key_pressed_ != key_pressed) {
          irq_line_ = true;
        }
        last_key_pressed_ = key_pressed;
      }
      last_vdp_int_ = vdp_int;
    }
    cpu_.FlagI = irq_line_;
    next_sync_ = std::min(cycle_of(vdp_.next_event()), t + 1);
    next_sync_ = std::max(next_sync_, t + 1);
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
    // RAM at power-on: a fixed pattern, so runs repeat (the BIOS probes and clears it anyway)
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    sn_.reset(true);
    keyb_column_ = 0;
    irq_line_ = false;
    last_key_pressed_ = 0;
    last_vdp_int_ = false;
    cassette_conf_ = 0;
    motor_ = false;
    tape_out_ = false;
    sound_latch_ = 0;
    sn_write_ = false;
    tape_tick_ = 0;
    next_sync_ = now();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    keyb_column_ = 0;
    irq_line_ = false;
    last_key_pressed_ = 0;
    last_vdp_int_ = false;
    motor_ = false;
    next_sync_ = now();
  }

  // ---- input and the tape ----

  void read_controls(const InputFrame& input) {
    for (std::size_t col = 0; col < matrix_.size(); ++col) {
      std::uint8_t bits = 0;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int index = key_index_[col][bit];
        if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
          bits = static_cast<std::uint8_t>(bits | (1u << bit));
        }
      }
      matrix_[col] = bits;
    }
    std::uint8_t mods = 0;
    for (std::size_t i = 0; i < mod_index_.size(); ++i) {
      const int index = mod_index_[i];
      if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
        mods = static_cast<std::uint8_t>(mods | (1u << i));
      }
    }
    mods_ = mods;
  }

  struct TapeLink final : devices::TapeHost {
    Pv2000* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  // The deck's level before its first period is the period's own level (the formats give one per period).
  void prime_tape_level() {
    const auto& blocks = deck_.blocks();
    const int b = deck_.current_block();
    if (b < 0 || b >= static_cast<int>(blocks.size())) {
      return;
    }
    const auto& block = blocks[static_cast<std::size_t>(b)];
    if (block.periods.empty()) {
      return;
    }
    const auto p = static_cast<std::size_t>(std::max(deck_.position(), 0)) % block.periods.size();
    if (p < block.levels.size()) {
      deck_.set_ear_level(block.levels[p] != 0);
    } else {
      deck_.set_ear_level(p == 0 ? block.initial_level : false);
    }
  }

  void tape_button(int b) {
    switch (b) {
    case 0:
      prime_tape_level();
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
      // the cassette output line is already at its idle level (the BIOS leaves it high after its boot reset)
      if (deck_.recording()) {
        deck_.record_level(tape_out_, now());
      }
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
    tape_wav_ = false;
    if (e != nullptr) {
      tape_wav_ = !e->value.empty() && e->value.front().type == devices::TapeBlockType::WavRecording;
      deck_.load(e->value);
      prime_tape_level();
    }
    next_sync_ = now();
  }

  // ---- MediaBay: the cartridge and the tape ----

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == kCartSlot) {
      if (image.empty() || image.size() > kCart16K) {
        throw std::runtime_error("Not a PV-2000 cartridge: it is " + std::to_string(image.size()) +
                                 " bytes (an 8K or 16K ROM is expected)");
      }
      // 8K cartridges mirror at &E000; shorter dumps are padded with &FF to the next 8K
      const std::size_t padded = image.size() <= kCart8K ? kCart8K : kCart16K;
      image.resize(padded, 0xFF);
      cart_ = std::move(image);
      cart_name_ = std::move(name);
      power_on();
      return 0;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on the PV-2000");
    }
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

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kCartSlot) {
      if (!index && !cart_.empty()) {
        cart_.clear();
        cart_name_.clear();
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
  // A software-list cartridge that comes as more than one file (its 8K halves) is one 8K or 16K ROM.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(
      std::size_t slot, std::span<const NamedFile> files) const override {
    if (slot != kCartSlot || files.size() < 2) {
      return std::nullopt;
    }
    std::vector<std::uint8_t> image;
    for (const auto& f : files) {
      const auto dot = f.name.find_last_of('.');
      std::string ext = dot == std::string::npos ? std::string() : f.name.substr(dot + 1);
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext != "bin" && ext != "rom" && ext != "col") {
        return std::nullopt;
      }
      image.insert(image.end(), f.data.begin(), f.data.end());
    }
    if (image.size() != kCart8K && image.size() != kCart16K) {
      return std::nullopt;
    }
    return image;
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
  [[nodiscard]] bool light_on() const override { return deck_.playing() || deck_.recording(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return pv2000::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pv2000"}; }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = kCpuHz;
    c.sn_feedback = 0x0003;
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
    Pv2000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto address = static_cast<std::uint16_t>(a);
      if (address >= kRamBase && address < kRamBase + m->ram_.size()) {
        m->ram_[address - kRamBase] = v;
      }
    }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const Pv2000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartDomain final : MemoryDomain {
    const Pv2000* m = nullptr;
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
      bios_domain_.rebind(rom_);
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
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  Tms9918 vdp_;
  Sn76489 sn_;
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> cart_;
  std::string cart_name_;
  // the keyboard (active high) and modifiers
  std::array<std::array<int, 8>, 10> key_index_{};
  std::array<int, 3> mod_index_{};
  std::array<std::uint8_t, 10> matrix_{};
  std::uint8_t mods_ = 0;
  std::uint8_t keyb_column_ = 0;
  bool irq_line_ = false;
  std::uint8_t last_key_pressed_ = 0;
  bool last_vdp_int_ = false;
  std::uint8_t cassette_conf_ = 0;
  bool motor_ = false, tape_out_ = false;
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  std::int64_t sn_cycle_ = 0;
  std::int64_t tape_tick_ = 0;
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the TV's decoder (cosmetic: not state)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;

  // the tape
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true;
  bool tape_wav_ = false; // the loaded tape is a WAV (kept in the state; CSW and WAV now play alike)
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, kTapeButtonCount> tape_held_{};

  // the controls
  ControllerDefinition controller_def_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;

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
  ByteSpanDomain bios_domain_{"BIOS ROM", {}, false};
  CartDomain cart_domain_;
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"cart", "Cartridge", {"bin", "rom", "col"}, false},
                                       {"tape", "Tape", {"wav", "csw", "tzx", "tap", "pzx"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false); // the CPU's data reads (not its opcode fetches)
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return 0xFF; } // nothing drives the bus: IM 0 takes RST 38 at the keyboard handler
void Link::OnExecFetch(std::uint16_t /*a*/) {}

class Pv2000Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pv2000",
                                "",
                                "Casio PV-2000",
                                "Casio PV-2000",
                                "Vitrine contributors",
                                "The Casio PV-2000 (\"Rakuga Kids\"), the 1983 Z80 home computer with a TMS9928A, "
                                "an SN76489A, a cartridge slot and a cassette interface.",
                                "Casio", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9918A", "Texas Instruments SN76489A", "4K, 8K or 20K",
         "cartridge, cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pv2000.bios",
         "Casio PV-2000 BIOS (16K: hn613128pc64.bin)",
         true,
         {{"94b5f54dd7bce321e377fdaaf592acd3870cf621", 16384, "hn613128pc64.bin (MAME's pv2000 set)", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pv2000>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Color", "Right Alt"},
        {"Key Func", "Tab"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Hiragana", "CapsLock"},
        {"Key Stop", "Escape"},
        {"Key Home", "Home"},
        {"Key Del", "Backspace, Delete"},
        {"Key Mode", "Insert"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Yen", "\\"},
        {"Key At", "["},
        {"Key Left Bracket", "]"},
        {"Key Right Bracket", "\\"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key IN4_1", "Page Up"},
        {"Key IN4_2", "Page Down"},
        {"Key IN8_7", "End"},
        {"Key CRSR Left", "Left, Keypad 4"},
        {"Key CRSR Right", "Right, Keypad 6"},
        {"Key CRSR Up", "Up, Keypad 8"},
        {"Key CRSR Down", "Down, Keypad 2"},
        {"Key CRSR Up+Left", "Keypad 7"},
        {"Key CRSR Down+Left", "Keypad 1"},
        {"Key CRSR Down+Right", "Keypad 3"},
        {"Key CRSR Up+Right", "Keypad 9"},
        {"P1 Up", "Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Pad1 Right, Pad1 LStickRight"},
        {"Attack 0", "Left Ctrl, Pad1 A"},
        {"Attack 1", "Left Alt, Pad1 B"},
        {"Attack 2", "Pad1 X"},
        {"Attack 3", "Pad1 Y"},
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

const emu::CoreFactory& pv2000_factory() {
  static const Pv2000Factory factory;
  return factory;
}

} // namespace vitrine::cores
