// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PMD 85 (Piešťanský mikropočítač displejový), designed by Roman Kišš at Tesla Piešťany, with which Czechoslovak
// schools taught computing from 1985: an 8080 (MHB8080A) at 2.048 MHz, a picture of 288x256 dots and BASIC in a
// module. The PMD 85-2 (1986) has a new monitor, the 85-2A (1987) 64K of RAM and the 85-3 (1988) 8K of ROM. The
// Didaktik Alfa of Skalica is an 85-1 with BASIC inside, the Alfa 2 an 85-2, and the MAŤO a small relation without the
// interface board.
//
//   &0000  RAM; the ROM after a reset
//   &8000  the ROM, with the monitor
//   &C000  the picture, 64 bytes a line of which 48 are shown; programs use the other 16
//
// The memory works for the picture and the CPU by turns, a clock each: the CPU reads in one half of a pair and writes
// in the other, and waits a clock when it comes at the wrong time.
//
// The wiring is documented by MAME's driver (src/mame/tesla/pmd85.cpp and pmd85_m.cpp, BSD-3-Clause, Krzysztof
// Strzecha) and GPMD85Emulator (MIT, Copyright (c) Roman Bórik and Martin Bórik). See docs/pmd85.md.

#include "cores/pmd85/pmd85.h"

#include "cores/pmd85/keyboard.h"
#include "cores/pmd85/memory.h"
#include "cores/pmd85/tape_modem.h"
#include "cores/pmd85/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_cycles.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using pmd85::KeyboardLayout;
using pmd85::MemoryMap;
using pmd85::TapeModem;
using pmd85::Video;

constexpr int kClockHz = 2'048'000;
constexpr int kFrameClocks = Video::kFrameClocks;
constexpr int kVirtualWidth = 384; // 48 us of dots at 6.144 MHz, in the square pixels of a 7.375 MHz PAL line

// The states of the CPU's machine cycles.
constexpr int kFetchStates = 4;
constexpr int kLongFetchStates = 5;
constexpr int kAccessStates = 3;

constexpr int kToneClocks = 256; // half a period of the 4 kHz tone
constexpr int kLowToneClocks = 4 * kToneClocks;

// Port C of the motherboard's 8255.
constexpr std::uint8_t kLowTone = 0x01;
constexpr std::uint8_t kHighTone = 0x02;
constexpr std::uint8_t kSpeaker = 0x04;
// and the MAŤO's
constexpr std::uint8_t kMatoTapeOut = 0x01;
constexpr std::uint8_t kMatoSpeaker = 0x02;
constexpr std::uint8_t kMatoTapeIn = 0x80;

// The ports. Those above &7F are decoded by few lines.
constexpr std::uint8_t kBoardMask = 0x8C;
constexpr std::uint8_t kBoardPpi = 0x84;
constexpr std::uint8_t kModulePpi = 0x88;
constexpr std::uint8_t kInterfaceMask = 0xFC;
constexpr std::uint8_t kGeneralPpi = 0x4C;
constexpr std::uint8_t kTimer = 0x5C;
constexpr std::uint8_t kBankRegister = 0x6D;

constexpr int kSecondsCounter = 2; // of the 8253

constexpr std::size_t kModuleSpace = 0x8000;

// The loaders' delays between a bit's edges are under a millisecond.
constexpr std::int64_t kLoaderWindow = kClockHz / 50;
constexpr int kDelayLoopStates = 18; // DCR r; JNZ with the waits of their four reads
constexpr std::uint8_t kDecrementMask = 0xC7;
constexpr std::uint8_t kDecrement = 0x05;

enum class Tape : std::uint8_t { kOwnClock, kTimerClock, kMato };

struct Rom {
  const char* firmware;
  std::size_t size;
};

struct Model {
  const char* id; // the setting's value
  const char* label;
  MemoryMap map;
  KeyboardLayout keyboard;
  Tape tape;
  std::uint8_t serial_ports;
  Rom monitor;
  Rom basic;
  bool basic_in_module;         // else it follows the monitor
  std::size_t extension_module; // where a small module goes, behind BASIC
};

constexpr std::array<Model, 7> kModels = {{
    {"pmd85-1", "Tesla PMD 85-1", MemoryMap::k48K, KeyboardLayout::kPmd85, Tape::kOwnClock, 0x1C,
     {"pmd85.pmd85-1", 0x1000}, {"pmd85.basic1", 0x2400}, true, 0x2400},
    {"pmd85-2", "Tesla PMD 85-2", MemoryMap::k48K, KeyboardLayout::kPmd85, Tape::kTimerClock, 0x1C,
     {"pmd85.pmd85-2", 0x1000}, {"pmd85.basic2", 0x2400}, true, 0x2400},
    {"pmd85-2a", "Tesla PMD 85-2A", MemoryMap::k2A, KeyboardLayout::kPmd85, Tape::kTimerClock, 0x1C,
     {"pmd85.pmd85-2a", 0x1000}, {"pmd85.basic2a", 0x2400}, true, 0x2400},
    {"pmd85-3", "Tesla PMD 85-3", MemoryMap::k3, KeyboardLayout::kPmd853, Tape::kTimerClock, 0x1C,
     {"pmd85.pmd85-3", 0x2000}, {"pmd85.basic3", 0x2800}, true, 0x2800},
    {"didaktik-alfa", "Didaktik Alfa", MemoryMap::k48K, KeyboardLayout::kAlfa, Tape::kOwnClock, 0xF0,
     {"pmd85.alfa", 0x1000}, {"pmd85.alfa_basic", 0x2400}, false, 0},
    {"didaktik-alfa-2", "Didaktik Alfa 2", MemoryMap::k48K, KeyboardLayout::kAlfa, Tape::kTimerClock, 0xF0,
     {"pmd85.alfa2", 0x4000}, {}, false, 0},
    {"mato", "MAŤO", MemoryMap::kMato, KeyboardLayout::kMato, Tape::kMato, 0, {nullptr, 0x4000}, {}, false, 0},
}};
constexpr const char* kDefaultModel = "pmd85-2a";

const Model& model_of(std::string_view id) {
  const auto found = std::ranges::find_if(kModels, [&](const Model& model) { return model.id == id; });
  if (found == kModels.end()) {
    throw std::runtime_error("No such PMD 85 model: " + std::string(id));
  }
  return *found;
}

struct MatoRom {
  const char* id;
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<MatoRom, 7> kMatoRoms = {{
    {"basic", "Monitor and BASIC", "pmd85.mato", "4ff2cd4b07a1a700c55f92e5b381c04f758fb461"},
    {"basic-ru", "Monitor and BASIC, Russian", "pmd85.mato_ru", "0d9ea9a9380e2af011a2f0b64c534dd0eb0a1fac"},
    {"basic-lan", "Monitor and BASIC with a network", "pmd85.mato_lan", "2a3dacf8e3e7637109c9d267f589a00881e9a5f4"},
    {"games", "Games", "pmd85.mato_games", "38ce0b6a26d48a09fdf96863c3eaf3705aca2590"},
    {"games2-en", "Games, second set, English", "pmd85.mato_games2_en", "6cc73a6b58921b33691d2751dee28428456eb222"},
    {"games2-sk", "Games, second set, Slovak", "pmd85.mato_games2_sk", "9e7289d971a957bf161c317e5fa76db3289ee23c"},
    {"games3", "Games, third set", "pmd85.mato_games3", "b3e45c56d2800c69a0bb02febda6fa715f1afbc3"},
}};

const MatoRom& mato_rom(std::string_view id) {
  const auto found = std::ranges::find_if(kMatoRoms, [&](const MatoRom& rom) { return rom.id == id; });
  return found != kMatoRoms.end() ? *found : kMatoRoms.front();
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Rom& rom) {
  auto data = params.firmware ? params.firmware(rom.firmware) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The PMD 85 needs its firmware (") + rom.firmware +
                             "): see the firmware manager.");
  }
  return {data->begin(), data->end()};
}

// What is on the motherboard: the monitor, and BASIC behind it on the machines that have it inside.
std::vector<std::uint8_t> board_rom(const CoreCreateParams& params, const Model& model) {
  Rom monitor = model.monitor;
  if (monitor.firmware == nullptr) {
    monitor.firmware = mato_rom(params.sync_settings.get_string("mato_rom")).firmware;
  }
  auto rom = load_rom(params, monitor);
  if (model.basic.firmware != nullptr && !model.basic_in_module) {
    const auto basic = load_rom(params, model.basic);
    rom.insert(rom.end(), basic.begin(), basic.end());
  }
  return rom;
}

class Pmd85;

struct Link {
  Pmd85* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Pmd85 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Pmd85(const CoreCreateParams& params)
      : MachineBase("PMD 85", kClockHz, kFrameClocks), model_(model_of(params.sync_settings.get_string("model"))),
        memory_(model_.map, board_rom(params, model_), params.sync_settings.get_bool("ram_256k")),
        video_(model_.map == MemoryMap::k3), link_{this}, cpu_(link_), board_ppi_(board_lines_),
        module_ppi_(module_lines_), general_ppi_(general_lines_), keyboard_(controller_, model_.keyboard),
        cassette_({"ptp", "pmd", "02b"},
                  [this](std::span<const std::uint8_t> image, std::string_view) {
                    return devices::pmd85_tape(image, mato() ? devices::Pmd85TapeKind::kMato
                                                             : devices::Pmd85TapeKind::kPmd85);
                  },
                  clock_, kClockHz),
        modem_(model_.tape == Tape::kOwnClock ? TapeModem::Clock::kOwn : TapeModem::Clock::kTimer, cassette_, timer_),
        module_slot_({"module", "ROM module (in BASIC's place)", {"rmm", "rom", "bin"}, false},
                     [](std::span<const std::uint8_t> image, const std::string&) { check_module(image, 0); },
                     [this](std::span<const std::uint8_t> image, const std::string&, bool) {
                       own_module_.assign(image.begin(), image.end());
                       fill_module();
                     }),
        extension_slot_({"extension", "Small ROM module (behind BASIC)", {"rmm", "rom", "bin"}, false},
                        [this](std::span<const std::uint8_t> image, const std::string&) {
                          check_module(image, model_.extension_module);
                        },
                        [this](std::span<const std::uint8_t> image, const std::string&, bool) {
                          extension_module_.assign(image.begin(), image.end());
                          fill_module();
                        }),
        debug_(cpu_, [this](std::uint16_t address) { return memory_.read(address); }),
        bus_([this](std::uint16_t address) { return memory_.read(address); },
             [this](std::uint16_t address, std::uint8_t value) { memory_.write(address, value); }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    if (model_.basic_in_module && sync.get_bool("basic_module")) {
      basic_module_ = load_rom(params, model_.basic);
    }
    fill_module();
    if (!mato() && sync.get_bool("joystick")) {
      add_sticks();
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (model_.basic_in_module) {
      bay_.attach(module_slot_);
      bay_.attach(extension_slot_);
    }

    ram_domain_.rebind(memory_.ram());
    rom_domain_.rebind(memory_.rom());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    if (model_.basic_in_module) {
      add_domain(module_domain_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    modem_.catch_up(clock_); // before the deck's buttons
    keyboard_.sample(input);
    cassette_.sample(input);
    for (Stick& stick : sticks_) {
      stick.down = 0;
      for (std::size_t index = 0; sticks_fitted_ && index < stick.buttons.size(); ++index) {
        stick.down |= input.pressed(stick.buttons[index]) ? 1 << index : 0;
      }
    }
    const bool key = keyboard_.reset();
    if (key && !reset_key_) {
      reset_line();
    }
    reset_key_ = key;

    video_.begin_frame();
    while (frame_cycle_ < kFrameClocks) {
      advance_clock(reset_held_ || reset_key_ ? kFetchStates : step_cpu());
    }
    video_.draw_until(kFrameClocks, memory_.picture());
    video_.end_frame();
    run_tones(kFrameClocks);
    tone_clock_ -= kFrameClocks;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(), Video::kWidth, Video::kHeight, Video::kWidth, kVirtualWidth, Video::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    const std::string& display = settings.get_string("display");
    video_.set_display(display == "rgb"        ? pmd85::Display::kRgb
                       : display == "colorace" ? pmd85::Display::kColorAce
                                               : pmd85::Display::kTelevision);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pmd85", 1, [&] {
      cpu_.sync_state(archive);
      memory_.sync_state(archive);
      video_.sync_state(archive);
      board_ppi_.sync_state(archive);
      module_ppi_.sync_state(archive);
      general_ppi_.sync_state(archive);
      timer_.sync_state(archive);
      beeper_.sync_state(archive);
      cassette_.sync_state(archive);
      modem_.sync_state(archive);
      tape_skip_.sync_state(archive);
      if (model_.basic_in_module) {
        module_slot_.sync_state(archive);
        extension_slot_.sync_state(archive);
      }
      archive.sync("reset_key", reset_key_);
      archive.sync("speaker_pins", speaker_pins_);
      archive.sync("tone_clock", tone_clock_);
      archive.sync("seconds", seconds_);
    });
  }

private:
  static constexpr int kCounters = 3;

  struct Stick {
    std::array<std::size_t, 5> buttons{}; // down, up, right, left, fire: the interface's bits
    int down = 0;
  };

  // The three PPIs' wiring.
  struct BoardLines {
    Pmd85& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine.keys(); }
    [[nodiscard]] int ppi_port_c_pins() { return machine.board_pins(); }
  };
  struct ModuleLines {
    Pmd85& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine.module_data(); }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  struct GeneralLines {
    Pmd85& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine.stick(0); }
    [[nodiscard]] int ppi_port_b_input() { return machine.stick(1); }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  // Port C's pins: those that aren't outputs are pulled up.
  template <class Lines>
  static std::uint8_t pins_c(const devices::Ppi8255<Lines>& ppi) {
    const int inputs = (ppi.dir_cl_input() ? 0x0F : 0) | (ppi.dir_cu_input() ? 0xF0 : 0);
    return static_cast<std::uint8_t>(ppi.port_c_latch() | inputs);
  }

  [[nodiscard]] bool mato() const { return model_.tape == Tape::kMato; }

  // ---- power and reset ----
  void power_on() override {
    memory_.power_on();
    video_.power_on();
    timer_.reset();
    for (int counter = 0; counter < kCounters; ++counter) {
      timer_.gate(counter, true);
    }
    reset_line();
  }
  void reset_line() override {
    cpu_.reset();
    memory_.reset();
    modem_.reset();
    board_ppi_.reset();
    module_ppi_.reset();
    general_ppi_.reset();
  }

  // ---- the CPU ----
  // One instruction, with the waits of its machine cycles.
  int step_cpu() {
    state_ = 0;
    bus_states_ = 0;
    const int states = static_cast<int>(cpu_.step());
    return state_ + (states - bus_states_); // the cycles that touch no bus (DAD's, HLT's) don't wait
  }
  // A cycle that reads starts on an even clock and one that writes on an odd one.
  void begin_cycle(bool write) {
    const bool odd = ((clock_ + state_) & 1) != 0;
    if (odd != write) {
      ++state_;
    }
  }
  void end_cycle(int states) {
    state_ += states;
    bus_states_ += states;
  }
  [[nodiscard]] std::int64_t now() const { return clock_ + state_; }
  [[nodiscard]] int frame_now() const { return frame_cycle_ + state_; }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (memory_.in_picture(address)) {
      video_.draw_until(frame_now(), memory_.picture());
    }
    memory_.write(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    const int reg = port & 3;
    if ((port & kBoardMask) == kBoardPpi) {
      return static_cast<std::uint8_t>(board_ppi_.read(reg));
    }
    if (mato()) {
      return 0xFF;
    }
    const std::uint8_t device = port & kInterfaceMask;
    if (device == model_.serial_ports) {
      return read_serial((port & 1) != 0);
    }
    if ((port & kBoardMask) == kModulePpi) {
      return static_cast<std::uint8_t>(module_ppi_.read(reg));
    }
    if (device == kGeneralPpi) {
      return static_cast<std::uint8_t>(general_ppi_.read(reg));
    }
    if (device == kTimer) {
      run_timer();
      return timer_.read(reg);
    }
    return port == kBankRegister && memory_.expanded() ? memory_.bank() : std::uint8_t{0xFF};
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const int reg = port & 3;
    if ((port & kBoardMask) == kBoardPpi) {
      board_ppi_.write(reg, value);
      board_ports_changed();
      return;
    }
    if (mato()) {
      return;
    }
    const std::uint8_t device = port & kInterfaceMask;
    if (device == model_.serial_ports) {
      modem_.catch_up(now());
      modem_.write((port & 1) != 0, value);
    } else if ((port & kBoardMask) == kModulePpi) {
      module_ppi_.write(reg, value);
    } else if (device == kGeneralPpi) {
      general_ppi_.write(reg, value);
    } else if (device == kTimer) {
      run_timer();
      timer_.write(reg, value);
    } else if (port == kBankRegister && memory_.expanded()) {
      video_.draw_until(frame_now(), memory_.picture());
      memory_.write_bank(value);
    }
  }

  // The motherboard's port C, after any write to its 8255.
  void board_ports_changed() {
    const std::uint8_t pins = pins_c(board_ppi_);
    if (mato()) {
      memory_.set_lines(pins);
      cassette_.output((pins & kMatoTapeOut) != 0);
      beeper_.set_level(synth_, sound_now(), (pins & kMatoSpeaker) != 0);
      return;
    }
    run_tones(frame_now());
    memory_.set_lines(pins);
    speaker_pins_ = pins;
    beeper_.set_level(synth_, sound_now(), speaker_level(tone_clock_));
  }

  // ---- the speaker: a level, and two tones from the video counters ----
  [[nodiscard]] std::uint32_t sound_now() const {
    return static_cast<std::uint32_t>(std::clamp(frame_now(), 0, kFrameClocks - 1));
  }
  // `clock` is of the frame, which has a whole number of both tones' periods.
  [[nodiscard]] bool speaker_level(int clock) const {
    return (speaker_pins_ & kSpeaker) != 0 || ((speaker_pins_ & kHighTone) != 0 && (clock / kToneClocks) % 2 != 0) ||
           ((speaker_pins_ & kLowTone) != 0 && (clock / kLowToneClocks) % 2 != 0);
  }
  void run_tones(int clock) {
    const bool sounding = (speaker_pins_ & kSpeaker) == 0 && (speaker_pins_ & (kHighTone | kLowTone)) != 0;
    for (int edge = (tone_clock_ / kToneClocks + 1) * kToneClocks; sounding && edge <= clock; edge += kToneClocks) {
      beeper_.set_level(synth_, static_cast<std::uint32_t>(std::min(edge, kFrameClocks - 1)), speaker_level(edge));
    }
    tone_clock_ = std::max(tone_clock_, clock);
  }

  // ---- the keyboard and the MAŤO's tape ----
  [[nodiscard]] int keys() {
    polled_ = true;
    const auto driven = static_cast<std::uint8_t>(board_ppi_.port_a_bus());
    return mato() ? keyboard_.mato_columns(driven) : keyboard_.column(driven);
  }
  [[nodiscard]] int board_pins() {
    if (!mato()) {
      return 0xFF;
    }
    polled_ = true;
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), now());
    }
    const bool tape = cassette_.playing() && cassette_.deck().ear_bit(now());
    return 0x0F | keyboard_.mato_modifiers() | (tape ? kMatoTapeIn : 0);
  }

  // ---- the serial chip ----
  [[nodiscard]] std::uint8_t read_serial(bool control) {
    modem_.catch_up(now());
    if (control && accelerate_ && cassette_.playing() && !modem_.receive_ready()) {
      const std::int64_t before = cassette_.deck().cycles_to_next_edge(now());
      tape_skip_.at_read(cpu_, cassette_.deck(), now());
      modem_.tape_skipped(before - cassette_.deck().cycles_to_next_edge(now()));
    }
    return modem_.read(control);
  }
  void skip_delay(std::uint16_t pc) {
    if (!accelerate_ || !cassette_.playing() || (memory_.read(pc) & kDecrementMask) != kDecrement) {
      return;
    }
    modem_.catch_up(clock_);
    const std::int64_t before = cassette_.deck().cycles_to_next_edge(clock_);
    tape_skip_.at_instruction(cpu_, cassette_.deck(), clock_, pc,
                              [this](std::uint16_t address) { return memory_.read(address); });
    modem_.tape_skipped(before - cassette_.deck().cycles_to_next_edge(clock_));
  }

  // ---- the timer: its second counter has the CPU's clock, its third counts seconds, its first waits for a board ----
  void run_timer() {
    modem_.catch_up(now());
    while ((seconds_ + 1) * kClockHz <= now()) {
      timer_.clock(kSecondsCounter);
      ++seconds_;
    }
  }

  // ---- the 4004/482 joystick interface ----
  void add_sticks() {
    sticks_fitted_ = true;
    constexpr std::array<const char*, 5> kNames = {"Down", "Up", "Right", "Left", "Fire"};
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      const std::string prefix = player == 0 ? "P1 " : "P2 ";
      const std::string group = player == 0 ? "Joystick 1" : "Joystick 2";
      for (std::size_t index = 0; index < kNames.size(); ++index) {
        sticks_[player].buttons[index] = controller_.add_button(prefix + kNames[index], group);
      }
    }
  }
  // Each stick's common contact is one of port C's lines.
  [[nodiscard]] int stick(std::size_t player) {
    const int common = player == 0 ? 0x10 : 0x01;
    if (!sticks_fitted_ || (pins_c(general_ppi_) & common) == 0) {
      return 0xFF;
    }
    polled_ = true;
    return ~sticks_[player].down & 0xFF;
  }

  // ---- the ROM modules, read a byte at a time through an 8255 ----
  [[nodiscard]] int module_data() const {
    const std::size_t address = static_cast<std::size_t>(module_ppi_.port_b_latch()) |
                                (static_cast<std::size_t>(pins_c(module_ppi_)) << 8);
    return address < module_.size() ? module_[address] : 0xFF;
  }
  static void check_module(std::span<const std::uint8_t> image, std::size_t address) {
    if (image.empty() || image.size() > kModuleSpace - address) {
      throw std::runtime_error("Not a PMD 85 ROM module: it doesn't fit the module's 32K");
    }
  }
  void fill_module() {
    module_.fill(0xFF);
    std::ranges::copy(own_module_.empty() ? basic_module_ : own_module_, module_.begin());
    std::ranges::copy(extension_module_, module_.begin() + static_cast<std::ptrdiff_t>(model_.extension_module));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {model_.keyboard == KeyboardLayout::kAlfa ? "didaktik-alfa" : "pmd85"};
  }

  const Model& model_;
  pmd85::Memory memory_;
  Video video_;

  Link link_;
  Cpu cpu_;
  BoardLines board_lines_{*this};
  ModuleLines module_lines_{*this};
  GeneralLines general_lines_{*this};
  devices::Ppi8255<BoardLines> board_ppi_;
  devices::Ppi8255<ModuleLines> module_ppi_;
  devices::Ppi8255<GeneralLines> general_ppi_;
  devices::I8253 timer_;
  devices::OneBitBeeper beeper_{"beeper"};

  pmd85::Keyboard keyboard_;
  Cassette cassette_;
  TapeModem modem_;
  ImageSlot module_slot_;
  ImageSlot extension_slot_;
  SlotBay bay_;

  std::array<std::uint8_t, kModuleSpace> module_{};
  std::vector<std::uint8_t> basic_module_;
  std::vector<std::uint8_t> own_module_; // the slots' images
  std::vector<std::uint8_t> extension_module_;

  bool accelerate_ = true;
  bool sticks_fitted_ = false;
  std::array<Stick, 2> sticks_{};

  bool reset_key_ = false;
  std::uint8_t speaker_pins_ = 0xFF; // port C as the speaker has it
  int tone_clock_ = 0;               // clocks of the frame whose tones have been played
  std::int64_t seconds_ = 0;         // that the timer has counted
  int state_ = 0;                    // clocks into the instruction, to the machine cycle that the CPU is in
  int bus_states_ = 0;               // those of them that aren't waits

  I8080TapeSkip tape_skip_{kLoaderWindow, 1, kDelayLoopStates};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain module_domain_{"ROM module", std::span(module_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) {
  machine_->begin_cycle(false);
  const std::uint8_t opcode = machine_->memory_.read(address);
  machine_->end_cycle(kI8080LongFetch[opcode] ? kLongFetchStates : kFetchStates);
  return opcode;
}
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  machine_->begin_cycle(false);
  const std::uint8_t value = machine_->memory_.read(address);
  machine_->end_cycle(kAccessStates);
  return value;
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->begin_cycle(true);
  machine_->write_memory(address, value);
  machine_->end_cycle(kAccessStates);
}
std::uint8_t Link::input(std::uint8_t port) {
  machine_->begin_cycle(false);
  const std::uint8_t value = machine_->read_port(port);
  machine_->end_cycle(kAccessStates);
  return value;
}
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->begin_cycle(true);
  machine_->write_port(port, value);
  machine_->end_cycle(kAccessStates);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  machine_->skip_delay(pc);
  machine_->debug_.instruction(pc, interrupt);
}

class Pmd85Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pmd85",
                                "",
                                "PMD 85",
                                "Tesla PMD 85",
                                "Vitrine contributors",
                                "The PMD 85, the computer of Czechoslovak schools: an 8080 with a 288x256 picture and "
                                "BASIC in a module, and its relations, Didaktik's Alfa and the MAŤO.",
                                "Tesla",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Tesla MHB8080A (an Intel 8080), 2.048 MHz", "discrete logic, 288x256 with 4 attributes", "beeper", "48K",
         "cassette, ROM modules"},
        {"pmd85-2a|pmd85-3", "", "", "", "64K, optional 256K", ""},
        {"didaktik-alfa|didaktik-alfa-2|mato", "", "", "", "", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.id, model.label});
      }
      schema.add_enum("model", "Model",
                      "The PMD 85-2 of 1986 has a new monitor and reads tapes another way, the 85-2A 64K of RAM, the "
                      "85-3 a larger monitor. The Alfas have BASIC inside. Many programs are for certain models.",
                      kDefaultModel, std::move(models));
      schema.add_bool("basic_module", "BASIC-G module",
                      "BASIC in the PMD 85's module socket, as it was sold. Another module takes its place.", true);
      schema.add_bool("ram_256k", "256K RAM", "The RAM expansion for the PMD 85-2A and 85-3.", false);
      std::vector<SettingOption> roms;
      for (const MatoRom& rom : kMatoRoms) {
        roms.push_back({rom.id, rom.label});
      }
      schema.add_enum("mato_rom", "MAŤO ROM", "Which of the MAŤO's ROMs it has.", kMatoRoms.front().id,
                      std::move(roms));
      schema.add_bool("joystick", "Joystick interface",
                      "The 4004/482 interface for two sticks, on the general-purpose socket. The MAŤO has no socket for "
                      "it.",
                      true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Speaker volume", "The built-in speaker.", 50, 0, 100);
      schema.add_enum("display", "Display",
                      "What shows the picture. Each six dots have two bits more: on a television they dim the dots and "
                      "make them blink, on the RGB socket they are colours.",
                      "tv",
                      {{"tv", "Television: dim and blinking dots"},
                       {"rgb", "RGB: four colours"},
                       {"colorace", "ColorACE adapter: eight colours"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      struct File {
        const char* id;
        const char* label;
        std::uint64_t size;
        const char* sha1;
      };
      constexpr std::array<File, 12> kFiles = {{
          {"pmd85.pmd85-2a", "PMD 85-2A monitor", 0x1000, "7363341596367d08b9a98767c6585ce18dfd03af"},
          {"pmd85.basic2a", "PMD 85-2A BASIC-G module", 0x2400, "edcaf2420cac9771596ead5c86c41116b228eca3"},
          {"pmd85.pmd85-1", "PMD 85-1 monitor", 0x1000, "afa3ec0d03228adc5287a4cba905ce7ad0497dff"},
          {"pmd85.basic1", "PMD 85-1 BASIC-G module", 0x2400, "3bd0f92f37a3f2ee539916dc75508bda37433a72"},
          {"pmd85.pmd85-2", "PMD 85-2 monitor", 0x1000, "6facdf37bb012714244b012a0c4bd715a956e42b"},
          {"pmd85.basic2", "PMD 85-2 BASIC-G module", 0x2400, "3bfc0e9a5cd5187da573b5d539d7246358125a88"},
          {"pmd85.pmd85-3", "PMD 85-3 monitor", 0x2000, "5f131e27ae3ec8907adbe5cd228c67d131066084"},
          {"pmd85.basic3", "PMD 85-3 BASIC-G module", 0x2800, "d086040abf4c0a7e5da8cf4db7d1668a1d9309a4"},
          {"pmd85.alfa", "Didaktik Alfa monitor", 0x1000, "db93b5de1e16b5ae71be08feb083a2ac15759495"},
          {"pmd85.alfa_basic", "Didaktik Alfa BASIC", 0x2400, "74314d989846f64e715f64deb84cb177fa62f4a9"},
          {"pmd85.alfa2", "Didaktik Alfa 2 ROM", 0x4000, "fe4b5d22da4a33adcd110b3b78eeb89573933df0"},
          // GPMD85Emulator's dump of the PMD 85-2A's, which differs in seven bytes
          {"pmd85.pmd85-2a", "PMD 85-2A monitor, another dump", 0x1000, "d0fd481ae4a9475c50408bb8a190c423984f56b0"},
      }};
      constexpr std::size_t kNeeded = 2; // for the default model
      std::vector<FirmwareRequirement> list;
      for (std::size_t index = 0; index + 1 < kFiles.size(); ++index) {
        const File& file = kFiles[index];
        list.push_back({file.id, file.label, index < kNeeded, {{file.sha1, file.size, file.label}}});
      }
      list.front().known_dumps.push_back({kFiles.back().sha1, kFiles.back().size, kFiles.back().label,
                                          KnownDump::Status::Acceptable});
      for (const MatoRom& rom : kMatoRoms) {
        const std::string label = std::string("MAŤO ROM: ") + rom.label;
        list.push_back({rom.firmware, label, false, {{rom.sha1, 0x4000, label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = pmd85::Keyboard::bindings();
    bindings.insert({{"P1 Up", "Pad1 DPad Up"},
                     {"P1 Down", "Pad1 DPad Down"},
                     {"P1 Left", "Pad1 DPad Left"},
                     {"P1 Right", "Pad1 DPad Right"},
                     {"P1 Fire", "Pad1 A"},
                     {"P2 Up", "Pad2 DPad Up"},
                     {"P2 Down", "Pad2 DPad Down"},
                     {"P2 Left", "Pad2 DPad Left"},
                     {"P2 Right", "Pad2 DPad Right"},
                     {"P2 Fire", "Pad2 A"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pmd85>(params);
  }
};

} // namespace

const emu::CoreFactory& pmd85_factory() {
  static const Pmd85Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
