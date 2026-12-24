// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME src/mame/kyocera/kyocera.cpp (the ports' wiring and the banks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The TRS-80 Model 100 (1983), Kyocera's notebook computer as Tandy sold it, the Tandy 102 (1986) and the Tandy 200
// (1984): an 80C85 at 2.4576 MHz, an 8155, an LCD, a clock chip, and memory that a battery keeps.
//
//   Model 100, Tandy 102               Tandy 200
//   &0000  ROM, 32K, or the option ROM   ROM, 32K, or Multiplan's, or the option ROM
//   &8000  RAM, to 32K, at the top       ROM, 8K more; &A000 RAM, 24K, in up to three banks
//   port A0 the modem's relay            the tone dialler
//   port B0 the 8155: keyboard strobes, LCD selects, sound and baud rate, printer
//   port C0 a 6402 UART                  an 8251
//   port D0 the UART's status, control   the banks
//   port E0 keyboard; ROM, tape motor, printer and clock strobes
//   port F0 the LCD: ten HD44102         one HD61830
//   port 90                              an RP5C01 clock
//
// What the ROM does was read from the ROM. See docs/m100.md.

#include "cores/m100/m100.h"

#include "cores/m100/keyboard.h"
#include "cores/m100/serial_computer.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8085.h"
#include "devices/io/i8155/i8155.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/im6402/im6402.h"
#include "devices/io/rp5c15/rp5c15.h"
#include "devices/io/upd1990a/upd1990a.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/m100_co/m100_co_format.h"
#include "devices/video/hd44102/hd44102.h"
#include "devices/video/hd61830/hd61830.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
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

constexpr int kClockHz = 2'457'600; // 4.9152 MHz / 2
constexpr int kFrameCycles = kClockHz / 60;

constexpr std::size_t kBankSize = 0x8000;
constexpr std::size_t kRomBlock = 0x2000; // the Tandy 200's ROM at &8000
constexpr std::uint16_t kRamBase = 0x8000;
constexpr std::uint16_t kUpperRamBase = 0xA000; // the Tandy 200's
constexpr std::size_t kUpperBank = 0x6000;

constexpr int kColumns = 240;
constexpr int kMargin = 4;
constexpr std::uint32_t kPaper = 0xFF97A292;
constexpr std::uint32_t kInk = 0xFF2C3440;

// The 8155's port B.
constexpr std::uint8_t kToneOff = 0x04;  // the loudspeaker follows kBell alone, not the timer
constexpr std::uint8_t kPowerOff = 0x10; // turns the machine off
constexpr std::uint8_t kBell = 0x20;
constexpr std::uint8_t kNotDtr = 0x40;
constexpr std::uint8_t kNotRts = 0x80;

// Its port C, all inputs.
constexpr std::uint8_t kClockData = 0x01;
constexpr std::uint8_t kPowerGood = 0x01; // the Tandy 200's
constexpr std::uint8_t kPrinterReady = 0x02;

// Port E0.
constexpr std::uint8_t kOptionRom = 0x01;
constexpr std::uint8_t kPrinterStrobe = 0x02;
constexpr std::uint8_t kClockStrobe = 0x04;
constexpr std::uint8_t kMotor = 0x08;
constexpr std::uint8_t kPrinterStrobe200 = 0x01;
constexpr std::uint8_t kMotor200 = 0x02;

// How long the capacitors keep the machine going once its switch is off.
// The pulses that interrupt the processor to look at the keys, in a second. The Tandy 200's are the processor's clock
// divided: its ROM counts 150 to a second (&1CC1).
constexpr int kTicks = 64;
constexpr int kTicks200 = 150;
constexpr int kHoldUpCycles = kClockHz / 20;
// A tone this short can't be heard, nor made by the loudspeaker: the timer is then the serial port's.
constexpr int kInaudiblePeriod = kClockHz / 20'000;

struct ModelInfo {
  const char* id;
  const char* firmware;
  const char* label;
  KnownDump dump;
  int rows; // of the LCD
  bool tandy200;
};
const std::vector<ModelInfo>& models() {
  static const std::vector<ModelInfo> kModels = {
      {"M100", "m100.rom", "TRS-80 Model 100",
       {"094dbc4ac5a4ea5cdf51a1ac581a40a9622bb25d", kBankSize, "Model 100 (m100rom.m12)"}, 64, false},
      {"T102", "m100.rom102", "Tandy 102",
       {"b6ede7735a361c80419f4c9c0e36e7d480c36d11", kBankSize, "Tandy 102 (m102rom.m12)"}, 64, false},
      {"T200", "m100.rom200", "Tandy 200",
       {"35d4e6a5fb8fc584419f57ec12b423f6021c0991", 2 * kBankSize + kRomBlock, "Tandy 200 (t200rom.bin)"}, 128, true},
  };
  return kModels;
}
const ModelInfo& find_model(const std::string& id) {
  const auto it = std::find_if(models().begin(), models().end(), [&](const auto& model) { return model.id == id; });
  if (it == models().end()) {
    throw std::runtime_error("Model 100: no such model: " + id);
  }
  return *it;
}

class M100;

struct Link {
  M100* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
  bool serial_in();
  void serial_out(bool level);
};
using Cpu = devices::I8085<Link>;

class M100 final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
  friend struct Link;

public:
  explicit M100(const CoreCreateParams& params)
      : MachineBase("TRS-80 Model 100", kClockHz, kFrameCycles),
        model_(find_model(params.sync_settings.get_string("model"))), link_{this}, cpu_(link_), keyboard_(controller_),
        option_slot_(
            {"option", "Option ROM", {"rom", "bin", "bx"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kBankSize) {
                throw std::runtime_error("An option ROM holds up to 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) {
              option_rom_.assign(image.begin(), image.end());
              option_rom_.resize(kBankSize, 0xFF);
            }),
        serial_slot_(
            {"serial", "Serial port (a computer)", {"ba", "do", "txt", "bas"}, true},
            [](std::span<const std::uint8_t>, const std::string&) {},
            [this](std::span<const std::uint8_t> file, const std::string&, bool) { computer_.insert(file, rom_); }),
        cassette_({"co"}, [](auto image, auto name) { return devices::read_m100_co(image, name); }, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    auto rom = params.firmware ? params.firmware(model_.firmware) : std::nullopt;
    if (!rom || rom->size() != model_.dump.size) {
      throw std::runtime_error(std::string("The ") + model_.label + " needs its firmware (" + model_.firmware +
                               "): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    option_rom_.assign(kBankSize, 0xFF);
    const int kilobytes = ram_fitted(std::stoi(sync.get_string("ram")));
    ram_.assign(static_cast<std::size_t>(kilobytes) * 1024, 0);
    save_name_ = std::string(model_.id) + "-" + std::to_string(kilobytes) + "K";
    pixels_.assign(static_cast<std::size_t>(kWidth * (model_.rows + 2 * kMargin)), kPaper);
    printed_.reserve(kPrintedRoom);

    cassette_.add_buttons(controller_);
    switch_button_ = controller_.add_button("Power Switch", "Power");
    add_power_buttons();
    // Programs in BASIC are text files, and go in by the serial port.
    bay_.attach(serial_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(option_slot_);

    offer_services();
    put_settings(params.settings);
    uart_8251_.set_data_set_ready(true);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    turn_switch(input.pressed(switch_button_));
    while (frame_cycle_ < kFrameCycles) {
      step();
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int height = model_.rows + 2 * kMargin;
    return {pixels_.data(), kWidth, height, kWidth, kWidth, height, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("m100", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("banks", banks_);
      archive.sync("control", control_);
      archive.sync("port_b", port_b_);
      archive.sync("powered", powered_);
      archive.sync("switch_held", switch_held_);
      archive.sync("hold_up", hold_up_);
      archive.sync("pulse_half", pulse_half_);
      archive.sync("serial_clock", serial_clock_);
      archive.sync("serial_part", serial_part_);
      archive.sync("sod", sod_);
      archive.sync_array("clock_ram", std::span(clock_ram_));
      cpu_.sync_state(archive);
      ports_.sync_state(archive);
      uart_.sync_state(archive);
      uart_8251_.sync_state(archive);
      calendar_.sync_state(archive);
      clock_chip_.sync_state(archive);
      for (auto& driver : drivers_) {
        driver.sync_state(archive);
      }
      lcd_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      option_slot_.sync_state(archive);
      serial_slot_.sync_state(archive);
      computer_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  static constexpr int kWidth = kColumns + 2 * kMargin;
  static constexpr int kDrivers = 10;
  static constexpr int kDriversAcross = 5;
  static constexpr std::size_t kClockRam = 26;       // the RP5C01's two banks of thirteen nibbles
  static constexpr std::size_t kClockRegisters = 13; // in its first bank, the time
  static constexpr std::size_t kPrintedRoom = 4096;
  static constexpr std::size_t kCalendarBytes = 5;

  // What a model can hold of what was asked for: the Tandy 200 has 24K or more, by banks, and the others up to 32K.
  [[nodiscard]] int ram_fitted(int kilobytes) const {
    constexpr int kBank = 24;
    constexpr int kMost = 32;
    if (model_.tandy200) {
      return std::max(kilobytes / kBank, 1) * kBank;
    }
    return std::min(kilobytes, kMost);
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  // The battery out and in again.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    calendar_ = {};
    clock_chip_.start("1984-01-01 00:00:00");
    clock_ram_.fill(0);
    pulse_half_ = pulse_half(model_.tandy200 ? kTicks200 : kTicks);
    for (auto& driver : drivers_) {
      driver.reset();
    }
    lcd_.reset();
    keyboard_.release_locks();
    reset_line();
  }

  // The button at the back. The memory stays, and the system finds its files there.
  void reset_line() override {
    powered_ = true;
    hold_up_ = 0;
    banks_ = 0;
    control_ = 0;
    port_b_ = 0;
    ports_.reset(clock_);
    uart_.reset();
    uart_8251_.reset();
    computer_.set_open(false);
    cassette_.motor(false);
    cpu_.set_trap(false);
    cpu_.reset_line();
  }

  void turn_switch(bool pressed) {
    if (pressed && !switch_held_) {
      if (!powered_) {
        reset_line();
      } else if (hold_up_ == 0) {
        // TRAP: the system notes where it was and turns itself off.
        hold_up_ = kHoldUpCycles;
        cpu_.set_trap(true);
      }
    }
    switch_held_ = pressed;
  }

  void turn_off() {
    powered_ = false;
    hold_up_ = 0;
    port_b_ = 0;
    cpu_.set_trap(false);
    cassette_.motor(false);
    beeper_.set_level(synth_, sound_time(), false);
  }

  // ---- the clock ----
  void step() {
    constexpr int kOffCycles = 1024;
    const int cycles = powered_ ? static_cast<int>(cpu_.step()) : kOffCycles;
    advance_clock(cycles);
    if (model_.tandy200) {
      clock_chip_.advance(cycles, kClockHz);
    } else {
      calendar_.advance(cycles, kClockHz);
    }
    if (!powered_) {
      polled_ = true; // it waits for its switch
      return;
    }
    if (hold_up_ > 0 && (hold_up_ -= cycles) <= 0) {
      turn_off();
      return;
    }
    cpu_.set_rst75(((clock_ / pulse_half_) & 1) != 0);
    run_timer(cycles);
    run_serial();
  }

  [[nodiscard]] static int pulse_half(int hz) { return kClockHz / (2 * hz); }

  void run_timer(int cycles) {
    const bool timed = (port_b_ & (kToneOff | kBell)) == kBell;
    const bool audible = timed && ports_.timer_running() && ports_.timer_period() >= kInaudiblePeriod;
    if (audible) {
      std::int64_t edge = ports_.next_edge(clock_ - cycles);
      while (edge <= clock_) {
        ports_.run_to(edge);
        const int at = std::clamp(frame_cycle_ - static_cast<int>(clock_ - edge), 0, kFrameCycles - 1);
        beeper_.set_level(synth_, static_cast<std::uint32_t>(at), ports_.timer_output(edge));
        edge = ports_.next_edge(edge);
      }
    } else {
      beeper_.set_level(synth_, sound_time(), (port_b_ & kBell) != 0);
    }
    ports_.run_to(clock_);
    if (ports_.timer_running()) {
      // The timer's output is the serial port's clock.
      const int period = ports_.timer_period();
      serial_part_ += cycles;
      serial_clock_ += serial_part_ / period;
      serial_part_ %= period;
    }
  }

  void run_serial() {
    if (model_.tandy200) {
      uart_8251_.run_to(serial_clock_);
      sent(uart_8251_.take_sent());
      constexpr int kOpen = devices::I8251::kDataTerminalReady | devices::I8251::kReceiveEnable;
      computer_.set_open((uart_8251_.command() & kOpen) == kOpen);
      if (const auto byte = computer_.next(serial_clock_, !uart_8251_.receive_ready())) {
        uart_8251_.receive(*byte);
      }
      cpu_.set_rst65(uart_8251_.receive_ready());
    } else {
      uart_.run_to(serial_clock_);
      sent(uart_.take_sent());
      if (const auto byte = computer_.next(serial_clock_, !uart_.data_ready())) {
        uart_.receive(*byte);
      }
      cpu_.set_rst65(uart_.data_ready());
    }
  }

  void sent(int byte) {
    if (byte >= 0) {
      computer_.heard(static_cast<std::uint8_t>(byte));
    }
  }

  // ---- memory ----
  // Where an address is in the ROM's file or the option's, or null.
  [[nodiscard]] const std::uint8_t* rom_at(std::uint16_t address) const {
    if (!model_.tandy200) {
      return address < kRamBase ? ((control_ & kOptionRom) != 0 ? option_rom_ : rom_).data() + address : nullptr;
    }
    if (address >= kUpperRamBase) {
      return nullptr;
    }
    if (address >= kRamBase) {
      return rom_.data() + address;
    }
    switch (banks_ & 3) {
    case 0: return rom_.data() + address;
    case 1: return rom_.data() + kBankSize + kRomBlock + address;
    case 2: return option_rom_.data() + address;
    default: return nullptr;
    }
  }
  // Or in the RAM, or past its end.
  [[nodiscard]] std::size_t ram_at(std::uint16_t address) const {
    if (model_.tandy200) {
      if (address < kUpperRamBase) {
        return ram_.size();
      }
      const auto bank = static_cast<std::size_t>((banks_ >> 2) & 3);
      return bank * kUpperBank + static_cast<std::size_t>(address - kUpperRamBase);
    }
    const std::size_t base = 0x10000 - ram_.size();
    return address < base ? ram_.size() : address - base;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (const std::uint8_t* rom = rom_at(address)) {
      return *rom;
    }
    const std::size_t at = ram_at(address);
    return at < ram_.size() ? ram_[at] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::size_t at = ram_at(address);
    if (at < ram_.size()) {
      ram_[at] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] unsigned selected() const {
    return static_cast<unsigned>(ports_.port_a() | ((ports_.port_b() & 3) << 8));
  }

  std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 0x9:
      if (model_.tandy200) {
        return read_clock(port & 15);
      }
      return 0xFF;
    case 0xB: {
      devices::I8155::Inputs inputs;
      if (model_.tandy200) {
        inputs.c = static_cast<std::uint8_t>(hold_up_ == 0 ? kPrinterReady | kPowerGood : kPrinterReady);
      } else {
        inputs.c = static_cast<std::uint8_t>(calendar_.output() ? kPrinterReady | kClockData : kPrinterReady);
      }
      return ports_.read(port & 7, clock_, inputs);
    }
    case 0xC:
      if (model_.tandy200) {
        return (port & 1) != 0 ? uart_8251_.status() : uart_8251_.read_data();
      }
      return uart_.read_data();
    case 0xD: return model_.tandy200 ? banks_ : uart_status();
    case 0xE: polled_ = true; return keyboard_.read(selected());
    case 0xF: return read_lcd(port);
    default: return 0xFF;
    }
  }

  [[nodiscard]] std::uint8_t uart_status() const {
    constexpr std::uint8_t kOverrun = 0x02;
    constexpr std::uint8_t kBufferEmpty = 0x10;
    constexpr std::uint8_t kPulledUp = 0x60;
    constexpr std::uint8_t kPowerGoodStatus = 0x80;
    return static_cast<std::uint8_t>(kPulledUp | (uart_.overrun() ? kOverrun : 0) |
                                     (uart_.buffer_empty() ? kBufferEmpty : 0) |
                                     (hold_up_ == 0 ? kPowerGoodStatus : 0));
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port >> 4) {
    case 0x9:
      if (model_.tandy200) {
        write_clock(port & 15, value);
      }
      break;
    case 0xB:
      ports_.write(port & 7, value, clock_);
      ports_changed();
      break;
    case 0xC:
      if (!model_.tandy200) {
        uart_.write_data(value);
      } else if ((port & 1) != 0) {
        uart_8251_.write_control(value);
      } else {
        uart_8251_.write_data(value);
      }
      break;
    case 0xD:
      if (model_.tandy200) {
        banks_ = value & 15;
      } else {
        uart_.write_control(value);
      }
      break;
    case 0xE: write_control(value); break;
    case 0xF: write_lcd(port, value); break;
    default: break;
    }
  }

  void ports_changed() {
    constexpr std::uint8_t kUndriven = kNotDtr | kNotRts; // an input until the system sets the 8155 up
    const std::uint8_t before = port_b_;
    port_b_ = ports_.port_b(kUndriven);
    if (!model_.tandy200) {
      computer_.set_open((port_b_ & (kNotDtr | kNotRts)) == 0);
      calendar_pins(ports_.port_a());
    }
    if ((port_b_ & ~before & kPowerOff) != 0) {
      turn_off();
    }
  }

  // The clock chip shares port A with the keyboard: its command, its shift clock and its data in.
  void calendar_pins(std::uint8_t lines) {
    constexpr std::uint8_t kShiftClock = 0x08;
    constexpr std::uint8_t kDataIn = 0x10;
    calendar_.pins((lines & 7) | ((lines & kDataIn) != 0 ? 8 : 0), (control_ & kClockStrobe) != 0,
                   (lines & kShiftClock) != 0);
  }

  void write_control(std::uint8_t value) {
    const auto rising = static_cast<std::uint8_t>(value & ~control_);
    control_ = value;
    if (model_.tandy200) {
      cassette_.motor((value & kMotor200) != 0);
      if ((rising & kPrinterStrobe200) != 0) {
        print(ports_.port_a());
      }
      return;
    }
    cassette_.motor((value & kMotor) != 0);
    if ((rising & kPrinterStrobe) != 0) {
      print(ports_.port_a());
    }
    calendar_pins(ports_.port_a());
    if ((rising & kClockStrobe) != 0) {
      // Commands 4 to 6 choose the pulses that interrupt the processor.
      constexpr int kPulses[] = {64, 256, 2048};
      const int command = ports_.port_a() & 7;
      if (command >= 4 && command <= 6) {
        pulse_half_ = pulse_half(kPulses[command - 4]);
      }
    }
  }

  void print(std::uint8_t value) {
    if (printed_.size() < kPrintedRoom) {
      printed_.push_back(value);
    }
  }

  // ---- the Tandy 200's clock ----
  // An RP5C01: an RP5C15 with two banks of memory after the time and the alarm.
  static constexpr int kClockMode = 13;
  [[nodiscard]] std::optional<std::size_t> clock_ram_at(int reg) const {
    const int bank = clock_chip_.read(kClockMode) & 3;
    if (reg >= kClockMode || bank < 2) {
      return std::nullopt;
    }
    return (static_cast<std::size_t>(bank) - 2) * kClockRegisters + static_cast<std::size_t>(reg);
  }
  [[nodiscard]] std::uint8_t read_clock(int reg) const {
    const auto at = clock_ram_at(reg);
    return at ? clock_ram_[*at] : clock_chip_.read(reg);
  }
  void write_clock(int reg, std::uint8_t value) {
    if (const auto at = clock_ram_at(reg)) {
      clock_ram_[*at] = value & 15;
    } else {
      clock_chip_.write(reg, value);
    }
  }

  // ---- the LCD ----
  std::uint8_t read_lcd(std::uint8_t port) {
    if (model_.tandy200) {
      return (port & 1) != 0 ? devices::Hd61830::read_status() : lcd_.read_data();
    }
    std::uint8_t value = 0;
    for (std::size_t index = 0; index < drivers_.size(); ++index) {
      if (((selected() >> index) & 1) != 0) {
        value |= (port & 1) != 0 ? drivers_[index].read_data() : drivers_[index].read_status();
      }
    }
    return value;
  }
  void write_lcd(std::uint8_t port, std::uint8_t value) {
    if (model_.tandy200) {
      if ((port & 1) != 0) {
        lcd_.write_instruction(value);
      } else {
        lcd_.write_data(value);
      }
      return;
    }
    for (std::size_t index = 0; index < drivers_.size(); ++index) {
      if (((selected() >> index) & 1) == 0) {
        continue;
      }
      if ((port & 1) != 0) {
        drivers_[index].write_data(value);
      } else {
        drivers_[index].write_control(value);
      }
    }
  }

  [[nodiscard]] bool lit(int column, int row) const {
    if (!powered_) {
      return false;
    }
    if (model_.tandy200) {
      return lcd_.lit(column, row);
    }
    using Driver = devices::Hd44102;
    const int index = (row / Driver::kRows) * kDriversAcross + column / Driver::kColumns;
    return drivers_[static_cast<std::size_t>(index)].lit(column % Driver::kColumns, row % Driver::kRows);
  }
  void draw() {
    for (int row = 0; row < model_.rows; ++row) {
      std::uint32_t* line = pixels_.data() + (row + kMargin) * kWidth + kMargin;
      for (int column = 0; column < kColumns; ++column) {
        line[column] = lit(column, row) ? kInk : kPaper;
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"m100"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // What the battery keeps: the memory and the clock.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_);
    if (!model_.tandy200) {
      for (std::size_t byte = 0; byte < kCalendarBytes; ++byte) {
        kept.push_back(static_cast<std::uint8_t>((calendar_.calendar() >> (byte * 8)) & 0xFF));
      }
      return kept;
    }
    auto chip = clock_chip_;
    chip.write(kClockMode, chip.read(kClockMode) & 0x0C);
    for (std::size_t reg = 0; reg < kClockRegisters; ++reg) {
      kept.push_back(chip.read(static_cast<int>(reg)));
    }
    kept.insert(kept.end(), clock_ram_.begin(), clock_ram_.end());
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const std::size_t clock_size = model_.tandy200 ? kClockRegisters + kClockRam : kCalendarBytes;
    if (data.size() != ram_.size() + clock_size) {
      power_on();
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    data = data.subspan(ram_.size());
    if (!model_.tandy200) {
      std::uint64_t calendar = 0;
      for (std::size_t byte = 0; byte < kCalendarBytes; ++byte) {
        calendar |= static_cast<std::uint64_t>(data[byte]) << (byte * 8);
      }
      calendar_.set_calendar(calendar);
      return;
    }
    const std::uint8_t mode = clock_chip_.read(kClockMode);
    clock_chip_.write(kClockMode, mode & 0x0C);
    for (std::size_t reg = 0; reg < kClockRegisters; ++reg) {
      clock_chip_.write(static_cast<int>(reg), data[reg]);
    }
    clock_chip_.write(kClockMode, mode);
    std::copy_n(data.begin() + kClockRegisters, clock_ram_.size(), clock_ram_.begin());
  }

  const ModelInfo& model_;
  bool sod_ = false; // the tape's output; before the processor, which sets it at once
  Link link_;
  Cpu cpu_;
  devices::I8155 ports_;
  devices::Im6402 uart_;
  devices::I8251 uart_8251_;
  devices::Upd1990a calendar_;
  devices::Rp5c15 clock_chip_;
  std::array<devices::Hd44102, kDrivers> drivers_;
  devices::Hd61830 lcd_;
  m100::Keyboard keyboard_;
  m100::SerialComputer computer_;
  ImageSlot option_slot_;
  ImageSlot serial_slot_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"speaker"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> option_rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kClockRam> clock_ram_{};
  std::vector<std::uint32_t> pixels_;
  std::vector<std::uint8_t> printed_; // this frame
  std::string save_name_;
  std::size_t switch_button_ = 0;

  std::uint8_t banks_ = 0;   // the Tandy 200's port D0
  std::uint8_t control_ = 0; // port E0
  std::uint8_t port_b_ = 0;  // the 8155's, as last driven
  bool powered_ = true;
  bool switch_held_ = false;
  int hold_up_ = 0; // cycles left once the switch is off
  int pulse_half_ = pulse_half(kTicks);
  std::int64_t serial_clock_ = 0;
  int serial_part_ = 0;

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }
// The tape's input inverts. The ROMs rely on it: they find which way up a tape is from how alike its cycles are, and the
// right way round the leader looks the same to them for ever.
bool Link::serial_in() { return !machine_->cassette_.ear(); }
void Link::serial_out(bool level) {
  if (level != machine_->sod_) {
    machine_->sod_ = level;
    machine_->cassette_.output(level);
  }
}

class M100Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"m100", "TRS-80 Model 100", "With the 32K most programs want.", {{"model", std::string("M100")}}},
        {"m100-8k",
         "TRS-80 Model 100, 8K",
         "As the cheaper one was sold in 1983.",
         {{"model", std::string("M100")}, {"ram", std::string("8")}}},
        {"t102", "Tandy 102", "The thinner successor of 1986.", {{"model", std::string("T102")}}},
        {"t200",
         "Tandy 200",
         "Sixteen lines that fold up, Multiplan in ROM, and three banks of 24K.",
         {{"model", std::string("T200")}, {"ram", std::string("72")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "m100",
        "",
        "Model 100",
        "Tandy TRS-80 Model 100",
        "Vitrine contributors",
        "The reporters' notebook computer: Microsoft BASIC, a text editor and a terminal in ROM, eight lines of forty "
        "characters, and files that stay when it is off. With its successors, the Tandy 102 and 200.",
        "Tandy",
        1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"M100", "80C85, 2.46 MHz", "Hitachi HD44102, 240x64 LCD", "beeper", "8K to 32K",
         "Cassettes, option ROM, serial port"},
        {"T102", "80C85, 2.46 MHz", "Hitachi HD44102, 240x64 LCD", "beeper", "24K or 32K",
         "Cassettes, option ROM, serial port"},
        {"T200", "80C85, 2.46 MHz", "Hitachi HD61830, 240x128 LCD", "beeper", "24K to 72K",
         "Cassettes, option ROM, serial port"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "M100",
                      {{"M100", "TRS-80 Model 100 (1983)"},
                       {"T102", "Tandy 102 (1986)"},
                       {"T200", "Tandy 200 (1984)"}});
      schema.add_enum("ram", "RAM",
                      "Kept by the battery. The Model 100 and 102 take up to 32K; the 200 has banks of 24K.", "32",
                      {{"8", "8K"},
                       {"16", "16K"},
                       {"24", "24K"},
                       {"32", "32K"},
                       {"48", "48K, two banks"},
                       {"72", "72K, three banks"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The loudspeaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& model : models()) {
        list.push_back({model.firmware, std::string(model.label) + ": the ROM", false, {model.dump}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::string(find_model(std::string(model)).tandy200 ? "24" : "32")}};
  }

  std::map<std::string, std::string> default_bindings() const override { return m100::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<M100>(params); }
};

} // namespace

const emu::CoreFactory& m100_factory() {
  static const M100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
