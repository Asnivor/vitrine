// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/osi/osi.cpp, osi.h and osi_v.cpp (copyright-holders Curt Coder, Robbbert,
//               Wilbert Pol; BSD-3-Clause): the memory maps, keyboard matrix, video modes, sound
//               interfaces, cassette timers and machine descriptions.
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Ohio Scientific Superboard II Model 600, Challenger 1P Series 2 and Compukit UK101
// (docs/osi.md). A 6502 at 0.98304 MHz on the OSI machines and 1 MHz on the UK101, 8K of Microsoft
// BASIC at A000, SYNMON (or MONUK02) at F800, 1K of video RAM at D000, the 8 x 8 keyboard matrix
// at DF00 (DC00-DFFF on the UK101), an MC6850 ACIA at F000 clocked at 4800 Hz for the 300-baud
// Kansas City cassette, and the 540/630 character display (32 x 32 on the Superboard II, 32 x 32
// or 64 x 16 with colour RAM on the 1P, 64 x 16 on the UK101). The Superboard II and 1P have a
// 4-bit DAC on the keyboard latch; the 1P adds the 630 board's tone generator.

#include "cores/osi/osi.h"

#include "common/hash.h"
#include "cores/osi/cassette.h"
#include "cores/osi/firmware.h"
#include "cores/osi/keyboard.h"
#include "cores/osi/video.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;
using namespace osi;

constexpr std::size_t kTapeSlot = 0;
constexpr std::size_t kNoButton = 0xffff;
constexpr int kDacStep = 1306;       // the 5 V ladder through the 0.5 route, as MAME's discrete mixing
constexpr int kBeepAmplitude = 5461; // half the beeper's third of full scale (MAME's 0.5 route)
constexpr std::int64_t kAccelerateWindowCycles = 400'000;

const SettingsSchema& sync_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the Ohio Scientific Superboard II Model 600, the Challenger 1P Series 2 "
               "(the same ROMs with the 630 colour video and tone board), or the Compukit UK101 "
               "(64 x 16 display, 1 MHz, MONUK02).",
               "Superboard II",
               {{"Superboard II", "Superboard II Model 600"},
                {"Challenger 1P", "Challenger 1P Series 2"},
                {"UK101", "Compukit UK101"}});
    s.add_enum("ram", "RAM",
               "The RAM fitted at 0000. MAME's Superboard II and UK101 sets offer 4K and 8K, the 1P 8K "
               "and 20K; the larger sizes fill the map the same way up to 32K.",
               "4", {{"4", "4 KB"}, {"8", "8 KB"}, {"16", "16 KB"}, {"20", "20 KB"}, {"32", "32 KB"}});
    s.add_enum("basic", "BASIC ROM",
               "The 8K Microsoft BASIC's B000 chip: MAME's original or fixed (garbage-collection fix) version.",
               "Original", {{"Original", "Original (basus03)"}, {"Fixed", "Fixed (basic3.rom)"}});
    s.add_enum("monitor", "UK101 monitor ROM",
               "The UK101's MONUK02 monitor: the 64 x 16 final ROM or the 32 x 32 prototype.", "MONUK02",
               {{"MONUK02", "MONUK02 (64 x 16)"}, {"MONUK02 32x32", "MONUK02 prototype (32 x 32)"}});
    s.add_bool("accelerate", "Accelerate cassette loading",
               "While the loader polls the ACIA's status register, the cassette clocks are moved on to the next "
               "byte: every bit is still decoded from the waveform, in a fraction of the time. Off, tapes play in "
               "real time.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("tape_output", "Saved tape format",
               "What a tape recorded on the deck is written back as: a 44.1 kHz WAV, or the .lod text "
               "the ACIA carried.",
               "wav", {{"wav", "WAV audio"}, {"lod", "LOD text"}});
    return s;
  }();
  return schema;
}

class Osi;

struct Bus {
  Osi* machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

struct TapeEntry {
  std::vector<devices::TapeBlock> blocks;
};

class Osi final : public Core,
                  private MemoryDomains,
                  private OnScreenKeyboard,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private MediaBay,
                  private DriveLight,
                  private TapeDeckStatus {
  friend struct Bus;

public:
  explicit Osi(const CoreCreateParams& params);

  const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  VideoView video() const override { return video_.view(); }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(cpu_hz_), static_cast<std::uint64_t>(frame_cycles_)};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override;
  void sync_state(StateArchive& archive) override;

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    default:
      return nullptr;
    }
  }

private:
  struct TapeLink final : devices::TapeHost {
    explicit TapeLink(Osi* owner) : machine(owner) {}
    Osi* machine = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(machine->cpu_cycles_); }
  };

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Osi& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override;
    void poke(std::uint64_t address, std::uint8_t value) override;

  private:
    Osi& machine_;
  };

  // ---- construction helpers ----
  void load_firmware(const CoreCreateParams& params);
  void build_controller();

  // ---- running ----
  [[nodiscard]] std::int64_t now_subticks() const {
    return static_cast<std::int64_t>(cpu_cycles_) * subticks_per_cycle_;
  }
  void run_tape_events(std::int64_t limit_subticks, bool stop_on_byte, bool stop_on_stop);
  void accelerate_tape();
  void power_on();
  void reset_machine();
  void read_input(const InputFrame& input);
  void read_tape_buttons(const InputFrame& input);
  void tape_button(int button);
  void tick_cpu();
  void tick_sound();
  void update_dac();
  [[nodiscard]] std::uint32_t synth_time() const {
    return static_cast<std::uint32_t>(frame_cycle_index_ % frame_cycles_);
  }

  // ---- bus ----
  [[nodiscard]] bool is_ram(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const;
  std::uint8_t read_bus(std::uint16_t address);
  void write_bus(std::uint16_t address, std::uint8_t value);

  // ---- devices ----
  std::uint8_t keyboard_columns() const;
  std::uint8_t keyboard_read();
  void keyboard_write(std::uint8_t value);
  std::uint8_t acia_read(int reg);
  void acia_write(int reg, std::uint8_t value);
  void ctrl_write(std::uint8_t value);
  void osi630_sound_w(std::uint8_t value);
  void osi630_ctrl_w(std::uint8_t value);

  // ---- media ----
  void load_tape();
  void sync_cassette_transport();

  // ---- services ----
  std::span<MemoryDomain* const> domains() override { return domain_list_; }
  MemoryDomain* main_memory() override { return &main_domain_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_rows(model_); }
  KeyboardStyle keyboard_style() const override { return {"osi"}; }
  std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  std::uint64_t total_cycles() const override { return cpu_cycles_; }
  std::string cpu_name() const override { return "6502"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override;
  std::string trace_header() const override { return "6502 PC, opcode, A X Y S P, cycles"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

  // MediaBay
  std::span<const MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  bool seek(std::size_t slot, std::size_t position) override;
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override;

  // DriveLight
  bool light_on() const override { return deck_.playing() || deck_.recording(); }
  std::string light_label() const override { return "Tape"; }

  // TapeDeckStatus
  std::size_t media_slot() const override { return kTapeSlot; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  bool tape_recording() const override { return deck_.recording(); }
  std::optional<BlankTape> blank_tape() const override;
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override;
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  std::vector<Block> block_details() const override;

  // ---- state ----
  Model model_;
  bool uk101_;
  bool challenger_;
  int cpu_hz_;
  int frame_cycles_;
  int refresh_hz_;
  int subticks_per_cycle_;
  int w_period_;
  int r_period_;
  std::size_t ram_bytes_ = 0;
  bool accelerate_ = true;
  std::string save_format_ = "wav";

  std::array<std::uint8_t, 0x2000> basic_rom_{};
  std::array<std::uint8_t, 0x0800> monitor_rom_{};
  std::array<std::uint8_t, 0x0800> font_{};
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x0400> video_ram_{};
  std::array<std::uint8_t, 0x0400> colour_ram_{};

  std::uint8_t key_latch_ = 0;
  bool shift_lock_ = false;
  bool shift_lock_held_ = false;
  std::array<bool, kKeyCount> key_down_{};
  std::array<std::uint8_t, 8> rows_{};
  bool power_held_ = false;
  bool reset_held_ = false;
  bool polled_ = false;

  bool mode_64_ = false;
  bool colour_enable_ = false;

  bool sound_enabled_ = false;
  bool sound_held_ = false;
  int dac_bits_ = 0;
  int dac_level_ = 0;
  bool dac_gate_ = true;
  bool beep_enabled_ = false;
  int beep_clock_ = 300;
  int beep_half_cycles_ = 1;
  int beep_ticks_left_ = 0;
  bool beep_level_ = false;

  std::uint64_t cpu_cycles_ = 0;
  std::int64_t next_w_tick_ = 0;
  std::int64_t next_r_tick_ = 0;
  int frame_cycle_index_ = 0;

  TapeLink tape_link_{this};
  devices::Mc6850 acia_;
  Cassette cassette_;
  devices::TapeDeck deck_;
  MediaQueue<TapeEntry> tapes_;
  std::vector<MediaSlot> media_slots_{{"tape", "Cassette", {"lod", "wav", "csw"}}};
  std::array<bool, 6> tape_held_{};

  Bus bus_{this};
  devices::M6502<Bus> cpu_;
  Video video_;
  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;
  FrameCounters counters_;

  ControllerDefinition controller_{"Ohio Scientific Keyboard"};
  std::array<std::size_t, kKeyCount> key_button_{};
  std::size_t power_button_ = 0;
  std::size_t reset_button_ = 0;
  std::size_t sound_button_ = kNoButton;
  std::array<std::size_t, 6> tape_buttons_{};

  BusDomain bus_domain_{*this};
  ByteSpanDomain main_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain colour_domain_{"Colour RAM", {}};
  ByteSpanDomain basic_domain_{"BASIC ROM", {}, false};
  ByteSpanDomain monitor_domain_{"Monitor ROM", {}, false};
  ByteSpanDomain font_domain_{"Character ROM", {}, false};
  std::vector<MemoryDomain*> domain_list_;

  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(const TraceLine&)> trace_;
};

// ---- construction ----

Osi::Osi(const CoreCreateParams& params)
    : model_(model_of(params.sync_settings.get_string("model"))), uk101_(model_ == Model::Uk101),
      challenger_(model_ == Model::Challenger), cpu_hz_(model_ == Model::Uk101 ? 1'000'000 : 983'040),
      frame_cycles_(model_ == Model::Uk101 ? 20'000 : 16'384), refresh_hz_(model_ == Model::Uk101 ? 50 : 60),
      subticks_per_cycle_(model_ == Model::Uk101 ? 24 : 500), w_period_(model_ == Model::Uk101 ? 5000 : 102'400),
      r_period_(model_ == Model::Uk101 ? 600 : 12'288),
      deck_(tape_link_, static_cast<double>(model_ == Model::Uk101 ? 1'000'000 : 983'040) / 3'500'000.0), bus_{this},
      cpu_(bus_, devices::M6502Variant::Nmos6502), video_(model_ == Model::Uk101 ? 50 : 60), bus_domain_(*this) {
  const auto& sync = params.sync_settings;
  const int ram_kb = std::stoi(sync.get_string("ram"));
  if (ram_kb != 4 && ram_kb != 8 && ram_kb != 16 && ram_kb != 20 && ram_kb != 32) {
    throw std::runtime_error("The OSI RAM size must be 4, 8, 16, 20 or 32 KB.");
  }
  ram_bytes_ = static_cast<std::size_t>(ram_kb) * 1024;
  ram_.assign(ram_bytes_, 0);
  accelerate_ = sync.get_bool("accelerate");
  load_firmware(params);
  build_controller();

  main_domain_.rebind(ram_);
  video_domain_.rebind(video_ram_);
  colour_domain_.rebind(colour_ram_);
  basic_domain_.rebind(basic_rom_);
  monitor_domain_.rebind(monitor_rom_);
  font_domain_.rebind(font_);
  domain_list_ = {&main_domain_, &bus_domain_, &video_domain_, &basic_domain_, &monitor_domain_, &font_domain_};
  if (challenger_) {
    domain_list_.push_back(&colour_domain_);
  }

  synth_.set_rates(static_cast<double>(cpu_hz_), kAudioSampleRate);
  synth_.end_frame(static_cast<std::uint32_t>(frame_cycles_));
  synth_.clear();
  put_settings(params.settings);
  power_on();
}

void Osi::load_firmware(const CoreCreateParams& params) {
  basic_rom_.fill(0xFF);
  monitor_rom_.fill(0xFF);
  font_.fill(0);
  const auto copy = [](std::span<std::uint8_t> dest, std::vector<std::uint8_t>&& src) {
    std::copy(src.begin(), src.end(), dest.begin());
  };
  if (uk101_) {
    copy(std::span(basic_rom_).subspan(0x0000, 0x0800), load_rom(params, kBasuk01));
    copy(std::span(basic_rom_).subspan(0x0800, 0x0800), load_rom(params, kBasus02));
    copy(std::span(basic_rom_).subspan(0x1000, 0x0800), load_rom(params, kBasuk03));
    copy(std::span(basic_rom_).subspan(0x1800, 0x0800), load_rom(params, kBasuk04));
    const auto monitor = params.sync_settings.get_string("monitor");
    const bool proto = monitor == "MONUK02 32x32" || monitor == "proto" || monitor == "32x32";
    copy(monitor_rom_, load_rom(params, proto ? kMonuk02Alt : kMonuk02));
    copy(font_, load_rom(params, kChguk101));
  } else {
    copy(std::span(basic_rom_).subspan(0x0000, 0x0800), load_rom(params, kBasus01));
    copy(std::span(basic_rom_).subspan(0x0800, 0x0800), load_rom(params, kBasus02));
    const bool fixed = params.sync_settings.get_string("basic") == "Fixed";
    copy(std::span(basic_rom_).subspan(0x1000, 0x0800), load_rom(params, fixed ? kBasic3 : kBasus03));
    copy(std::span(basic_rom_).subspan(0x1800, 0x0800), load_rom(params, kBasus04));
    copy(monitor_rom_, load_rom(params, kMonde01));
    copy(font_, load_rom(params, kChgsup2));
  }
}

void Osi::build_controller() {
  const auto keys = matrix_keys();
  for (std::size_t i = 0; i < kKeyCount; ++i) {
    std::string name = keys[i].name;
    if (uk101_ && name == "Key Line Feed") {
      name = "Key Caret";
    }
    key_button_[i] = controller_.add_button(name, "Keyboard");
  }
  reset_button_ = controller_.add_button("Reset", "Power");
  power_button_ = controller_.add_button("Power", "Power");
  if (!uk101_) {
    sound_button_ = controller_.add_button("Sound", "Sound");
  }
  static constexpr const char* kTapeNames[] = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                               "Next Tape Block", "Prev Tape Block", "Record Tape"};
  for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
    tape_buttons_[i] = controller_.add_button(kTapeNames[i], "Tape");
  }
}

void Osi::put_settings(const SettingsValues& settings) {
  const auto& format = settings.get_string("tape_output");
  save_format_ = format == "lod" ? "lod" : "wav";
}

// ---- machine state changes ----

void Osi::power_on() {
  cpu_cycles_ = 0;
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  video_ram_.fill(0);
  colour_ram_.fill(0);
  key_latch_ = 0;
  shift_lock_ = false;
  shift_lock_held_ = false;
  key_down_.fill(false);
  rows_.fill(0);
  mode_64_ = false;
  colour_enable_ = false;
  dac_gate_ = true;
  sound_enabled_ = false;
  sound_held_ = false;
  dac_bits_ = 0;
  dac_level_ = 0;
  beep_enabled_ = false;
  beep_clock_ = 300;
  beep_half_cycles_ = std::max(1, cpu_hz_ / (2 * beep_clock_));
  beep_ticks_left_ = 0;
  beep_level_ = false;
  power_held_ = false;
  reset_held_ = false;
  cassette_.reset();
  acia_.power_on();
  deck_.stop(false);
  cassette_.tape_transport(false, false);
  synth_.clear();
  video_.reset();
  cpu_.power_on();
  next_w_tick_ = now_subticks() + w_period_;
  next_r_tick_ = now_subticks() + r_period_;
  audio_ = {};
}

void Osi::reset_machine() {
  cpu_.reset_now();
  acia_.power_on();
  cassette_.master_reset();
  cassette_.tape_transport(deck_.playing(), deck_.ear_level());
}

// ---- input ----

void Osi::read_input(const InputFrame& input) {
  const auto keys = matrix_keys();
  for (std::size_t i = 0; i < kKeyCount; ++i) {
    const auto& key = keys[i];
    const bool down = input.pressed(key_button_[i]);
    if (key.shift_lock) {
      if (down && !shift_lock_held_) {
        shift_lock_ = !shift_lock_;
      }
      shift_lock_held_ = down;
    } else {
      key_down_[i] = down;
    }
  }
  if (sound_button_ != kNoButton) {
    const bool down = input.pressed(sound_button_);
    if (down && !sound_held_) {
      sound_enabled_ = !sound_enabled_;
    }
    sound_held_ = down;
  }
  rows_.fill(0);
  for (std::size_t i = 0; i < kKeyCount; ++i) {
    const auto& key = keys[i];
    if (key.shift_lock) {
      if (shift_lock_) {
        rows_[0] = static_cast<std::uint8_t>(rows_[0] | 0x01);
      }
    } else if (key_down_[i]) {
      rows_[static_cast<std::size_t>(key.row)] =
          static_cast<std::uint8_t>(rows_[static_cast<std::size_t>(key.row)] | (1U << key.bit));
    }
  }
}

void Osi::read_tape_buttons(const InputFrame& input) {
  for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
    const bool down = input.pressed(tape_buttons_[i]);
    if (down && !tape_held_[i]) {
      tape_button(static_cast<int>(i));
    }
    tape_held_[i] = down;
  }
}

void Osi::sync_cassette_transport() { cassette_.tape_transport(deck_.playing(), deck_.ear_level()); }

void Osi::tape_button(int button) {
  switch (button) {
  case 0:
    if (!deck_.recording()) {
      deck_.play();
      sync_cassette_transport();
    }
    break;
  case 1:
    deck_.stop(false);
    sync_cassette_transport();
    break;
  case 2:
    deck_.rewind();
    sync_cassette_transport();
    break;
  case 3:
    deck_.skip_block(true);
    sync_cassette_transport();
    break;
  case 4:
    deck_.skip_block(false);
    sync_cassette_transport();
    break;
  case 5:
    if (!deck_.recording()) {
      deck_.record();
      deck_.record_level(cassette_.output_level(), static_cast<std::int64_t>(cpu_cycles_));
    }
    break;
  default:
    break;
  }
}

// ---- running ----

FrameResult Osi::run_frame(const InputFrame& input, RunFlags flags) {
  const bool power = input.pressed(power_button_);
  const bool reset = input.pressed(reset_button_);
  if (power && !power_held_) {
    power_on();
  } else if (reset && !reset_held_) {
    reset_machine();
  }
  power_held_ = power;
  reset_held_ = reset;
  read_input(input);
  read_tape_buttons(input);
  polled_ = false;
  for (frame_cycle_index_ = 0; frame_cycle_index_ < frame_cycles_; ++frame_cycle_index_) {
    run_tape_events(now_subticks(), false, false);
    tick_cpu();
    tick_sound();
    ++cpu_cycles_;
    run_tape_events(now_subticks(), false, false);
  }
  if (flags.render_video) {
    const std::span<const std::uint8_t> colour =
        challenger_ ? std::span<const std::uint8_t>(colour_ram_) : std::span<const std::uint8_t>{};
    video_.render(model_, mode_64_, colour_enable_, video_ram_, colour, font_, true);
    video_.present(true);
  }
  const auto samples = synth_.end_frame(static_cast<std::uint32_t>(frame_cycles_));
  audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
  ++counters_.frame;
  counters_.is_lag = !polled_;
  if (!polled_) {
    ++counters_.lag_count;
  }
  return {!polled_, static_cast<std::uint64_t>(frame_cycles_)};
}

void Osi::run_tape_events(std::int64_t limit_subticks, bool stop_on_byte, bool stop_on_stop) {
  while (true) {
    if (stop_on_byte && (acia_.peek(0) & 0x01) != 0) {
      break;
    }
    if (stop_on_stop && !deck_.playing()) {
      break;
    }
    const std::int64_t next = std::min(next_w_tick_, next_r_tick_);
    if (next > limit_subticks) {
      break;
    }
    const auto cpu_cycle = static_cast<std::int64_t>(next / subticks_per_cycle_);
    if (next_w_tick_ <= next_r_tick_) {
      cassette_.tick_4800(cpu_cycle, acia_, deck_);
      next_w_tick_ += w_period_;
    } else {
      cassette_.tick_40000(cpu_cycle, deck_);
      next_r_tick_ += r_period_;
    }
  }
}

void Osi::accelerate_tape() {
  const std::int64_t next = std::min(next_w_tick_, next_r_tick_);
  const std::int64_t base = std::max(now_subticks(), next);
  run_tape_events(base + kAccelerateWindowCycles * subticks_per_cycle_, true, true);
}

void Osi::tick_cpu() {
  if (trace_ || exec_hook_ || step_hook_) {
    const bool starting = cpu_.sync();
    const auto address = cpu_.address();
    cpu_.decode();
    if (starting) {
      if (exec_hook_) {
        exec_hook_(address);
      }
      if (step_hook_) {
        step_hook_({address, 0x100u + cpu_.S, cpu_.interrupting()});
      }
      if (trace_) {
        char regs[96];
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%02X Cy:%llu", cpu_.A, cpu_.X, cpu_.Y, cpu_.S,
                      cpu_.P, static_cast<unsigned long long>(cpu_cycles_));
        char at[8];
        std::snprintf(at, sizeof at, "$%04X", address);
        trace_({std::string(at) + "  " + disassemble(address).text, regs});
      }
    }
    cpu_.access();
  } else {
    cpu_.tick();
  }
}

void Osi::tick_sound() {
  if (!challenger_ || !beep_enabled_) {
    return;
  }
  if (--beep_ticks_left_ <= 0) {
    beep_ticks_left_ = beep_half_cycles_;
    beep_level_ = !beep_level_;
    const int delta = beep_level_ ? kBeepAmplitude : -kBeepAmplitude;
    synth_.add_delta(synth_time(), delta, delta);
  }
}

void Osi::update_dac() {
  if (uk101_) {
    return;
  }
  const bool on = sound_enabled_ && (!challenger_ || dac_gate_);
  const int target = on ? static_cast<int>(std::popcount(static_cast<unsigned>(dac_bits_))) * kDacStep : 0;
  const int delta = target - dac_level_;
  if (delta != 0) {
    dac_level_ = target;
    synth_.add_delta(synth_time(), delta, delta);
  }
}

// ---- bus ----

bool Osi::is_ram(std::uint16_t address) const {
  if (address < ram_bytes_) {
    return true;
  }
  if (address >= 0xD000 && address < 0xD400) {
    return true;
  }
  return challenger_ && address >= 0xD400 && address < 0xD800;
}

std::uint8_t Osi::peek_bus(std::uint16_t address) const {
  if (address < ram_bytes_) {
    return ram_[address];
  }
  if (address >= 0xA000 && address < 0xC000) {
    return basic_rom_[static_cast<std::size_t>(address - 0xA000)];
  }
  if (address >= 0xD000 && address < 0xD400) {
    return video_ram_[static_cast<std::size_t>(address - 0xD000)];
  }
  if (challenger_ && address >= 0xD400 && address < 0xD800) {
    return colour_ram_[static_cast<std::size_t>(address - 0xD400)];
  }
  if (address >= 0xF800) {
    return monitor_rom_[static_cast<std::size_t>(address - 0xF800)];
  }
  if (uk101_) {
    if (address >= 0xDC00 && address < 0xE000) {
      return keyboard_columns();
    }
    if (address >= 0xF000 && address < 0xF100) {
      return acia_.peek(address & 1);
    }
  } else {
    if (address == 0xDF00) {
      return keyboard_columns();
    }
    if (address >= 0xF000 && address <= 0xF001) {
      return acia_.peek(address & 1);
    }
  }
  return 0xFF;
}

std::uint8_t Osi::read_bus(std::uint16_t address) {
  if (address < ram_bytes_) {
    return ram_[address];
  }
  if (address >= 0xA000 && address < 0xC000) {
    return basic_rom_[static_cast<std::size_t>(address - 0xA000)];
  }
  if (address >= 0xD000 && address < 0xD400) {
    return video_ram_[static_cast<std::size_t>(address - 0xD000)];
  }
  if (challenger_ && address >= 0xD400 && address < 0xD800) {
    return colour_ram_[static_cast<std::size_t>(address - 0xD400)];
  }
  if (address >= 0xF800) {
    return monitor_rom_[static_cast<std::size_t>(address - 0xF800)];
  }
  if (uk101_) {
    if (address >= 0xDC00 && address < 0xE000) {
      return keyboard_read();
    }
    if (address >= 0xF000 && address < 0xF100) {
      return acia_read(address & 1);
    }
  } else {
    if (address == 0xDF00) {
      return keyboard_read();
    }
    if (address >= 0xF000 && address <= 0xF001) {
      return acia_read(address & 1);
    }
  }
  return 0xFF;
}

void Osi::write_bus(std::uint16_t address, std::uint8_t value) {
  if (address < ram_bytes_) {
    ram_[address] = value;
    return;
  }
  if (address >= 0xD000 && address < 0xD400) {
    video_ram_[static_cast<std::size_t>(address - 0xD000)] = value;
    return;
  }
  if (challenger_) {
    if (address >= 0xD400 && address < 0xD800) {
      colour_ram_[static_cast<std::size_t>(address - 0xD400)] = value;
      return;
    }
    if (address >= 0xC704 && address < 0xC710) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      return; // the 1P's optional 6821 PIAs: no card fitted
    }
    if (address == 0xD800) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      ctrl_write(value);
      return;
    }
    if (address == 0xF7C0) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      osi630_sound_w(value);
      return;
    }
    if (address == 0xF7E0) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      osi630_ctrl_w(value);
      return;
    }
    if (address == 0xDF00) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      keyboard_write(value);
      return;
    }
    if (address >= 0xF000 && address <= 0xF001) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      acia_write(address & 1, value);
      return;
    }
    return;
  }
  if (uk101_) {
    if (address >= 0xDC00 && address < 0xE000) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      keyboard_write(value);
      return;
    }
    if (address >= 0xF000 && address < 0xF100) {
      if (port_hook_) {
        port_hook_(address, value);
      }
      acia_write(address & 1, value);
      return;
    }
    return;
  }
  if (address == 0xDF00) {
    if (port_hook_) {
      port_hook_(address, value);
    }
    keyboard_write(value);
    return;
  }
  if (address >= 0xF000 && address <= 0xF001) {
    if (port_hook_) {
      port_hook_(address, value);
    }
    acia_write(address & 1, value);
    return;
  }
}

std::uint8_t Bus::read(std::uint16_t address) {
  Osi& m = *machine;
  if (!m.cpu_.sync() && m.ram_hook_ && m.is_ram(address)) {
    m.ram_hook_(address, false);
  }
  return m.read_bus(address);
}

void Bus::write(std::uint16_t address, std::uint8_t value) {
  Osi& m = *machine;
  if (m.ram_hook_ && m.is_ram(address)) {
    m.ram_hook_(address, true);
  }
  m.write_bus(address, value);
}

std::uint8_t Osi::BusDomain::peek(std::uint64_t address) const {
  return machine_.peek_bus(static_cast<std::uint16_t>(address));
}

void Osi::BusDomain::poke(std::uint64_t address, std::uint8_t value) {
  machine_.write_bus(static_cast<std::uint16_t>(address), value);
}

// ---- devices ----

std::uint8_t Osi::keyboard_columns() const {
  std::uint8_t data = 0xFF;
  for (int row = 0; row < 8; ++row) {
    if ((key_latch_ & (1U << row)) == 0) {
      data = static_cast<std::uint8_t>(data & static_cast<std::uint8_t>(~rows_[static_cast<std::size_t>(row)]));
    }
  }
  return data;
}

std::uint8_t Osi::keyboard_read() {
  polled_ = true;
  return keyboard_columns();
}

void Osi::keyboard_write(std::uint8_t value) {
  key_latch_ = value;
  if (model_ != Model::Uk101 && sound_enabled_) {
    dac_bits_ = (value >> 2) & 0x0F;
    update_dac();
  }
}

std::uint8_t Osi::acia_read(int reg) {
  if (reg == 0 && accelerate_ && deck_.playing() && (acia_.peek(0) & 0x01) == 0) {
    accelerate_tape();
  }
  return acia_.read(reg);
}

void Osi::acia_write(int reg, std::uint8_t value) {
  acia_.write(reg, value);
  if (reg == 0 && (value & 0x03) == 0x03) {
    cassette_.master_reset();
  }
}

void Osi::ctrl_write(std::uint8_t value) {
  mode_64_ = (value & 0x01) != 0;
  colour_enable_ = (value & 0x02) != 0;
  dac_gate_ = (value & 0x10) != 0;
  update_dac();
}

void Osi::osi630_sound_w(std::uint8_t value) {
  if (value == 0) {
    return;
  }
  beep_clock_ = 49152 / value;
  beep_half_cycles_ = std::max(1, cpu_hz_ / (2 * beep_clock_));
  if (beep_enabled_) {
    beep_ticks_left_ = beep_half_cycles_;
    if (!beep_level_) {
      beep_level_ = true;
      synth_.add_delta(synth_time(), kBeepAmplitude, kBeepAmplitude);
    }
  }
}

void Osi::osi630_ctrl_w(std::uint8_t value) {
  const bool enable = (value & 0x02) != 0;
  if (enable == beep_enabled_) {
    return;
  }
  beep_enabled_ = enable;
  if (enable) {
    beep_ticks_left_ = beep_half_cycles_;
    if (!beep_level_) {
      beep_level_ = true;
      synth_.add_delta(synth_time(), kBeepAmplitude, kBeepAmplitude);
    }
  } else if (beep_level_) {
    beep_level_ = false;
    synth_.add_delta(synth_time(), -kBeepAmplitude, -kBeepAmplitude);
  }
}

// ---- media ----

void Osi::load_tape() {
  deck_.eject();
  if (const auto* entry = tapes_.current_entry()) {
    deck_.load(entry->value.blocks);
  }
  sync_cassette_transport();
}

std::span<const MediaSlot> Osi::slots() const { return media_slots_; }

std::size_t Osi::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot != kTapeSlot) {
    throw std::runtime_error("Invalid OSI media slot");
  }
  std::vector<devices::TapeBlock> blocks;
  try {
    if (devices::is_wav(image)) {
      blocks = devices::read_wav(image);
    } else if (devices::is_csw(image)) {
      blocks = devices::read_csw(image);
    } else {
      blocks = read_lod(image, name);
    }
  } catch (const devices::TapeFormatError& e) {
    throw std::runtime_error(e.what());
  }
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  const auto index = tapes_.add(std::move(name), hash, TapeEntry{std::move(blocks)});
  if (!tapes_.current()) {
    select(slot, index);
  }
  return index;
}

void Osi::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot != kTapeSlot) {
    return;
  }
  if (tapes_.current() != index) {
    tapes_.set_current(index);
    load_tape();
  }
}

void Osi::remove(std::size_t slot, std::size_t index) {
  if (slot != kTapeSlot) {
    return;
  }
  if (tapes_.current() == index) {
    select(slot, std::nullopt);
  }
  tapes_.remove(index);
}

std::vector<std::string> Osi::queue(std::size_t slot) const {
  return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
}

std::optional<std::size_t> Osi::current(std::size_t slot) const {
  return slot == kTapeSlot ? tapes_.current() : std::nullopt;
}

std::optional<MediaBay::Written> Osi::written(std::size_t slot, std::size_t index) const {
  if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
    return std::nullopt;
  }
  if (save_format_ == "lod") {
    return Written{write_lod(deck_.blocks()), "lod"};
  }
  return Written{write_wav(deck_.blocks()), "wav"};
}

bool Osi::seek(std::size_t slot, std::size_t position_index) {
  if (slot != kTapeSlot || position_index >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position_index));
  sync_cassette_transport();
  return true;
}

std::optional<std::size_t> Osi::position(std::size_t slot) const {
  if (slot != kTapeSlot || !deck_.loaded() || deck_.current_block() < 0) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(deck_.current_block());
}

std::optional<TapeDeckStatus::BlankTape> Osi::blank_tape() const {
  if (save_format_ == "lod") {
    return BlankTape{std::vector<std::uint8_t>{}, "lod"};
  }
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::StandardSpeedData;
  block.set_block_id(static_cast<int>(devices::TapeBlockType::StandardSpeedData));
  block.add_info(devices::TapeInfo::Title, "Blank tape");
  block.add_period(350'000, false);
  return BlankTape{write_wav({block}), "wav"};
}

std::vector<std::string> Osi::blocks() const {
  std::vector<std::string> out;
  for (int i = 0; i < static_cast<int>(deck_.blocks().size()); ++i) {
    out.push_back(deck_.block_info(i));
  }
  return out;
}

std::vector<TapeDeckStatus::Block> Osi::block_details() const {
  std::vector<Block> details;
  const auto& tape = deck_.blocks();
  for (std::size_t index = 0; index < tape.size(); ++index) {
    const auto& block = tape[index];
    Block detail;
    detail.type = devices::tape_block_type_name(block.type);
    detail.title = block.info.empty() ? detail.type : block.info.front().second;
    for (const auto& [kind, value] : block.info) {
      detail.fields.emplace_back(devices::tape_info_name(kind), value);
    }
    detail.start_seconds = static_cast<double>(deck_.block_start_tstates(static_cast<int>(index))) / 3'500'000.0;
    std::int64_t length = 0;
    for (const int period : block.periods) {
      length += period;
    }
    detail.length_seconds = static_cast<double>(length) / 3'500'000.0;
    details.push_back(std::move(detail));
  }
  return details;
}

// ---- debug services ----

std::vector<RegisterValue> Osi::registers() const {
  return {{"A", cpu_.A, 8}, {"X", cpu_.X, 8}, {"Y", cpu_.Y, 8},
          {"S", cpu_.S, 8}, {"P", cpu_.P, 8}, {"PC", cpu_.PC, 16}};
}

bool Osi::set_register(std::string_view name, std::uint64_t value) {
  const auto byte = static_cast<std::uint8_t>(value);
  if (name == "A") {
    cpu_.A = byte;
  } else if (name == "X") {
    cpu_.X = byte;
  } else if (name == "Y") {
    cpu_.Y = byte;
  } else if (name == "S") {
    cpu_.S = byte;
  } else if (name == "P") {
    cpu_.P = byte;
  } else if (name == "PC") {
    const auto address = static_cast<std::uint16_t>(value);
    cpu_.jump(address, peek_bus(address));
  } else {
    return false;
  }
  return true;
}

Disassembly Osi::disassemble(std::uint64_t address) const {
  const auto decoded = devices::disassemble_m6502(
      static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return const_cast<Osi*>(this)->peek_bus(a); },
      devices::M6502Variant::Nmos6502);
  return {decoded.text, decoded.length};
}

// ---- savestates ----

void Osi::sync_state(StateArchive& ar) {
  ar.section("OSI", 1, [&] {
    ar.section("counters", 1, [&] {
      ar.sync("frame", counters_.frame);
      ar.sync("lag_count", counters_.lag_count);
      ar.sync("is_lag", counters_.is_lag);
    });
    ar.section("machine", 1, [&] {
      ar.sync("cpu_cycles", cpu_cycles_);
      ar.sync("next_w_tick", next_w_tick_);
      ar.sync("next_r_tick", next_r_tick_);
      ar.sync("key_latch", key_latch_);
      ar.sync("shift_lock", shift_lock_);
      ar.sync("shift_lock_held", shift_lock_held_);
      ar.sync("power_held", power_held_);
      ar.sync("reset_held", reset_held_);
      ar.sync("mode_64", mode_64_);
      ar.sync("colour_enable", colour_enable_);
      ar.sync("sound_enabled", sound_enabled_);
      ar.sync("sound_held", sound_held_);
      ar.sync("dac_bits", dac_bits_);
      ar.sync("dac_level", dac_level_);
      ar.sync("dac_gate", dac_gate_);
      ar.sync("beep_enabled", beep_enabled_);
      ar.sync("beep_clock", beep_clock_);
      ar.sync("beep_half_cycles", beep_half_cycles_);
      ar.sync("beep_ticks_left", beep_ticks_left_);
      ar.sync("beep_level", beep_level_);
      ar.sync_array("key_down", std::span(key_down_));
      ar.sync_array("tape_held", std::span(tape_held_));
      ar.sync_array("video_ram", std::span(video_ram_));
      ar.sync_array("colour_ram", std::span(colour_ram_));
      ar.sync_array("ram", std::span(ram_));
      const auto check_rom = [&](std::string_view name, std::span<const std::uint8_t> rom) {
        const std::uint64_t hash = fnv1a64(std::as_bytes(rom));
        std::uint64_t saved = hash;
        ar.sync(name, saved);
        if (ar.is_reading() && saved != hash) {
          throw StateError("this state uses a different " + std::string(name));
        }
      };
      check_rom("basic_rom", basic_rom_);
      check_rom("monitor_rom", monitor_rom_);
      check_rom("character_rom", font_);
    });
    ar.section("acia", 1, [&] { acia_.sync_state(ar); });
    ar.section("cassette", 1, [&] { cassette_.sync_state(ar); });
    ar.section("tape", 1, [&] {
      const auto previous = tapes_.current();
      tapes_.sync_state(ar, "osi/tape");
      if (ar.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(ar);
    });
    cpu_.sync_state(ar);
    synth_.sync_state(ar);
    video_.sync_state(ar);
  });
  if (ar.is_reading()) {
    audio_ = {};
  }
}

// ---- factory ----

class OsiFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo info{"osi",
                               "",
                               "Superboard II",
                               "Ohio Scientific Superboard II",
                               "Vitrine contributors",
                               "Ohio Scientific Superboard II and Challenger 1P, and the Compukit UK101: 6502 "
                               "machines with the SYNMON/MONUK monitors, Microsoft BASIC, a character display, "
                               "a polled keyboard and 300-baud Kansas City cassette.",
                               "Ohio Scientific", 1978};
    return info;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "discrete logic", "", "8K", "cassette"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> requirements = [] {
      std::vector<FirmwareRequirement> entries;
      for (const Rom* rom : kRoms) {
        entries.push_back({firmware_id(*rom), rom->file, rom->required, {{rom->sha1, rom->size, rom->file}}});
      }
      return entries;
    }();
    return requirements;
  }
  std::map<std::string, std::string> default_bindings() const override { return osi::default_bindings(); }
  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model_of(model) == Model::Challenger) {
      return {{"ram", std::string("8")}};
    }
    return {{"ram", std::string("4")}};
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Osi>(params); }
};

} // namespace

const emu::CoreFactory& osi_factory() {
  static const OsiFactory factory;
  return factory;
}

} // namespace vitrine::cores
