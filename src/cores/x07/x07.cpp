// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Sandro Ronco
//
// Derived from: MAME @ db241df3f0
//               src/mame/canon/x07.cpp (BSD-3-Clause): the gate array's registers, the memory's places, the
// printer's
//               bits and the known ROMs.

// The Canon X-07 (1983): an NSC800, which is a Z80 with three more interrupts, Microsoft BASIC in 20K of ROM, 8K of RAM
// that a battery keeps, a card slot and an LCD of 20 by 4 characters. A second processor, the T6834 (t6834.h), has the
// display, the keyboard, the clock and the power. The gate array HD61L202F joins them:
//
//   port F0      what the byte from the T6834 is, and which interrupts are let through
//   port F1      the byte from or to the T6834
//   port F2, F3  the divider's count; reading F2: which of all these are ready
//   port F4      the cassette's relay, the buzzer, what the divider is for, the printer's data
//   port F5      strobes: a byte was taken or is there, a printer's bit
//   port F6, F7  the serial unit (serial_unit.h)
//   port BB      inside the NSC800: which of its interrupts are let through
//
// See docs/x07.md.

#include "cores/x07/x07.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/x07/keyboard.h"
#include "cores/x07/serial_unit.h"
#include "cores/x07/t6834.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/x07_tape/x07_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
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

constexpr int kClockHz = 3'840'000; // a crystal of 15.36 MHz
constexpr int kFramesPerSecond = 60;
constexpr int kFrameCycles = kClockHz / kFramesPerSecond;
constexpr int kServiceCycles = 20; // how often everything but the processor is brought up to date
constexpr int kCountCycles = 10;   // to a count of the divider

constexpr std::uint16_t kRomStart = 0xB000;
constexpr std::size_t kRomSize = 20 * 1024;
constexpr std::size_t kRamSize = 16 * 1024;
constexpr std::size_t kCardRamSize = 8 * 1024;
constexpr std::size_t kCardRomSize = 8 * 1024;
constexpr std::uint16_t kCardRomStart = 0x6000;

struct Memory {
  const char* id;
  const char* label;
  int internal_kb;
  int card_kb;
};
constexpr Memory kMemories[] = {
    {"8", "8K", 8, 0},
    {"12", "12K (with an XM-100 card)", 8, 4},
    {"16", "16K (with the XR-100 inside)", 16, 0},
    {"20", "20K (XR-100 and an XM-100 card)", 16, 4},
    {"24", "24K (XR-100 and an XM-101 card)", 16, 8},
};
constexpr std::size_t kDefaultMemory = 2;

// The display's glass, in MAME's colours. Its dots are higher than wide (a photograph, docs/x07.md).
constexpr int kMargin = 2;
constexpr int kWidth = x07::kLcdWidth + 2 * kMargin;
constexpr int kHeight = x07::kLcdHeight + 2 * kMargin;
constexpr int kShownHeight = 42;
constexpr std::uint32_t kGlass = 0xFF8A9294;
constexpr std::uint32_t kDark = 0xFF5C5358;

void check_card(std::span<const std::uint8_t> image, const std::string&) {
  if (image.size() != kCardRomSize) {
    throw std::runtime_error("An X-07 ROM card has 8K.");
  }
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view) {
  return devices::read_x07_tape(image);
}

class X07;

struct Link {
  X07* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class X07 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link;

public:
  explicit X07(const CoreCreateParams& params)
      : MachineBase("Canon X-07", kClockHz, kFrameCycles), memory_(chosen_memory(params.sync_settings)),
        rom_(firmware(params, "x07.rom", kRomSize)), font_(firmware(params, "x07.font", x07::kFontSize)),
        cpu_(Link{this}), keyboard_(controller_, x07::keyboard_rows()), sub_(font_, kClockHz),
        cassette_({"cas", "k7"}, read_tape, clock_, kClockHz),
        card_slot_(MediaSlot{"card", "ROM card", {"rom", "bin"}, true}, check_card,
                   [this](std::span<const std::uint8_t> image, const std::string&, bool) {
                     card_rom_.assign(image.begin(), image.end());
                   }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock"));
    if (!start) {
      throw std::runtime_error("The clock's start must be a date and time from 1980 to 2079, as 1984-06-01 09:00:00.");
    }
    clock_start_ = *start;
    pixels_.assign(static_cast<std::size_t>(kWidth) * kHeight, kGlass);
    break_key_ = keyboard_.key_index("Key On/Break");

    add_power_buttons();
    bay_.attach(card_slot_);
    cassette_.add_buttons(controller_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    press_break(keyboard_.pressed(break_key_));
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_service_) {
        service();
      }
      if (on_ && !reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    std::fill(pixels_.begin(), pixels_.end(), kGlass);
    if (on_) {
      sub_.draw(pixels_.data() + kMargin * kWidth + kMargin, kWidth, kDark);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kShownHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("x07", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync_vector("card_ram", card_ram_);
      archive.sync("on", on_);
      archive.sync("break_held", break_held_);
      archive.sync("starting", starting_);
      archive.sync("mode", mode_);
      archive.sync("to_sub", to_sub_);
      archive.sync("count", count_);
      archive.sync("control", control_);
      archive.sync("mask", mask_);
      archive.sync("tick", tick_);
      archive.sync("tone", tone_);
      archive.sync("next_tick", next_tick_);
      archive.sync("next_service", next_service_);
      archive.sync("printed_bits", printed_bits_);
      archive.sync("plotting", plotting_);
      cpu_.sync_state(archive);
      sub_.sync_state(archive);
      serial_.sync_state(archive);
      speaker_.sync_state(archive);
      printer_.sync_state(archive);
      card_slot_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  // Port F4.
  static constexpr std::uint8_t kRelay = 0x01;
  static constexpr std::uint8_t kBuzzer = 0x02;
  static constexpr std::uint8_t kUse = 0x0C; // of the divider
  static constexpr std::uint8_t kForCassette = 0x08;
  static constexpr std::uint8_t kForSound = 0x0C;
  static constexpr std::uint8_t kPrinterData = 0x20;
  static constexpr std::uint8_t kDividerRuns = 0x40;
  // Port BB.
  static constexpr std::uint8_t kLetA = 0x08;
  static constexpr std::uint8_t kLetB = 0x04;

  static const Memory& chosen_memory(const SettingsValues& sync) {
    const std::string& chosen = sync.get_string("ram");
    const auto* memory =
        std::find_if(std::begin(kMemories), std::end(kMemories), [&](const Memory& one) { return chosen == one.id; });
    return memory == std::end(kMemories) ? kMemories[kDefaultMemory] : *memory;
  }

  // The known dump of the ROM has a byte too many.
  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id, std::size_t size) {
    auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (!image || image->size() < size) {
      throw std::runtime_error(std::string("The X-07 needs its firmware (") + id + "): see the firmware manager.");
    }
    image->resize(size);
    return std::move(*image);
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    offer<SaveRam>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  // The batteries out and in again: the memory and the clock start afresh.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(card_ram_.begin(), card_ram_.end(), std::uint8_t{0});
    sub_.power_on(clock_start_);
    reset_line();
  }

  void reset_line() override {
    on_ = true;
    starting_ = true;
    mode_ = 0;
    to_sub_ = 0;
    count_ = 0;
    control_ = 0;
    mask_ = 0;
    tick_ = false;
    tone_ = false;
    printed_bits_ = 0;
    plotting_ = false;
    next_tick_ = clock_;
    serial_.reset(clock_);
    cassette_.motor(false);
    sub_.main_reset();
    cpu_.ResetLine();
    update_interrupt();
  }

  void press_break(bool held) {
    if (held && !break_held_) {
      if (on_) {
        sub_.on_break();
      } else {
        reset_line();
      }
    }
    break_held_ = held;
  }

  void power_off() {
    on_ = false;
    control_ = 0;
    cassette_.motor(false);
  }

  // ---- time ----
  void service() {
    next_service_ = clock_ + kServiceCycles;
    polled_ = sub_.run_to(clock_, keyboard_) || polled_;
    serial_.run_to(clock_, cassette_.ear());
    if ((control_ & kUse) == kForCassette) {
      cassette_.output(serial_.output());
    }
    make_sound();
    update_interrupt();
  }

  [[nodiscard]] int divider() const { return (count_ & 0x0FFF) + 1; }

  // The divider gives an interrupt for every half wave, by which BASIC counts how long a note is. A key's click is the
  // T6834's.
  void make_sound() {
    constexpr int kClickHalfWave = kClockHz / 1200 / 2;
    const bool sounds = (control_ & (kUse | kDividerRuns)) == (kForSound | kDividerRuns);
    const bool clicks = !sounds && sub_.clicks(clock_);
    if (!sounds && !clicks) {
      next_tick_ = clock_;
      tone_ = false;
    } else if (clock_ >= next_tick_) {
      next_tick_ += sounds ? divider() * kCountCycles : kClickHalfWave;
      tone_ = !tone_;
      tick_ = tick_ || sounds;
    }
    const bool heard = clicks || (control_ & kBuzzer) != 0;
    speaker_.set_level(synth_, sound_time(), tone_ && heard);
  }

  // ---- interrupts ----
  // RST A is the T6834's and RST B the gate array's, each with its own address. RST C and INTR aren't used.
  void update_interrupt() {
    constexpr std::uint8_t kTicks = 0x20; // in port F0: the divider's interrupts are wanted
    constexpr std::uint16_t kAddressA = 0x3C;
    constexpr std::uint16_t kAddressB = 0x34;
    const bool a = sub_.has_byte() && (mask_ & kLetA) != 0;
    const bool b = (serial_.received() || (tick_ && (mode_ & kTicks) != 0)) && (mask_ & kLetB) != 0;
    cpu_.FlagI = a || b;
    cpu_.Regs[Cpu::IRQ_V] = a ? kAddressA : kAddressB;
  }

  // ---- memory ----
  [[nodiscard]] std::size_t internal_size() const { return static_cast<std::size_t>(memory_.internal_kb) * 1024; }
  [[nodiscard]] std::size_t card_size() const {
    constexpr std::size_t kRomCardRam = 4 * 1024; // an XP-140's own
    return card_rom_.empty() ? static_cast<std::size_t>(memory_.card_kb) * 1024 : kRomCardRam;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < internal_size()) {
      return ram_[address];
    }
    if (address < internal_size() + card_size()) {
      return card_ram_[address - internal_size()];
    }
    if (address >= kCardRomStart && address < kCardRomStart + card_rom_.size()) {
      return card_rom_[address - kCardRomStart];
    }
    return address >= kRomStart ? rom_[address - kRomStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < internal_size()) {
      ram_[address] = value;
    } else if (address < internal_size() + card_size()) {
      card_ram_[address - internal_size()] = value;
    }
  }

  // After a reset the first instruction comes from the T6834's side of the bus: JP C3C3, as a C3 is all that is read.
  [[nodiscard]] std::uint8_t fetch(std::uint16_t address) {
    constexpr std::uint8_t kJump = 0xC3;
    constexpr std::uint16_t kJumpSize = 3;
    starting_ = starting_ && address < kJumpSize;
    return starting_ ? kJump : peek(address);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) const {
    switch (port) {
    case 0xF0:
      return static_cast<std::uint8_t>(static_cast<std::uint8_t>(sub_.kind()) | (mode_ & 0x3F));
    case 0xF1:
      return sub_.byte();
    case 0xF2: {
      constexpr int kTakesByte = 0x02; // the T6834 always does
      constexpr int kTick = 0x04;
      constexpr int kNoExpansion = 0x20;
      constexpr int kPrinterReady = 0x80;
      return static_cast<std::uint8_t>((sub_.has_byte() ? 1 : 0) | kTakesByte | (tick_ ? kTick : 0) |
                                       (memory_.internal_kb == 8 ? kNoExpansion : 0) | kPrinterReady);
    }
    case 0xF3:
      return static_cast<std::uint8_t>(count_ >> 8);
    case 0xF4:
      return control_;
    case 0xF5:
      return 0;
    case 0xF6:
      return serial_.status();
    case 0xF7:
      return serial_.data();
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0xBB:
      mask_ = value;
      break;
    case 0xF0:
      mode_ = value;
      break;
    case 0xF1:
      to_sub_ = value;
      break;
    case 0xF2:
      count_ = static_cast<std::uint16_t>((count_ & 0xFF00) | value);
      set_serial_speed();
      break;
    case 0xF3:
      count_ = static_cast<std::uint16_t>((count_ & 0x00FF) | value << 8);
      set_serial_speed();
      break;
    case 0xF4:
      control_ = value;
      cassette_.motor((value & kRelay) != 0);
      set_serial_speed();
      break;
    case 0xF5:
      strobe(value);
      break;
    case 0xF6:
      serial_.write_command(value);
      break;
    case 0xF7:
      serial_.write_data(value);
      break;
    default:
      break;
    }
    update_interrupt();
  }

  void set_serial_speed() { serial_.set_speed(divider(), (control_ & kUse) == kForCassette); }

  void strobe(std::uint8_t value) {
    if ((value & 0x01) != 0) {
      sub_.taken();
    }
    if ((value & 0x02) != 0) {
      sub_.write(to_sub_);
      if (sub_.take_power_off()) {
        power_off();
      }
    }
    if ((value & 0x04) != 0) {
      serial_.taken();
    }
    if ((value & 0x08) != 0) {
      serial_.send();
    }
    if ((value & 0x10) != 0) {
      tick_ = false;
    }
    if ((value & 0x20) != 0) { // a bit for the printer, inverted, the lowest first
      printed_bits_ = static_cast<std::uint8_t>((printed_bits_ >> 1) | ((control_ & kPrinterData) != 0 ? 0 : 0x80));
    }
    if ((value & 0x40) != 0) {
      print(printed_bits_);
    }
  }

  // The X-710 plots in colour. DC2 starts its commands and DC1 its text, which is what is kept.
  void print(std::uint8_t character) {
    constexpr std::uint8_t kText = 0x11;
    constexpr std::uint8_t kCommands = 0x12;
    if (character == kText || character == kCommands) {
      plotting_ = character == kCommands;
    } else if (!plotting_ && character != 0) {
      printer_.data(character);
      printer_.strobe(true);
      printer_.strobe(false);
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"x07"}; }

  // What the battery keeps. A machine that has it starts as with its On key. The clock starts at the settings' date.
  [[nodiscard]] std::string save_ram_name() const override { return std::string("X-07-") + memory_.id + "K"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_);
    kept.insert(kept.end(), card_ram_.begin(), card_ram_.end());
    const auto sub = sub_.memory();
    kept.insert(kept.end(), sub.begin(), sub.end());
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    power_on();
    if (data.size() != ram_.size() + card_ram_.size() + sub_.memory().size()) {
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    std::copy_n(data.begin() + kRamSize, card_ram_.size(), card_ram_.begin());
    sub_.woken_with(data.subspan(ram_.size() + card_ram_.size()));
  }

  const Memory& memory_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_; // the T6834's
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(kRamSize, 0);
  std::vector<std::uint8_t> card_ram_ = std::vector<std::uint8_t>(kCardRamSize, 0);
  std::vector<std::uint8_t> card_rom_;
  std::vector<std::uint32_t> pixels_;
  Calendar clock_start_;

  Cpu cpu_;
  MatrixKeyboard keyboard_;
  x07::T6834 sub_;
  x07::SerialUnit serial_;
  ParallelPrinter printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  Cassette cassette_;
  ImageSlot card_slot_;
  SlotBay bay_;

  std::size_t break_key_ = 0;
  bool break_held_ = false;
  bool on_ = true;
  bool starting_ = true;
  std::uint8_t mode_ = 0;    // port F0
  std::uint8_t to_sub_ = 0;  // port F1
  std::uint16_t count_ = 0;  // ports F2 and F3
  std::uint8_t control_ = 0; // port F4
  std::uint8_t mask_ = 0;    // port BB
  bool tick_ = false;        // the divider came round
  bool tone_ = false;
  std::int64_t next_tick_ = 0;
  std::int64_t next_service_ = 0;
  std::uint8_t printed_bits_ = 0;
  bool plotting_ = false; // what the printer gets is commands

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->fetch(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  return machine_->read_port(static_cast<std::uint8_t>(port & 0xFF));
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(static_cast<std::uint8_t>(port & 0xFF), value);
}

class X07Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"x07", "Canon X-07", "The handheld BASIC computer, with 16K.", {{"ram", std::string("16")}}}};
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"x07",
                                "",
                                "Canon X-07",
                                "Canon X-07",
                                "Vitrine contributors",
                                "Canon's handheld computer, with Microsoft BASIC, a display of 20 by 4 characters, "
                                "battery-backed memory and a connector for a cassette recorder.",
                                "Canon",
                                1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"X07", "NSC800 (Z80), 3.84 MHz; T6834", "120x32 LCD, 20x4 characters", "one-bit buzzer", "8K to 24K",
         "Cassettes, ROM card"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "X07", {{"X07", "Canon X-07 (1983)"}});
      std::vector<SettingOption> memories;
      for (const auto& memory : kMemories) {
        memories.push_back({memory.id, memory.label});
      }
      schema.add_enum("ram", "Memory", "The RAM inside and on a card. A ROM card takes the memory card's place.",
                      kMemories[kDefaultMemory].id, std::move(memories));
      schema.add_string("clock", "Clock start",
                        "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS (1980 to 2079). It counts "
                        "emulated time from there, never the computer's, so a run repeats.",
                        "1984-06-01 09:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The buzzer.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"x07.rom", "The ROM of the X-07", true, {{"c53c22d33085ac7d5e490c5d8f41207729e5f08a", 20481, "X-07"}}},
        {"x07.font",
         "The X-07's characters, from its second processor",
         true,
         {{"b0c06315a2d5c940a8f288fb6a3428d738696e69", x07::kFontSize, "X-07 characters"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(x07::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<X07>(params); }
};

} // namespace

const emu::CoreFactory& x07_factory() {
  static const X07Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
