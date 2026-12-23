// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DAI Personal Computer (Data Applications International, Brussels, 1980; from 1982 Indata's): an 8080A at 2 MHz
// with a semi-compiled BASIC in 24K of ROM, up to 48K of RAM, a picture of sixteen colours whose lines each have their
// own mode, and three voices and a noise in stereo.
//
//   &0000  RAM
//   &C000  ROM, 8K
//   &E000  ROM, 4K of 16K
//   &F800  the stack's own 256 bytes
//   &FB00  the mathematics chip, an option (absent here)
//   &FC00  8253: the sound's counters
//   &FD00  the paddles, volumes, cassettes and ROM bank
//   &FE00  8255: the bus for the outside world
//   &FF00  TMS5501: keyboard, timers, serial port and interrupts
//
// A push anywhere from &F000 to &F7FF, below the stack, interrupts: that is how BASIC hears of an overflow.
//
// The CPU and the picture share the RAM in turns, so a RAM access waits one or two states. The wiring and the times are
// from the machine's circuit diagrams and reference manual (Data Applications International, 1980) and MAME's DAI driver
// (src/mame/dai/, BSD-3-Clause, Krzysztof Strzecha, Nathan Woods). See docs/dai.md.

#include "cores/dai/dai.h"

#include "cores/dai/keyboard.h"
#include "cores/dai/sound.h"
#include "cores/dai/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/tms5501/tms5501.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"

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

// The machine has an 18 MHz crystal, of which the CPU takes a ninth and the memory's turns a sixteenth, and a
// television's lines of 64 us. Here a common clock counts eleven to the CPU's one, and two to a dot of its finest text.
constexpr int kCpuHz = 2'000'000;
constexpr int kCpuDivider = 11;
constexpr int kClockHz = kCpuHz * kCpuDivider;
constexpr int kFrameCycles = kCpuHz / 50; // of the CPU: a field of 312 and a half lines
constexpr int kFrameClocks = kFrameCycles * kCpuDivider;

constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kBankSize = 0x1000;
constexpr std::size_t kBanks = 4;
constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::uint16_t kBankBase = 0xE000;
constexpr std::uint16_t kOverflowBase = 0xF000;
constexpr std::uint16_t kStackBase = 0xF800;
constexpr std::uint16_t kDevicesBase = 0xF900;
constexpr std::size_t kStackSize = 0x100;
constexpr std::uint16_t kStartUpInversion = 0xC000; // of the address, since the reset

// The discrete port at &FD00.
constexpr std::uint8_t kPage = 0x04;
constexpr std::uint8_t kSerialReady = 0x08;
constexpr std::uint8_t kFirstButton = 0x10;
constexpr std::uint8_t kSecondButton = 0x20;
constexpr std::uint8_t kRandom = 0x40;
constexpr std::uint8_t kTapeIn = 0x80;
// And at &FD06.
constexpr std::uint8_t kTapeOut = 0x01;
constexpr std::uint8_t kPaddleSelect = 0x07;
constexpr std::uint8_t kPaddleEnable = 0x08;
constexpr std::uint8_t kFirstMotorOff = 0x10;
constexpr int kBankShift = 6;

// The paddles: a timer of 1.2 nF through a 15K resistor and the paddle, counted at 2 MHz. BASIC subtracts 49.
constexpr std::size_t kPaddles = 6;
constexpr int kPaddleLeast = 50;
constexpr int kPaddleMost = 255;

constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr const char* kDefaultModel = "dai";

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr std::array<Rom, 6> kRoms = {{
    {"dai.rom", "DAI BASIC V1.1, &C000", "6bbe2336c717354beab2ae201debeb4fd055bdcb", kRomSize},
    {"dai.bank0", "DAI BASIC V1.1, bank 0", "3d1824a1f273882f934249ef3cb1b38ef99de7b9", kBankSize},
    {"dai.bank1", "DAI BASIC V1.1, bank 1", "523656f0a9d98888cd3e2bd66886c589e9ae75b4", kBankSize},
    {"dai.bank2", "DAI BASIC V1.1, bank 2", "573d65dc82321970dcaf81d7638a02252ea18a7a", kBankSize},
    {"dai.bank3", "DAI BASIC V1.1, bank 3", "96fc3cc4b8a2873f0d044bd8033d1e7b7197dd97", kBankSize},
    {"dai.characters", "DAI character generator", "24119b2984ab4e50dc0dabae1065ff6d6c1f237d", kBankSize},
}};
constexpr std::size_t kCharacterRom = 5;

std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const Rom& rom) {
  auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The DAI needs its firmware (") + rom.id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_dai_tape(image);
}

class Dai;

struct Link {
  Dai* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Dai final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Dai(const CoreCreateParams& params)
      : MachineBase("DAI Personal Computer", kClockHz, kFrameClocks), link_{this}, cpu_(link_),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024),
        characters_(firmware(params, kRoms[kCharacterRom])),
        video_(ram_, characters_, static_cast<std::uint16_t>(ram_.size() - 1)),
        controller_chip_(chip_lines_, kCpuHz), outside_bus_(outside_lines_), keyboard_(controller_, dai::keyboard_rows()),
        cassette_({"dai", "bas", "bin", "tab"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_)) {
    for (std::size_t index = 0; index < kCharacterRom; ++index) {
      const auto data = firmware(params, kRoms[index]);
      rom_.insert(rom_.end(), data.begin(), data.end());
    }
    rom_domain_.emplace("ROM", std::span(rom_), false);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    if (params.sync_settings.get_bool("paddles")) {
      add_paddles();
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(stack_domain_);
    add_domain(*rom_domain_);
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
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_paddles(input);
    sound_.begin_frame((clock_ - frame_cycle_) / kCpuDivider);
    video_.begin_field();
    controller_chip_.set_input7(true);
    in_page_ = true;
    while (frame_cycle_ < kFrameClocks) {
      const std::int64_t before = clock_ / kCpuDivider;
      controller_chip_.run_to(before);
      const bool asks = controller_chip_.interrupt();
      cpu_.set_interrupt(asks, controller_chip_.vector());
      state_ = 0;
      waits_ = 0;
      const int states = reset_held_ ? kIdleStates : static_cast<int>(cpu_.step());
      if (asks && !cpu_.interrupt_pending()) {
        controller_chip_.acknowledge();
      }
      advance_clock((states + waits_) * kCpuDivider);
      state_ = 0;
      waits_ = 0;
      if (in_page_ && !dai::Video::page(frame_cycle_)) {
        in_page_ = false;
        controller_chip_.set_input7(false);
      }
      if (clock_ / kCpuDivider >= sound_due_) {
        run_sound(clock_ / kCpuDivider);
      }
    }
    run_sound((clock_ - frame_cycle_ + kFrameClocks) / kCpuDivider);
    video_.run_to(kFrameClocks);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(),          dai::Video::kVisibleWidth, dai::Video::kVisibleLines, dai::Video::kVisibleWidth,
            dai::Video::kVirtualWidth, dai::Video::kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("dai", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("starting", starting_);
      archive.sync("control", control_);
      archive.sync("scanned_lines", scanned_lines_);
      archive.sync_array("paddle_ends", std::span(paddle_ends_));
      archive.sync("sound_due", sound_due_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      sound_.sync_state(archive);
      controller_chip_.sync_state(archive);
      outside_bus_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
    });
  }

private:
  static constexpr int kIdleStates = 16; // at a time, while RESET is held

  // What the TMS5501 drives and reads.
  struct ChipLines {
    Dai& machine;
    void serial_output(bool /*level*/, std::int64_t /*now*/) {} // the printer's socket
    [[nodiscard]] std::uint8_t external_inputs() { return machine.keys(); }
    void external_outputs(std::uint8_t value) { machine.scanned_lines_ = value; }
  };
  // The bus for cards outside: none is fitted.
  struct OutsideLines {
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_b_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    // The ROM starts a system from the bus if C5 is high, so with nothing there it isn't.
    [[nodiscard]] int ppi_port_c_pins() { return 0x00; }
  };

  // The CPU's cycle at this point of the instruction.
  [[nodiscard]] std::int64_t now() const { return clock_ / kCpuDivider + state_ + waits_; }

  void run_sound(std::int64_t until) {
    constexpr int kInterval = 64;
    sound_.run_to(until);
    sound_due_ = until + kInterval;
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    stack_.fill(0);
    controller_chip_.power_on(now());
    sound_.power_on(now());
    reset_line();
  }
  void reset_line() override {
    starting_ = true;
    outside_bus_.reset();
    write_control(0);
    cpu_.reset();
  }

  // ---- memory ----
  // From the reset until the CPU first gives an address from &8000 up, the two highest address lines are inverted.
  [[nodiscard]] std::uint16_t decoded(std::uint16_t address) {
    if (starting_) {
      if (address >= 0x8000) {
        starting_ = false;
      } else {
        return static_cast<std::uint16_t>(address ^ kStartUpInversion);
      }
    }
    return address;
  }

  [[nodiscard]] std::uint8_t rom_at(std::uint16_t address) const {
    if (address < kBankBase) {
      return rom_[static_cast<std::size_t>(address - kRomBase)];
    }
    const auto bank = static_cast<std::size_t>(control_ >> kBankShift);
    return rom_[kRomSize + kBankSize * bank + static_cast<std::size_t>(address - kBankBase)];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomBase) {
      return address < ram_.size() ? ram_[address] : 0xFF;
    }
    if (address < kOverflowBase) {
      return rom_at(address);
    }
    return address >= kStackBase && address < kDevicesBase ? stack_[address - kStackBase] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kStackBase && address < kDevicesBase) {
      stack_[address - kStackBase] = value;
    }
  }

  // A RAM access waits for the CPU's turn. The memory's cycle is of sixteen clocks of the 18 MHz crystal; it takes the
  // CPU's request at the fourteenth and has the byte ten later, in time for the first wait state or the second.
  void wait_for_ram() {
    constexpr int kCrystalClocks = 9; // of a CPU state
    constexpr int kTurn = 16;
    constexpr int kTaken = 14;
    constexpr int kLongestForOneWait = 8;
    const auto phase = static_cast<int>((now() * kCrystalClocks) % kTurn);
    waits_ += (kTaken - phase + kTurn) % kTurn > kLongestForOneWait ? 2 : 1;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t raw_address) {
    const std::uint16_t address = decoded(raw_address);
    std::uint8_t value = 0;
    if (address < kRomBase) {
      wait_for_ram();
      value = peek(address);
    } else if (address < kDevicesBase) {
      value = peek(address);
      if (address >= kOverflowBase && address < kStackBase) {
        overflow();
      }
    } else {
      value = read_device(address);
    }
    next_access();
    return value;
  }
  void write_memory(std::uint16_t raw_address, std::uint8_t value) {
    const std::uint16_t address = decoded(raw_address);
    if (address < kRomBase) {
      wait_for_ram();
      video_.run_to(static_cast<int>(frame_cycle_ + (state_ + waits_) * kCpuDivider));
      poke(address, value);
    } else if (address < kDevicesBase) {
      poke(address, value);
      if (address >= kOverflowBase && address < kStackBase) {
        overflow();
      }
    } else {
      write_device(address, value);
    }
    next_access();
  }
  // The opcode's access takes four states and the others three.
  void next_access() { state_ += state_ == 0 ? 4 : 3; }
  void overflow() {
    controller_chip_.set_sense(true);
    controller_chip_.set_sense(false);
  }

  // ---- the devices ----
  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    switch (address >> 8) {
    case 0xFC:
      return sound_.read_counter((address >> 1) & 3, now());
    case 0xFD:
      return read_discrete(address & 0x0F);
    case 0xFE:
      return static_cast<std::uint8_t>(outside_bus_.read(address & 3));
    case 0xFF:
      return controller_chip_.read(address & 0x0F, now());
    default:
      return 0xFF;
    }
  }
  void write_device(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    switch (address >> 8) {
    case 0xFC:
      sound_.write_counter((address >> 1) & 3, value, now());
      break;
    case 0xFD:
      write_discrete(address & 0x0F, value);
      break;
    case 0xFE:
      outside_bus_.write(address & 3, value);
      break;
    case 0xFF:
      controller_chip_.write(address & 0x0F, value, now());
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_discrete(int reg) {
    if (reg == 1) {
      start_paddles();
      return 0xFF;
    }
    if (reg != 0) {
      return 0xFF;
    }
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const bool page = dai::Video::page(frame_cycle_ + (state_ + waits_) * kCpuDivider);
    const bool tape = cassette_.playing() && cassette_.ear();
    if (!paddle_axes_.empty() && !cassette_.playing()) {
      polled_ = true;
    }
    return static_cast<std::uint8_t>((page ? kPage : 0) | kSerialReady | paddle_buttons_ |
                                     (sound_.random_bit(now()) ? kRandom : 0) | (tape ? kTapeIn : 0));
  }
  void write_discrete(int reg, std::uint8_t value) {
    switch (reg) {
    case 1:
      start_paddles();
      break;
    case 4:
    case 5:
      sound_.write_volumes(reg - 4, value, now());
      break;
    case 6:
    case 7:
      write_control(value);
      break;
    default:
      break;
    }
  }
  void write_control(std::uint8_t value) {
    control_ = value;
    const bool level = (value & kTapeOut) != 0;
    cassette_.output(level);
    cassette_.motor((value & kFirstMotorOff) == 0);
    tape_sound_.set_level(synth_, sound_time(), level);
    gate_paddle();
  }

  // ---- the keyboard: a line of keys for each output, all the lines of a 1 together, a 1 for a key down ----
  [[nodiscard]] std::uint8_t keys() {
    polled_ = true;
    std::uint32_t contacts = 0;
    for (int line = 0; line < dai::kKeyboardLines; ++line) {
      if (((scanned_lines_ >> line) & 1) != 0) {
        contacts |= keyboard_.line(static_cast<std::size_t>(line));
      }
    }
    const bool page = dai::Video::page(frame_cycle_ + (state_ + waits_) * kCpuDivider);
    return static_cast<std::uint8_t>((contacts & 0x7F) | (page ? 0x80 : 0));
  }

  // ---- the paddles ----
  void add_paddles() {
    constexpr int kMiddle = (kPaddleMost + 1) / 2;
    for (std::size_t index = 0; index < kPaddles; ++index) {
      paddle_axes_.push_back(
          controller_.add_axis("Paddle " + std::to_string(index), {0, kPaddleMost, kMiddle}, "Paddles"));
    }
    for (int player = 1; player <= 2; ++player) {
      for (const char* direction : {"Left", "Right", "Up", "Down"}) {
        paddle_directions_.push_back(
            controller_.add_button("P" + std::to_string(player) + " " + direction, "Paddles"));
      }
    }
    button_controls_ = {controller_.add_button("P1 Button", "Paddles"), controller_.add_button("P2 Button", "Paddles")};
  }
  // A stick has three paddles, of which the first two are its directions.
  void sample_paddles(const InputFrame& input) {
    if (paddle_axes_.empty()) {
      return;
    }
    for (std::size_t index = 0; index < kPaddles; ++index) {
      paddle_values_[index] = std::clamp<int>(input.axis(paddle_axes_[index]), 0, kPaddleMost);
    }
    constexpr std::size_t kPaddlesOfStick = 3;
    constexpr std::size_t kDirections = 4;
    for (std::size_t index = 0; index < paddle_directions_.size(); ++index) {
      if (input.pressed(paddle_directions_[index])) {
        const std::size_t paddle = index / kDirections * kPaddlesOfStick + index % kDirections / 2;
        paddle_values_[paddle] = index % 2 == 0 ? 0 : kPaddleMost;
      }
    }
    paddle_buttons_ = static_cast<std::uint8_t>((input.pressed(button_controls_[0]) ? kFirstButton : 0) |
                                                (input.pressed(button_controls_[1]) ? kSecondButton : 0));
  }
  void start_paddles() {
    polled_ = true;
    for (std::size_t index = 0; index < kPaddles; ++index) {
      paddle_ends_[index] = now() + kPaddleLeast + (paddle_axes_.empty() ? kPaddleMost : paddle_values_[index]);
    }
    gate_paddle();
  }
  // With the paddles enabled, the first counter counts while the chosen one's timer runs.
  void gate_paddle() {
    const std::size_t paddle = control_ & kPaddleSelect;
    if ((control_ & kPaddleEnable) == 0) {
      sound_.open_gate(now());
    } else {
      sound_.open_gate_until(paddle < kPaddles ? paddle_ends_[paddle] : 0, now());
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"dai"}; }

  Link link_;
  Cpu cpu_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> characters_;
  std::vector<std::uint8_t> rom_; // &C000, then the four banks
  std::array<std::uint8_t, kStackSize> stack_{};

  dai::Video video_;
  dai::Sound sound_{synth_, kCpuDivider, kFrameCycles};
  ChipLines chip_lines_{*this};
  OutsideLines outside_lines_;
  devices::Tms5501<ChipLines> controller_chip_;
  devices::Ppi8255<OutsideLines> outside_bus_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  bool accelerate_ = true;
  bool starting_ = true;
  bool in_page_ = false;
  int state_ = 0; // T-states into the instruction, without the waits
  int waits_ = 0; // and the wait states so far
  std::int64_t sound_due_ = 0;
  std::uint8_t control_ = 0; // &FD06
  std::uint8_t scanned_lines_ = 0;

  std::vector<std::size_t> paddle_axes_;
  std::vector<std::size_t> paddle_directions_; // left, right, up and down for each stick
  std::array<std::size_t, 2> button_controls_{};
  std::array<int, kPaddles> paddle_values_{};
  std::array<std::int64_t, kPaddles> paddle_ends_{}; // the CPU cycle at which each timer runs out
  std::uint8_t paddle_buttons_ = 0;

  I8080TapeSkip tape_skip_{kLoaderWindow, kCpuDivider};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain stack_domain_{"Stack RAM", std::span(stack_)};
  std::optional<ByteSpanDomain> rom_domain_;
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t /*port*/) { return 0xFF; } // no device answers the CPU's ports
void Link::output(std::uint8_t /*port*/, std::uint8_t /*value*/) {}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

class DaiFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dai",
                                "",
                                "DAI",
                                "DAI",
                                "Vitrine contributors",
                                "The DAI Personal Computer: an 8080 with a fast BASIC, sixteen colours and stereo sound, "
                                "made in Brussels.",
                                "DAI",
                                1980};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Intel 8080A, 2 MHz", "discrete logic, up to 528 dots a line, 16 colours",
         "Intel 8253, three voices and noise, stereo", "48K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine as Data Applications International made it, or as Indata did later.",
                      kDefaultModel, {{"dai", "DAI Personal Computer"}, {"indata", "Indata DAI"}});
      schema.add_enum("ram", "Memory", "In K. The smaller machines have fewer of the picture's modes.", "48",
                      {{"8", "8K"}, {"12", "12K"}, {"32", "32K"}, {"36", "36K"}, {"48", "48K"}});
      schema.add_bool("paddles", "Paddles", "Two sticks of three paddles and a button, in the DIN sockets.", true);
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
      schema.add_int("volume", "Sound volume", "The three voices and the noise.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, rom.size, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(dai::keyboard_rows());
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player;
      const std::string pad = std::string("Pad") + player;
      for (const char* direction : {"Left", "Right", "Up", "Down"}) {
        bindings[control + " " + direction] = pad + " " + direction;
      }
      bindings[control + " Button"] = pad + " A";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Dai>(params); }
};

} // namespace

const emu::CoreFactory& dai_factory() {
  static const DaiFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
