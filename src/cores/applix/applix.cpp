// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Applix 1616 (Applix Pty Ltd, Sydney, 1986): a 68000 at 7.5 MHz with 512K of RAM, a multitasking operating system
// in 128K of ROM, colour graphics, two channels of sound and a disk controller card with a Z80 of its own.
//
//   &000000  RAM: the board's 512K, or an expansion with the board's after it
//   &500000  ROM
//   &600000  palette (high bytes) and printer (low), sound, video and analogue latches, 128 bytes each
//   &700000  8530, input port, 6522 and 6845, 128 bytes each
//   &FFFFC0  the disk controller card
//
// Whatever nothing answers ends in a bus error after about 100 us, by which the ROM finds what is fitted. After a reset
// the ROM is everywhere until the first write.
//
// The connections are documented by MAME's driver (src/mame/applix/applix.cpp, BSD-3-Clause, Robbbert) and by Applix's
// manuals (psiphi.server101.com/applix), which the timing comes from. See docs/applix.md.

#include "cores/applix/applix.h"

#include "Moira.h"
#include "cores/applix/disk_card.h"
#include "cores/applix/keyboard_line.h"
#include "cores/applix/video.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z8530/z8530.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
namespace applix {

using namespace vitrine::emu;

constexpr int kClockHz = 7'500'000;
constexpr int kLineCycles = 120 * Video::kCyclesPerCharacter;
constexpr int kFrameCycles = 312 * kLineCycles;
constexpr int kEClock = 10; // the 68000's E, a tenth of its clock, which the 6522 runs on
constexpr int kERise = 6;   // it is low for six cycles, then high for four

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::uint32_t kMegabyte = 0x100000;
constexpr std::uint32_t kBoardRam = 0x80000;
constexpr std::uint32_t kRomStart = 0x500000;
constexpr std::uint32_t kLatches = 0x600000;
constexpr std::uint32_t kPeripherals = 0x700000;
constexpr std::uint32_t kPeripheralsEnd = 0x800000;
constexpr std::uint32_t kDiskCard = 0xFFFFC0;
constexpr std::uint32_t kDiskCardEnd = 0xFFFFE0;
constexpr int kBusErrorWait = kClockHz / 10'000;

// The analogue latch.
constexpr std::uint8_t kInputSelect = 0x07;
constexpr int kOutputShift = 4;
constexpr std::uint8_t kOutputsOff = 0x40;
constexpr std::uint8_t kTapeStopped = 0x80;
constexpr int kJoystickX = 7;
constexpr int kJoystickY = 6;

// The 6522's port A, all outputs but the first.
constexpr std::uint8_t kPrinterStrobe = 0x02; // low
constexpr std::uint8_t kTapeWriteOff = 0x04;  // the tape interrupt from the 6522's timer
constexpr std::uint8_t kWide = 0x08;
constexpr std::uint8_t kTapeReadOff = 0x10; // and from the tape's signal
constexpr std::uint8_t kTapeOutput = 0x20;  // low also clears the interrupt
constexpr std::uint8_t kKeyboardClock = 0x40;
constexpr std::uint8_t kKeyboardCounter = 0x80;
constexpr std::uint8_t kPrinterBusy = 0x01;

// Two rising edges closer than this are a 0, a cycle of 200 us; a 1 is one of 400 us.
constexpr std::int64_t kTapeShortest = kClockHz * 3LL / 10'000;

constexpr int kStickMost = 255;
constexpr int kStickMiddle = 128;

struct RomVersion {
  const char* id;
  const char* label;
  const char* even;
  const char* even_sha1;
  const char* odd;
  const char* odd_sha1;
  std::uint32_t size; // of each half
};
constexpr std::array<RomVersion, 6> kRoms = {{
    {"4.5a", "1616/OS 4.5a", "applix.45a.even", "5223833a357f90b147f25826c01713269fc1945f", "applix.45a.odd",
     "e0a38c8d0d38d84955c1de3f6a7d56ce06b063f6", 0x10000},
    {"4.4a", "1616/OS 4.4a", "applix.44a.even", "4df504bbf6fc5dad76c29e9657bfa556500420a6", "applix.44a.odd",
     "ff16fe9e2c99a1ffc855baf89278a97a2a2e881a", 0x10000},
    {"4.3a", "1616/OS 4.3a", "applix.43a.even", "c46f2a98470d2d09cf9f9eec0f4096ab762407b5", "applix.43a.odd",
     "42c4cc6e3e78b6a5320f9d9c858fc9f4e6220857", 0x10000},
    {"4.0c", "1616/OS 4.0c", "applix.40c.even", "e0f4eba0cb8d273ba681b9d2c6d4b1beff9ef325", "applix.40c.odd",
     "d7d329aa7fe9f4418de0cdf813b61e70243e0e77", 0x10000},
    {"3.0b", "1616/OS 3.0b", "applix.30b.even", "e0e7a1dd176c1cbed063df1c405821c261d48f3a", "applix.30b.odd",
     "3451b2cae87a9ccee5f579fd1d49cf52d9f97b83", 0x10000},
    {"2.4a", "1616/OS 2.4a", "applix.24a.even", "b32db6a06c8a3c544210ba9faba7c49497c504fb", "applix.24a.odd",
     "07111f46386494ed3f426c1e50308f0209587f06", 0x8000},
}};
constexpr const char* kCardFirmware = "applix.ssdcc";
constexpr const char* kCardSha1 = "fc27d92c34f231345a387b06670f36f8c1705856";

const RomVersion& version_of(std::string_view id) {
  const auto found = std::ranges::find_if(kRoms, [&](const RomVersion& rom) { return id == rom.id; });
  return found != kRoms.end() ? *found : kRoms.front();
}

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Applix 1616 needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<std::uint8_t> system_rom(const CoreCreateParams& params) {
  const RomVersion& version = version_of(params.sync_settings.get_string("rom"));
  const auto even = firmware_data(params, version.even, version.size);
  const auto odd = firmware_data(params, version.odd, version.size);
  std::vector<std::uint8_t> rom(even.size() + odd.size());
  for (std::size_t index = 0; index < even.size(); ++index) {
    rom[2 * index] = even[index];
    rom[2 * index + 1] = odd[index];
  }
  return rom;
}

std::vector<devices::TapeBlock> no_tape_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("not a tape recording: the Applix 1616 takes WAV and CSW files");
}

class Machine;
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}
  using Moira::sync;
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The board. Time is the 68000's clock: Moira reports each step of a bus cycle and the rest is brought up to it. The
// class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("Applix 1616", kClockHz, kFrameCycles), rom_(system_rom(params)), ram_(kBoardRam),
        expansion_(static_cast<std::size_t>(std::stoi(std::string(params.sync_settings.get_string("expansion")))) *
                   kMegabyte),
        card_(firmware_data(params, kCardFirmware, DiskCard::kRomSize)),
        keyboard_(controller_, ibmpc::KeyboardKind::kPc83, false), keyboard_line_(keyboard_),
        cassette_({}, no_tape_format, clock_, kClockHz) {
    stick_ = {controller_.add_axis("P1 X", {0, kStickMost, kStickMiddle}, "Joystick"),
              controller_.add_axis("P1 Y", {0, kStickMost, kStickMiddle}, "Joystick")};
    left_ = controller_.add_button("P1 Left", "Joystick");
    right_ = controller_.add_button("P1 Right", "Joystick");
    up_ = controller_.add_button("P1 Up", "Joystick");
    down_ = controller_.add_button("P1 Down", "Joystick");
    fire_ = {controller_.add_button("P1 Button 1", "Joystick"), controller_.add_button("P1 Button 2", "Joystick")};
    cassette_.add_buttons(controller_);
    add_power_buttons();

    card_.drives().attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    via_.set_shift_register(true);
    via_.set_external_shift_clock(true);

    add_domain(ram_domain_);
    if (!expansion_.empty()) {
      expansion_domain_.rebind(expansion_);
      add_domain(expansion_domain_);
    }
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(card_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveActivity>(card_.drives());
    offer<DiskInfo>(card_.drives());
    offer<DriveLight>(card_.drives());
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.update(input);
    cassette_.sample(input);
    sample_joystick(input);
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    catch_up_card();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    dac_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("applix", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("expansion", std::span(expansion_));
      archive.sync("rom_everywhere", rom_everywhere_);
      archive.sync("dac_latch", dac_latch_);
      archive.sync("analogue_latch", analogue_latch_);
      archive.sync("port_a", port_a_);
      archive.sync("square_wave", square_wave_);
      archive.sync("interrupt_level", interrupt_level_);
      archive.sync("tape_interrupt", tape_interrupt_);
      archive.sync("tape_bit", tape_bit_);
      archive.sync("tape_level", tape_level_);
      archive.sync("tape_edge", tape_edge_);
      archive.sync_array("stick", std::span(stick_values_));
      archive.sync("buttons", buttons_);
      archive.sync("next_character", next_character_);
      archive.sync("next_e_edge", next_e_edge_);
      archive.sync("e_rises", e_rises_);
      archive.sync("next_event", next_event_);
      via_.sync_state(archive);
      serial_.sync_state(archive);
      video_.sync_state(archive);
      card_.sync_state(archive);
      keyboard_line_.sync_state(archive);
      cassette_.sync_state(archive);
      printer_.sync_state(archive);
      dac_.sync_state(archive);
      tape_sound_.sync_state(archive);
    });
  }

  // ---- the bus ----

  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask;
    if (rom_everywhere_ || is_rom(address)) {
      return static_cast<std::uint16_t>((rom_byte(address & ~1u) << 8) | rom_byte(address | 1));
    }
    if (const std::uint8_t* memory = ram_at(address & ~1u)) {
      wait_for_ram(address);
      debug_.ram_access(address, false);
      return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
    }
    if (address >= kLatches && address < kPeripherals) {
      return 0xFFFF; // the latches are only written
    }
    if (address >= kPeripherals && address < kPeripheralsEnd) {
      wait_for_e();
      return static_cast<std::uint16_t>((read_peripheral(address, lanes) << 8) | read_inputs(address));
    }
    if (address >= kDiskCard && address < kDiskCardEnd) {
      return read_card(address, lanes);
    }
    bus_error(address);
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask;
    rom_everywhere_ = false;
    if (is_rom(address)) {
      return;
    }
    const auto high = static_cast<std::uint8_t>(value >> 8);
    const auto low = static_cast<std::uint8_t>(value & 0xFF);
    if (std::uint8_t* memory = ram_at(address & ~1u)) {
      wait_for_ram(address);
      debug_.ram_access(address, true);
      if ((lanes & 2) != 0) {
        memory[0] = high;
      }
      if ((lanes & 1) != 0) {
        memory[1] = low;
      }
      return;
    }
    if (address >= kLatches && address < kPeripherals) {
      write_latch(address, high, low, lanes);
      return;
    }
    if (address >= kPeripherals && address < kPeripheralsEnd) {
      wait_for_e();
      if ((lanes & 2) != 0) {
        write_peripheral(address, high);
      }
      return;
    }
    if (address >= kDiskCard && address < kDiskCardEnd) {
      constexpr std::uint32_t kCommandBit = 0x10;
      if ((lanes & 1) != 0 && (address & 0x0E) == 0) {
        catch_up_card();
        card_.give(low, (address & kCommandBit) != 0);
      }
      return;
    }
    bus_error(address);
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (rom_everywhere_ || is_rom(address)) {
      return rom_byte(address);
    }
    if (const std::uint8_t* memory = ram_at(address)) {
      return *memory;
    }
    if (address >= kPeripherals && address < kPeripheralsEnd && (address & 0x181) == 0x100) {
      return via_.peek(static_cast<int>(address >> 1) & 15);
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* memory = ram_at(address & kAddressMask)) {
      *memory = value;
    }
  }

  // Devices of the 6800's family, and interrupt acknowledges, end with the E clock.
  void wait_for_e() {
    constexpr int kLatest = 4;                      // to be in time for this cycle of it
    constexpr int kFirstPart = 2;                   // Moira calls this far into the bus cycle...
    constexpr int kLastPart = kEClock - kFirstPart; // ...and adds the rest
    const int phase = static_cast<int>(clock_ % kEClock);
    cpu_.sync(phase <= kLatest || phase == kLastPart ? kLastPart - phase : kEClock + kLastPart - phase);
  }

  void advance(int cycles) {
    advance_clock(cycles);
    while (clock_ >= next_event_) {
      if (next_event_ == next_character_) {
        video_.clock(ram_);
        next_character_ += Video::kCyclesPerCharacter;
      }
      if (next_event_ == next_e_edge_) {
        e_edge();
      }
      if (static_cast<std::uint64_t>(next_event_) >= serial_.next_event()) {
        serial_.advance(static_cast<std::uint64_t>(next_event_));
        update_interrupts();
      }
      // The 8530's next event is looked at with the 6522's, soon enough for a serial line.
      next_event_ = std::min(next_character_, next_e_edge_);
    }
  }

private:
  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(expansion_, std::uint8_t{0});
    video_.power_on();
    card_.power_on();
    reset_line();
  }

  void reset_line() override {
    rom_everywhere_ = true;
    port_a_ = 0xFF;
    dac_latch_ = 0;
    analogue_latch_ = kTapeStopped | kOutputsOff;
    tape_interrupt_ = false;
    square_wave_ = false;
    next_character_ = clock_ - clock_ % Video::kCyclesPerCharacter + Video::kCyclesPerCharacter;
    next_e_edge_ = clock_ - clock_ % kEClock + kEClock;
    e_rises_ = false;
    next_event_ = std::min(next_character_, next_e_edge_);
    via_.reset();
    serial_.reset(static_cast<std::uint64_t>(clock_));
    video_.reset();
    video_.set_wide(true);
    catch_up_card();
    card_.reset();
    keyboard_line_.reset(clock_ / kEClock);
    keyboard_line_.set_counting(true);
    cassette_.motor(false);
    interrupt_level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- memory ----

  [[nodiscard]] static bool is_rom(std::uint32_t address) { return address >= kRomStart && address < kLatches; }
  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t address) const { return rom_[address % rom_.size()]; }

  // The board's RAM has a megabyte to itself, after the expansion's, and is in it twice.
  [[nodiscard]] const std::uint8_t* ram_at(std::uint32_t address) const {
    if (address < expansion_.size()) {
      return &expansion_[address];
    }
    const std::uint32_t offset = address - static_cast<std::uint32_t>(expansion_.size());
    return offset < kMegabyte ? &ram_[offset % kBoardRam] : nullptr;
  }
  [[nodiscard]] std::uint8_t* ram_at(std::uint32_t address) {
    return const_cast<std::uint8_t*>(std::as_const(*this).ram_at(address));
  }

  // The picture has the board's RAM for the first half of every four cycles; the processor's bus cycles keep to that.
  void wait_for_ram(std::uint32_t address) {
    constexpr int kSlot = 4;
    constexpr int kInSlot = 2; // where Moira calls
    if (address >= expansion_.size()) {
      const int wait = static_cast<int>((kInSlot - clock_) & (kSlot - 1));
      if (wait != 0) {
        cpu_.sync(wait);
      }
    }
  }

  [[noreturn]] void bus_error(std::uint32_t address) {
    cpu_.sync(kBusErrorWait);
    throw BusError(address);
  }

  // ---- the latches ----

  void write_latch(std::uint32_t address, std::uint8_t high, std::uint8_t low, int lanes) {
    const int latch = static_cast<int>(address >> 7) & 3;
    if (latch == 0 && (lanes & 2) != 0) {
      video_.set_palette(address >> 5 & 3, high);
    }
    if ((lanes & 1) == 0) {
      return;
    }
    switch (latch) {
    case 0:
      printer_.data(low);
      break;
    case 1:
      dac_latch_ = low;
      update_sound();
      break;
    case 2:
      video_.set_latch(low);
      break;
    default:
      analogue_latch_ = low;
      cassette_.motor((low & kTapeStopped) == 0);
      update_sound();
      break;
    }
  }

  // The converter's output goes to one of four channels, which hold their level when it goes to another: the two
  // loudspeakers, and two at the user port that nothing is connected to.
  void update_sound() {
    if ((analogue_latch_ & kOutputsOff) != 0) {
      return;
    }
    switch (analogue_latch_ >> kOutputShift & 3) {
    case 0:
      dac_.set_right(synth_, sound_time(), dac_latch_);
      break;
    case 1:
      dac_.set_left(synth_, sound_time(), dac_latch_);
      break;
    default:
      break;
    }
  }

  // ---- the peripherals ----

  std::uint8_t read_peripheral(std::uint32_t address, int lanes) {
    if ((lanes & 2) == 0) {
      return 0xFF;
    }
    switch (address >> 7 & 3) {
    case 0: {
      const int channel = (address & 4) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      const auto now = static_cast<std::uint64_t>(clock_);
      const std::uint8_t value =
          (address & 2) != 0 ? serial_.read_data(channel, now) : serial_.read_control(channel, now);
      update_interrupts();
      return value;
    }
    case 2: {
      constexpr int kShiftRegister = 10;
      const int index = static_cast<int>(address >> 1) & 15;
      if (index == kShiftRegister) {
        polled_ = true;
      }
      const std::uint8_t value = via_.read(index);
      update_interrupts();
      return value;
    }
    case 3:
      return (address & 2) != 0 ? video_.read_register() : 0xFF;
    default:
      return 0xFF;
    }
  }

  void write_peripheral(std::uint32_t address, std::uint8_t value) {
    switch (address >> 7 & 3) {
    case 0: {
      const int channel = (address & 4) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      const auto now = static_cast<std::uint64_t>(clock_);
      if ((address & 2) != 0) {
        serial_.write_data(channel, value, now);
      } else {
        serial_.write_control(channel, value, now);
      }
      update_interrupts();
      break;
    }
    case 2:
      via_.write(static_cast<int>(address >> 1) & 15, value);
      update_port_a();
      update_interrupts();
      break;
    case 3:
      if ((address & 2) != 0) {
        video_.write_register(value);
      } else {
        video_.select_register(value);
      }
      break;
    default:
      break;
    }
  }

  // The input port, on the low half of the bus.
  [[nodiscard]] std::uint8_t read_inputs(std::uint32_t address) {
    if ((address >> 7 & 3) != 1) {
      return 0xFF;
    }
    constexpr std::uint8_t kConverterAbove = 0x01; // the converter's output is above the chosen input
    constexpr std::uint8_t kTapeBit = 0x02;
    constexpr std::uint8_t kSwitches = 0x80; // the last off: no test at power on
    const int input = analogue_latch_ & kInputSelect;
    int level = kStickMiddle;
    if (input == kJoystickX) {
      level = stick_values_[0];
    } else if (input == kJoystickY) {
      level = stick_values_[1];
    }
    polled_ = true;
    return static_cast<std::uint8_t>((dac_latch_ > level ? kConverterAbove : 0) | (tape_bit_ ? kTapeBit : 0) |
                                     buttons_ | kSwitches);
  }

  void sample_joystick(const InputFrame& input) {
    constexpr int kButtonShift = 2;
    stick_values_[0] = static_cast<std::uint8_t>(std::clamp<int>(input.axis(stick_[0]), 0, kStickMost));
    stick_values_[1] = static_cast<std::uint8_t>(std::clamp<int>(input.axis(stick_[1]), 0, kStickMost));
    if (input.pressed(left_) != input.pressed(right_)) {
      stick_values_[0] = input.pressed(left_) ? std::uint8_t{0} : std::uint8_t{kStickMost};
    }
    if (input.pressed(up_) != input.pressed(down_)) {
      stick_values_[1] = input.pressed(up_) ? std::uint8_t{0} : std::uint8_t{kStickMost};
    }
    // A pressed button connects its line to ground.
    const int open = (input.pressed(fire_[0]) ? 0 : 1) | (input.pressed(fire_[1]) ? 0 : 2);
    buttons_ = static_cast<std::uint8_t>(open << kButtonShift);
  }

  // The E clock's two edges.
  void e_edge() {
    if (e_rises_) {
      via_.phi2_leading();
      refresh_via_inputs();
      watch_square_wave();
      next_e_edge_ += kEClock - kERise;
    } else {
      refresh_via_inputs();
      via_.phi2_trailing();
      watch_square_wave();
      keyboard_line_.step(next_e_edge_ / kEClock);
      if (cassette_.playing()) {
        read_tape();
      }
      next_e_edge_ += kERise;
    }
    e_rises_ = !e_rises_;
    update_interrupts();
  }

  void refresh_via_inputs() {
    via_.a.c1 = 1; // the printer's acknowledge
    via_.a.c2 = video_.vsync() ? 1 : 0;
    via_.b.c1 = keyboard_line_.cb1() ? 1 : 0;
    if (!keyboard_line_.cb2()) {
      via_.b.c2 = 0;
    }
    via_.a.p = static_cast<std::uint8_t>(via_.a.p & (~kPrinterBusy | via_.a.ddr)); // it is never busy
  }

  void update_port_a() {
    const auto port = static_cast<std::uint8_t>(~via_.a.ddr | (via_.a.or_ & via_.a.ddr));
    const auto changed = static_cast<std::uint8_t>(port ^ port_a_);
    if (changed == 0) {
      return;
    }
    port_a_ = port;
    video_.set_wide((port & kWide) != 0);
    printer_.strobe((port & kPrinterStrobe) == 0);
    if ((changed & kKeyboardClock) != 0) {
      keyboard_line_.set_clock((port & kKeyboardClock) != 0, clock_ / kEClock);
    }
    if ((changed & kKeyboardCounter) != 0) {
      keyboard_line_.set_counting((port & kKeyboardCounter) != 0);
    }
    if ((changed & kTapeOutput) != 0) {
      const bool level = (port & kTapeOutput) != 0;
      cassette_.output(level);
      tape_sound_.set_level(synth_, sound_time(), level);
    }
    // Each of the two interrupts is held off, or cleared, by its own line.
    const bool reading = (port & kTapeReadOff) == 0 && (port & kTapeOutput) != 0;
    const bool writing = (port & kTapeWriteOff) == 0;
    if (!reading && !writing) {
      tape_interrupt_ = false;
    }
  }

  // The 6522's first timer makes a square wave on PB7, whose rises interrupt while a tape is written or a waveform
  // played.
  void watch_square_wave() {
    const bool level = via_.pb7();
    if (level && !square_wave_ && (port_a_ & kTapeWriteOff) == 0) {
      tape_interrupt_ = true;
    }
    square_wave_ = level;
  }

  // The tape's signal, squared: at each rise the time since the last one makes a bit.
  void read_tape() {
    const bool level = cassette_.ear();
    if (level && !tape_level_) {
      tape_bit_ = clock_ - tape_edge_ > kTapeShortest;
      tape_edge_ = clock_;
      if ((port_a_ & kTapeReadOff) == 0 && (port_a_ & kTapeOutput) != 0) {
        tape_interrupt_ = true;
      }
    }
    tape_level_ = level;
  }

  void update_interrupts() {
    constexpr int kTapeLevel = 4;
    constexpr int kSerialLevel = 3;
    constexpr int kViaLevel = 2;
    int level = 0;
    if (tape_interrupt_) {
      level = kTapeLevel;
    } else if (serial_.irq()) {
      level = kSerialLevel;
    } else if (via_.irq()) {
      level = kViaLevel;
    }
    if (level != interrupt_level_) {
      interrupt_level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- the disk controller card ----

  void catch_up_card() {
    // 8 MHz against 7.5
    card_.catch_up(clock_ * 16 / 15);
  }

  std::uint16_t read_card(std::uint32_t address, int lanes) {
    constexpr std::uint16_t kFlag = 0x80;
    catch_up_card();
    switch (address & 0x1E) {
    case 0x00:
      return (lanes & 1) != 0 ? card_.take_data() : card_.peek_data();
    case 0x08:
      return card_.data_ready() ? kFlag : std::uint16_t{0};
    case 0x0A:
      return card_.can_give() ? kFlag : std::uint16_t{0};
    case 0x0C:
      return card_.data_is_status() ? kFlag : std::uint16_t{0};
    default:
      return 0xFFFF;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.keyboard_layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return keyboard_.keyboard_style(); }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> expansion_;
  Processor cpu_{*this};
  devices::Via6522 via_;
  devices::Z8530 serial_{
      devices::Z8530::Clocks{.machine = kClockHz, .scale = 1, .pclk = kClockHz / 2, .rtxc = kClockHz / 2}};
  Video video_;
  DiskCard card_;
  ibmpc::Keyboard keyboard_;
  KeyboardLine keyboard_line_;
  Cassette cassette_;
  ParallelPrinter printer_;
  devices::Dac8 dac_{"applix"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  SlotBay bay_;

  std::array<std::size_t, 2> stick_{};
  std::array<std::size_t, 2> fire_{};
  std::size_t left_ = 0;
  std::size_t right_ = 0;
  std::size_t up_ = 0;
  std::size_t down_ = 0;
  std::array<std::uint8_t, 2> stick_values_{kStickMiddle, kStickMiddle};
  std::uint8_t buttons_ = 0;

  bool rom_everywhere_ = true;
  std::uint8_t dac_latch_ = 0;
  std::uint8_t analogue_latch_ = 0;
  std::uint8_t port_a_ = 0xFF;
  bool square_wave_ = false;
  bool tape_interrupt_ = false;
  bool tape_bit_ = false;
  bool tape_level_ = false;
  std::int64_t tape_edge_ = 0;
  int interrupt_level_ = 0;
  std::int64_t next_character_ = 0;
  std::int64_t next_e_edge_ = 0;
  bool e_rises_ = false;
  std::int64_t next_event_ = 0;

  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain expansion_domain_{"Expansion RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain card_domain_{"Disk card RAM", card_.ram()};
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t /*level*/, std::uint8_t* /*vector*/) const {
  board(*this).wait_for_e();
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class ApplixFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"applix",
                                "",
                                "Applix 1616",
                                "Applix 1616",
                                "Vitrine contributors",
                                "The Australian 68000 computer sold as a kit: a multitasking system in ROM, colour "
                                "graphics, sampled sound and a disk card with its own Z80.",
                                "Applix",
                                1986};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68000, 7.5 MHz; Zilog Z80H, 8 MHz (disks)", "Motorola 6845, 320x200 or 640x200, 16 colours",
         "8-bit converter, stereo", "512K to 4.5M", "3.5\" disks, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine there was.", "1616", {{"1616", "Applix 1616"}});
      std::vector<SettingOption> options;
      for (const RomVersion& rom : kRoms) {
        options.push_back({rom.id, rom.label});
      }
      schema.add_enum("rom", "System ROM", "The version of 1616/OS.", kRoms.front().id, std::move(options));
      schema.add_enum("expansion", "Memory expansion", "The RAM on a card, before the board's own 512K.", "0",
                      {{"0", "None"}, {"1", "1M"}, {"2", "2M"}, {"4", "4M"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The two loudspeakers.", 100, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& rom : kRoms) {
        const std::string label = std::string("Applix ") + rom.label;
        const bool required = list.empty();
        list.push_back({rom.even, label + ", even bytes", required, {{rom.even_sha1, rom.size, label}}});
        list.push_back({rom.odd, label + ", odd bytes", required, {{rom.odd_sha1, rom.size, label}}});
      }
      const char* card = "Applix disk controller card 2.2";
      list.push_back({kCardFirmware, card, true, {{kCardSha1, DiskCard::kRomSize, card}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const ibmpc::Key& key : ibmpc::keyboard_keys(ibmpc::KeyboardKind::kPc83).keys) {
      if (key.code != 0 && key.host[0] != '\0') {
        bindings.emplace(ibmpc::key_control(key), key.host);
      }
    }
    return bindings;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace applix

const emu::CoreFactory& applix_factory() {
  static const applix::ApplixFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
