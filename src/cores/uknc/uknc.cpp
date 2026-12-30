// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468
//               emulator/emubase/Board.cpp and Memory.cpp (the memory maps, the registers and what they do)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The UKNC, Elektronika MS 0511 (УКНЦ, Электроника МС 0511, 1987), the Soviet school computer with two processors. Both
// are 1801VM2s, PDP-11s on a chip. The central one has the programs to itself; the peripheral one has the ROM, the
// picture, the keyboard, the disks, the tape and the sound, and does what the central one asks for over five channels.
//
// Three planes of 64K hold everything:
//   plane 0      the peripheral processor's RAM below 100000, and a third of the picture above
//   planes 1, 2  the central processor's RAM, as the even and the odd bytes of its words, and the rest of the picture
//
//   the central processor        000000 RAM; 160000 RAM in the HALT mode, and device registers in the USER mode
//   the peripheral processor     000000 RAM; 100000 a cartridge, ROM or RAM; 120000 ROM or RAM; 177000 device registers

#include "cores/uknc/uknc.h"

#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pdp11_debug.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/vp128_station.h"
#include "cores/uknc/channels.h"
#include "cores/uknc/display.h"
#include "cores/uknc/keyboard.h"
#include "cores/uknc/timer.h"
#include "devices/cpu/k1801vm2/k1801vm2.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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
using uknc::ChannelEnd;
using uknc::Channels;
using uknc::Display;

// Time is counted in 1/400 MHz, in which the clocks of both processors are whole numbers.
constexpr int kClockHz = 400'000'000;
constexpr int kCentralHalfClock = 25;    // 8 MHz
constexpr int kPeripheralHalfClock = 32; // 6.25 MHz
constexpr int kLineClocks = kClockHz / 15625;
constexpr int kLinesPerFrame = 312;
constexpr int kFrameClocks = kLineClocks * kLinesPerFrame;
constexpr int kTick = kClockHz / 500'000; // the timer's, 2 us
constexpr int kDeviceClock = 50;          // the disks and the tape are timed at 8 MHz
constexpr int kDeviceHz = kClockHz / kDeviceClock;

// 640 dots at 12.5 MHz fill the part of the line that a monitor shows, whose square dots would be at 7.375 MHz.
constexpr int kVirtualWidth = 378;

constexpr std::size_t kPlane = 0x10000;
constexpr std::size_t kRomSize = 0x7E00; // up to the registers
constexpr std::size_t kCartridgeSize = 0x6000;
constexpr std::size_t kWindow = 0x2000;
constexpr std::uint16_t kRomBase = 0100000;
constexpr std::uint16_t kCentralRegisters = 0160000;
constexpr std::uint16_t kPeripheralRegisters = 0177000;

// How long the peripheral processor's bus cycles are, in half clocks. Its RAM was measured (docs/uknc.md); the ROM's
// are an estimate, less than the RAM's because the picture doesn't take turns with it.
constexpr int kRamRead = 40;
constexpr int kRamWrite = 36;
constexpr int kRomRead = 24;

// 177054, the peripheral processor's map.
constexpr std::uint16_t kMapStart = 01401;
constexpr std::uint16_t kMapBits = 01777;
constexpr std::uint16_t kRomInWindow = 0001;
constexpr std::uint16_t kCartridgeBank = 0006;
constexpr std::uint16_t kSecondCartridge = 0010;
constexpr std::uint16_t kRamInWindow = 0020; // and the next three bits for the windows above
constexpr std::uint16_t kPeripheralEventOff = 0400;
constexpr std::uint16_t kCentralEventOff = 01000;

// 177716, the peripheral processor's system register.
constexpr std::uint16_t kTapeIn = 0000001;
constexpr std::uint16_t kTapeOut = 0000002;
constexpr std::uint16_t kTapeWatched = 0000004;
constexpr std::uint16_t kCentralHalt = 0000020;
constexpr std::uint16_t kCentralHeld = 0000040; // its DCLO
constexpr std::uint16_t kSoundOn = 0000200;
constexpr std::uint16_t kCentralPower = 0100000; // its ACLO, released
constexpr std::uint16_t kSystemBits = 0137676;
constexpr std::uint16_t kSystemAfterPower = 0077717;
constexpr std::uint16_t kSystemAfterReset = 0117461;

// The bits of the timer's count that 177716's bits 12 to 8 let into the speaker.
struct Tone {
  std::uint16_t enable;
  std::uint16_t count;
};
constexpr std::array<Tone, 5> kTones = {
    {{0x1000, 1 << 3}, {0x0800, 1 << 6}, {0x0400, 1 << 7}, {0x0200, 1 << 8}, {0x0100, 1 << 10}}};

constexpr const char* kFirmware = "uknc.rom";

// A serial port with nothing connected: what it sends goes nowhere, or comes back if the program asks for that.
class SerialPort {
public:
  SerialPort(uknc::VectorRequests& requests, std::size_t number, std::uint16_t vector, std::int64_t byte_time)
      : requests_(requests), number_(number), vector_(vector), byte_time_(byte_time) {}

  void reset() {
    receiver_ = 0;
    sender_ = kReady;
    sent_at_ = 0;
  }
  void catch_up(std::int64_t now) {
    if (sent_at_ == 0 || now < sent_at_) {
      return;
    }
    sent_at_ = 0;
    sender_ |= kReady;
    if ((sender_ & kEnable) != 0) {
      requests_.raise(number_ + 1, static_cast<std::uint16_t>(vector_ + 4));
    }
    if ((sender_ & kLoopBack) != 0) {
      receiver_ = static_cast<std::uint16_t>(receiver_ | ((receiver_ & kReady) != 0 ? kOverrun : 0) | kReady);
      received_ = sending_;
      if ((receiver_ & kEnable) != 0) {
        requests_.raise(number_, vector_);
      }
    }
  }
  [[nodiscard]] std::uint16_t peek(int offset) const {
    switch (offset) {
    case 0:
      return receiver_;
    case 2:
      return received_;
    case 4:
      return sender_;
    default:
      return vector_;
    }
  }
  std::uint16_t read(int offset) {
    const std::uint16_t value = peek(offset);
    if (offset == 2) {
      receiver_ = static_cast<std::uint16_t>(receiver_ & ~(kReady | kOverrun));
    }
    return value;
  }
  void write(int offset, std::uint16_t value, std::int64_t now) {
    switch (offset) {
    case 0:
      enable(receiver_, value, kEnable, 0);
      break;
    case 4:
      enable(sender_, value, kEnable | kLoopBack | kBreak, 1);
      break;
    case 6:
      sending_ = static_cast<std::uint8_t>(value & 0xFF);
      sender_ = static_cast<std::uint16_t>(sender_ & ~kReady);
      sent_at_ = now + byte_time_;
      break;
    default:
      break;
    }
  }
  void sync_state(StateArchive& archive) {
    archive.section("serial", 1, [&] {
      archive.sync("receiver", receiver_);
      archive.sync("received", received_);
      archive.sync("sender", sender_);
      archive.sync("sending", sending_);
      archive.sync("sent_at", sent_at_);
    });
  }

private:
  static constexpr std::uint16_t kBreak = 0001;
  static constexpr std::uint16_t kLoopBack = 0004;
  static constexpr std::uint16_t kEnable = 0100;
  static constexpr std::uint16_t kReady = 0200;
  static constexpr std::uint16_t kOverrun = 0010000;

  void enable(std::uint16_t& status, std::uint16_t value, int bits, std::size_t end) {
    if ((status & (kReady | kEnable)) == kReady && (value & kEnable) != 0) {
      requests_.raise(number_ + end, static_cast<std::uint16_t>(vector_ + 4 * end));
    }
    status = static_cast<std::uint16_t>((status & ~bits) | (value & bits));
  }

  uknc::VectorRequests& requests_;
  std::size_t number_; // the receiver's; the sender's is the next
  std::uint16_t vector_;
  std::int64_t byte_time_;
  std::uint16_t receiver_ = 0;
  std::uint16_t sender_ = kReady;
  std::uint8_t received_ = 0;
  std::uint8_t sending_ = 0;
  std::int64_t sent_at_ = 0; // when the byte will have gone, or 0
};

// A processor's address space as a memory domain.
class SpaceDomain final : public MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;
  using Poke = std::function<void(std::uint16_t, std::uint8_t)>;

  SpaceDomain(const char* name, Peek peek, Poke poke) : name_(name), peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return kPlane; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint16_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override { poke_(static_cast<std::uint16_t>(address), value); }

private:
  const char* name_;
  Peek peek_;
  Poke poke_;
};

class Uknc final : public MachineBase, private OnScreenKeyboard {
  // The two processors' sides of the machine.
  struct CentralBus {
    static constexpr std::uint16_t kSelect = 0160000;
    Uknc& machine;

    bool read_word(std::uint16_t address, bool halt, std::uint16_t& value) {
      return machine.central_read(address, halt, value);
    }
    bool write_word(std::uint16_t address, bool halt, std::uint16_t value) {
      return machine.central_write(address, halt, value, Lanes::Both);
    }
    bool write_byte(std::uint16_t address, bool halt, std::uint8_t value) {
      const bool odd = (address & 1) != 0;
      return machine.central_write(static_cast<std::uint16_t>(address & 0xFFFE), halt,
                                   static_cast<std::uint16_t>(odd ? value << 8 : value),
                                   odd ? Lanes::High : Lanes::Low);
    }
    [[nodiscard]] int bus_time(std::uint16_t /*address*/, bool /*halt*/, devices::K1801Vm2Cycle /*cycle*/) const {
      return 0;
    }
    [[nodiscard]] std::uint8_t interrupt_requests() const { return machine.central_requests(); }
    std::uint16_t take_interrupt(devices::K1801Vm2Request request) { return machine.central_take(request); }
    void bus_reset() { machine.central_reset(); }
    void instruction(std::uint16_t pc) { machine.central_debug_.instruction(pc); }
  };
  struct PeripheralBus {
    static constexpr std::uint16_t kSelect = 0160000;
    Uknc& machine;

    bool read_word(std::uint16_t address, bool /*halt*/, std::uint16_t& value) {
      return machine.peripheral_read(address, value);
    }
    bool write_word(std::uint16_t address, bool /*halt*/, std::uint16_t value) {
      return machine.peripheral_write(address, value, Lanes::Both);
    }
    bool write_byte(std::uint16_t address, bool /*halt*/, std::uint8_t value) {
      const bool odd = (address & 1) != 0;
      return machine.peripheral_write(static_cast<std::uint16_t>(address & 0xFFFE),
                                      static_cast<std::uint16_t>(odd ? value << 8 : value),
                                      odd ? Lanes::High : Lanes::Low);
    }
    [[nodiscard]] int bus_time(std::uint16_t address, bool /*halt*/, devices::K1801Vm2Cycle cycle) const {
      if (machine.place_of(address).store != Store::Ram) {
        return kRomRead;
      }
      return cycle == devices::K1801Vm2Cycle::Read ? kRamRead : kRamWrite;
    }
    [[nodiscard]] std::uint8_t interrupt_requests() const { return machine.peripheral_requests(); }
    std::uint16_t take_interrupt(devices::K1801Vm2Request request) { return machine.peripheral_take(request); }
    void bus_reset() { machine.peripheral_reset(); }
    void instruction(std::uint16_t pc) { machine.peripheral_debug_.instruction(pc); }
  };
  using CentralProcessor = devices::K1801Vm2<CentralBus>;
  using PeripheralProcessor = devices::K1801Vm2<PeripheralBus>;

public:
  explicit Uknc(const CoreCreateParams& params)
      : MachineBase("UKNC", kClockHz, kFrameClocks), central_(central_bus_), peripheral_(peripheral_bus_),
        disks_("uknc_disks", devices::K1801Vp128::Wiring::Decoded,
               {"Disk drive 0", "Disk drive 1", "Disk drive 2", "Disk drive 3"}, {"dsk", "img"}, kDeviceHz),
        keyboard_(controller_), cassette_({}, no_format, device_clock_, kDeviceHz),
        cartridge_slots_{cartridge_slot(0), cartridge_slot(1)},
        central_debug_(central_, "1801VM2", [this](std::uint16_t address) { return central_peek(address); }),
        peripheral_debug_(peripheral_, "1801VM2", [this](std::uint16_t address) { return peripheral_peek(address); }),
        central_space_(
            "System Bus", [this](std::uint16_t address) { return central_peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { central_poke(address, value); }),
        peripheral_space_(
            "Peripheral Bus", [this](std::uint16_t address) { return peripheral_peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { peripheral_poke(address, value); }) {
    auto rom = params.firmware ? params.firmware(kFirmware) : std::nullopt;
    if (!rom || rom->size() < kRomSize) {
      throw std::runtime_error("The UKNC needs its firmware (UKNC ROM): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    rom_.resize(kRomSize);

    cassette_.add_buttons(controller_);
    add_power_buttons();
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    for (ImageSlot& slot : cartridge_slots_) {
      bay_.attach(slot);
    }

    plane0_domain_.rebind(std::span<std::uint8_t>(plane0_));
    planes12_domain_.rebind(std::span<std::uint8_t>(planes12_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(planes12_domain_);
    add_domain(plane0_domain_);
    add_domain(central_space_);
    add_domain(peripheral_space_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(light_);
    if (params.settings.get_string("debugger") == "peripheral") {
      offer_debugger(peripheral_debug_);
    } else {
      offer_debugger(central_debug_);
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    line_ = 0;
    for (;;) {
      const std::int64_t central_time = central_.time() * kCentralHalfClock;
      const std::int64_t peripheral_time = peripheral_.time() * kPeripheralHalfClock;
      const bool central_next = central_runs_ && central_time < peripheral_time;
      const std::int64_t time = central_next ? central_time : peripheral_time;
      catch_up(time);
      if (frame_cycle_ >= frame_cycles_) {
        break;
      }
      if (reset_held_) {
        peripheral_.skip(kIdleHalfClocks);
      } else if (central_next) {
        central_.step();
      } else {
        peripheral_.step();
      }
    }
    disks_.controller().catch_up(device_clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), Display::kWidth, Display::kShown, Display::kWidth, kVirtualWidth, Display::kShown, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    colour_ = settings.get_string("monitor") == "colour";
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("uknc", 1, [&] {
      archive.sync_array("plane0", std::span(plane0_));
      archive.sync_array("planes12", std::span(planes12_));
      archive.sync("device_clock", device_clock_);
      archive.sync("next_tick", next_tick_);
      archive.sync("map", map_);
      archive.sync("system", system_);
      archive.sync("central_runs", central_runs_);
      archive.sync("central_event", central_event_);
      archive.sync("central_power_fails", central_power_fails_);
      archive.sync("peripheral_event", peripheral_event_);
      archive.sync("central_plane_address", central_plane_address_);
      archive.sync("trap_control", trap_control_);
      archive.sync("trap_address", trap_address_);
      archive.sync("plane_address", plane_address_);
      archive.sync("plane0_data", plane0_data_);
      archive.sync("planes12_data", planes12_data_);
      archive.sync("pen", pen_);
      archive.sync("paper_low", paper_low_);
      archive.sync("paper_high", paper_high_);
      archive.sync("plane_mask", plane_mask_);
      archive.sync("printer_data", printer_data_);
      archive.sync("printer_control", printer_control_);
      central_requests_.sync_state(archive, "central_requests");
      peripheral_requests_.sync_state(archive, "peripheral_requests");
      channels_.sync_state(archive);
      timer_.sync_state(archive);
      display_.sync_state(archive);
      network_.sync_state(archive);
      serial_.sync_state(archive);
      central_.sync_state(archive);
      peripheral_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      disks_.sync_state(archive);
      for (ImageSlot& slot : cartridge_slots_) {
        slot.sync_state(archive);
      }
    });
  }

private:
  static constexpr std::size_t kCartridges = 2;
  static constexpr int kIdleHalfClocks = 64;

  // Which bytes of a word a write is for; the others are zero.
  enum class Lanes : std::uint8_t { Both, Low, High };
  enum class Store : std::uint8_t { Nothing, Ram, Rom, Registers };
  struct Place {
    Store store = Store::Nothing;
    const std::uint8_t* rom = nullptr; // the even byte of a word in ROM
  };

  class Light final : public DriveLight {
  public:
    Light(const DriveLight& tape, const DriveLight& disks) : tape_(tape), disks_(disks) {}
    [[nodiscard]] bool light_on() const override { return disks_.light_on() || tape_.light_on(); }
    [[nodiscard]] std::string light_label() const override {
      return disks_.light_on() ? disks_.light_label() : tape_.light_label();
    }

  private:
    const DriveLight& tape_;
    const DriveLight& disks_;
  };

  static std::vector<devices::TapeBlock> no_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
    throw std::runtime_error("not a tape image");
  }

  ImageSlot cartridge_slot(std::size_t number) {
    const std::string text = std::to_string(number + 1);
    return ImageSlot(
        {"cartridge" + text, "Cartridge slot " + text, {"bin", "rom"}, false},
        [](std::span<const std::uint8_t> image, const std::string&) {
          if (image.size() != kCartridgeSize) {
            throw std::runtime_error("a UKNC cartridge has 24K");
          }
        },
        [this, number](std::span<const std::uint8_t> image, const std::string&, bool restored) {
          cartridges_[number].assign(image.begin(), image.end());
          if (!restored) {
            power_on();
          }
        });
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(plane0_.begin(), plane0_.end(), std::uint8_t{0});
    std::fill(planes12_.begin(), planes12_.end(), std::uint8_t{0});
    system_ = 0;
    central_plane_address_ = 0;
    trap_address_ = 0;
    plane_address_ = 0;
    plane0_data_ = 0;
    planes12_data_ = 0;
    pen_ = 0;
    paper_low_ = 0;
    paper_high_ = 0;
    plane_mask_ = 0;
    central_.power_on();
    peripheral_.power_on();
    reset_line();
  }
  // The peripheral processor starts, and lets the central one go when it is ready.
  void reset_line() override {
    central_runs_ = false;
    hold_central();
    peripheral_requests_.clear();
    peripheral_event_ = false;
    system_ = static_cast<std::uint16_t>(system_ & kSystemAfterPower);
    map_ = kMapStart;
    timer_.reset();
    keyboard_.reset();
    printer_data_ = 0xFF;
    printer_control_ = 0;
    channels_.reset_by_peripheral();
    update_speaker(clock_);
    disks_.controller().bus_reset(device_clock_);
    peripheral_.restart();
  }

  // ---- time ----
  // Everything that happens by itself up to `time`.
  void catch_up(std::int64_t time) {
    if (time > clock_) {
      advance_clock(static_cast<int>(time - clock_));
    }
    while (line_ < kLinesPerFrame && line_ * kLineClocks <= frame_cycle_) {
      begin_line();
    }
    while (next_tick_ <= clock_) {
      device_clock_ = next_tick_ / kDeviceClock;
      if (timer_.tick(peripheral_requests_)) {
        update_speaker(next_tick_);
      }
      if ((system_ & kTapeWatched) != 0 && cassette_.playing()) {
        watch_tape();
      }
      next_tick_ += kTick;
    }
    device_clock_ = clock_ / kDeviceClock;
    serial_.catch_up(clock_);
    network_.catch_up(clock_);
  }

  void begin_line() {
    if (line_ == 0) {
      display_.start_frame();
      peripheral_event_ = peripheral_event_ || (map_ & kPeripheralEventOff) == 0;
      central_event_ = central_event_ || (central_runs_ && (map_ & kCentralEventOff) == 0);
    }
    if (line_ < Display::kLines) {
      std::uint32_t* out =
          line_ < Display::kFirstShown
              ? nullptr
              : framebuffer_.data() + static_cast<std::ptrdiff_t>(line_ - Display::kFirstShown) * Display::kWidth;
      display_.line(plane0_, planes12_, colour_, out);
    }
    keyboard_.scan(peripheral_requests_);
    ++line_;
  }

  void watch_tape() {
    const std::uint16_t level = cassette_.ear() ? 0 : kTapeIn;
    if (level == (system_ & kTapeIn)) {
      return;
    }
    system_ = static_cast<std::uint16_t>(system_ ^ kTapeIn);
    timer_.tape_edge();
    constexpr std::size_t kNumber = 3; // shared with the keyboard
    constexpr std::uint16_t kVector = 0310;
    peripheral_requests_.raise(kNumber, kVector);
  }

  // The speaker is on while every bit of the timer's count that is let through is 0.
  void update_speaker(std::int64_t time) {
    bool level = (system_ & kSoundOn) != 0;
    for (const Tone& tone : kTones) {
      if ((system_ & tone.enable) != 0 && (timer_.count() & tone.count) != 0) {
        level = false;
      }
    }
    if (level != beeper_.level()) {
      const std::int64_t at = std::clamp<std::int64_t>(frame_cycle_ + (time - clock_), 0, frame_cycles_ - 1);
      beeper_.set_level(synth_, static_cast<std::uint32_t>(at), level);
    }
  }

  // ---- the central processor ----
  static std::uint16_t merge(std::uint16_t old, std::uint16_t value, Lanes lanes) {
    switch (lanes) {
    case Lanes::Low:
      return static_cast<std::uint16_t>((old & 0xFF00) | value);
    case Lanes::High:
      return static_cast<std::uint16_t>((old & 0x00FF) | value);
    default:
      return value;
    }
  }
  static std::uint16_t word_at(const std::vector<std::uint8_t>& bytes, std::size_t index) {
    return static_cast<std::uint16_t>(bytes[index] | (bytes[index + 1] << 8));
  }
  static void put_word(std::vector<std::uint8_t>& bytes, std::size_t index, std::uint16_t value) {
    bytes[index] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[index + 1] = static_cast<std::uint8_t>(value >> 8);
  }

  // 176644 and 176646: an interrupt when the processor uses an address.
  void check_trap(std::uint16_t address, bool halt) {
    constexpr std::uint16_t kOn = 0x0101;
    constexpr std::uint16_t kInHalt = 0x0002;
    if ((trap_control_ & kOn) == kOn && address == trap_address_ && ((trap_control_ & kInHalt) != 0) == halt) {
      central_requests_.raise(kTrapNumber, trap_vector());
    }
  }
  [[nodiscard]] std::uint16_t trap_vector() const { return trap_control_ & 0xFC; }

  bool central_read(std::uint16_t address, bool halt, std::uint16_t& value) {
    check_trap(address, halt);
    if (address < kCentralRegisters || halt) {
      central_debug_.ram_access(address, false);
      value = word_at(planes12_, address);
      return true;
    }
    return central_register(address, value, true);
  }

  // What a register holds. With `effects`, it is the processor that reads it.
  bool central_register(std::uint16_t address, std::uint16_t& value, bool effects) {
    value = 0;
    switch (address) {
    case 0176640:
      value = central_plane_address_;
      return true;
    case 0176642:
      value = word_at(planes12_, 2 * std::size_t{central_plane_address_});
      return true;
    case 0176644:
      value = trap_control_ & 0x0200;
      return true;
    case 0177560:
      value = Channels::status(channels_.to_central(0).receiver);
      return true;
    case 0177562:
      value = effects ? channels_.to_central(0).read() : channels_.to_central(0).data;
      return true;
    case 0177564:
      value = Channels::status(channels_.to_peripheral(0).sender);
      return true;
    case 0176660:
      value = Channels::status(channels_.to_central(1).receiver);
      return true;
    case 0176662:
      value = effects ? channels_.to_central(1).read() : channels_.to_central(1).data;
      return true;
    case 0176664:
      value = Channels::status(channels_.to_peripheral(1).sender);
      return true;
    case 0176674:
      value = Channels::status(channels_.to_peripheral(2).sender);
      return true;
    case 0176646:
    case 0177566:
    case 0176666:
    case 0176670:
    case 0176672:
    case 0176676:
      return true;
    default:
      break;
    }
    if (address >= 0176560 && address < 0176600) {
      SerialPort& port = address < 0176570 ? network_ : serial_;
      value = effects ? port.read(address & 6) : port.peek(address & 6);
      return true;
    }
    return is_trapped_register(address);
  }
  // The address trap can stand in for a device that is not there.
  [[nodiscard]] bool is_trapped_register(std::uint16_t address) const {
    return (trap_control_ & 0x0103) == 0x0100 && trap_address_ == address;
  }

  bool central_write(std::uint16_t address, bool halt, std::uint16_t value, Lanes lanes) {
    check_trap(address, halt);
    if (address < kCentralRegisters || halt) {
      central_debug_.ram_access(address, true);
      write_lanes(planes12_, address, value, lanes);
      return true;
    }
    central_debug_.port_write(address, static_cast<std::uint8_t>(value & 0xFF));
    switch (address) {
    case 0176640:
      central_plane_address_ = value;
      return true;
    case 0176642:
      write_lanes(planes12_, 2 * std::size_t{central_plane_address_}, value, lanes);
      return true;
    case 0176644:
      trap_control_ = value & 0x03FF;
      if ((value & 0x0101) != 0x0101) {
        central_requests_.withdraw(kTrapNumber);
      } else if (central_requests_.waits(kTrapNumber)) {
        central_requests_.raise(kTrapNumber, trap_vector());
      }
      return true;
    case 0176646:
      trap_address_ = value;
      return true;
    case 0177560:
      Channels::write_status(channels_.to_central(0).receiver, value, true);
      return true;
    case 0177564:
      Channels::write_status(channels_.to_peripheral(0).sender, value, true);
      return true;
    case 0177566:
      channels_.to_peripheral(0).write(static_cast<std::uint8_t>(value & 0xFF));
      return true;
    case 0176660:
      Channels::write_status(channels_.to_central(1).receiver, value, false);
      return true;
    case 0176664:
      Channels::write_status(channels_.to_peripheral(1).sender, value, false);
      return true;
    case 0176666:
      channels_.to_peripheral(1).write(static_cast<std::uint8_t>(value & 0xFF));
      return true;
    case 0176674:
      Channels::write_status(channels_.to_peripheral(2).sender, value, false);
      return true;
    case 0176676:
      channels_.to_peripheral(2).write(static_cast<std::uint8_t>(value & 0xFF));
      return true;
    case 0177562:
    case 0176662:
    case 0176670:
    case 0176672:
      return true;
    default:
      break;
    }
    if (address >= 0176560 && address < 0176600) {
      (address < 0176570 ? network_ : serial_).write(address & 6, value, clock_);
      return true;
    }
    return is_trapped_register(address);
  }
  static void write_lanes(std::vector<std::uint8_t>& bytes, std::size_t index, std::uint16_t value, Lanes lanes) {
    put_word(bytes, index, merge(word_at(bytes, index), value, lanes));
  }

  [[nodiscard]] std::uint8_t central_requests() const {
    return static_cast<std::uint8_t>(
        (central_power_fails_ ? devices::kVm2PowerFail : 0) | ((system_ & kCentralHalt) != 0 ? devices::kVm2Halt : 0) |
        (central_event_ ? devices::kVm2Event : 0) | (central_requests_.any() ? devices::kVm2Vectored : 0));
  }
  std::uint16_t central_take(devices::K1801Vm2Request request) {
    central_debug_.interrupt();
    switch (request) {
    case devices::kVm2PowerFail:
      central_power_fails_ = false;
      return 0;
    case devices::kVm2Event:
      central_event_ = false;
      return 0;
    case devices::kVm2Vectored:
      return central_requests_.take();
    default:
      return 0;
    }
  }
  // The reset line of its bus.
  void central_reset() {
    channels_.reset_by_central();
    trap_control_ = 0;
    central_requests_.withdraw(kTrapNumber);
    network_.reset();
    serial_.reset();
  }

  void hold_central() {
    central_runs_ = false;
    central_event_ = false;
    central_power_fails_ = false;
    central_requests_.clear();
    central_reset();
  }
  void release_central() {
    central_runs_ = true;
    central_event_ = false;
    central_power_fails_ = false;
    central_requests_.clear();
    central_.skip(std::max<std::int64_t>(0, clock_ / kCentralHalfClock + 1 - central_.time()));
    central_.restart();
  }

  // ---- the peripheral processor ----
  [[nodiscard]] Place place_of(std::uint16_t address) const {
    if (address < kRomBase) {
      return {Store::Ram};
    }
    if (address >= kPeripheralRegisters) {
      return {Store::Registers};
    }
    const std::size_t offset = address - kRomBase;
    if (((map_ >> (offset / kWindow)) & kRamInWindow) != 0) {
      return {Store::Ram};
    }
    if (offset >= kWindow || (map_ & kRomInWindow) != 0) {
      return {Store::Rom, rom_.data() + offset};
    }
    const std::size_t bank = (map_ & kCartridgeBank) >> 1;
    const auto& cartridge = cartridges_[(map_ & kSecondCartridge) != 0 ? 1 : 0];
    if (bank == 0 || cartridge.empty()) {
      return {};
    }
    return {Store::Rom, cartridge.data() + (bank - 1) * kWindow + offset};
  }

  bool peripheral_read(std::uint16_t address, std::uint16_t& value) {
    const Place place = place_of(address);
    switch (place.store) {
    case Store::Ram:
      peripheral_debug_.ram_access(address, false);
      value = word_at(plane0_, address);
      return true;
    case Store::Rom:
      value = static_cast<std::uint16_t>(place.rom[0] | (place.rom[1] << 8));
      return true;
    case Store::Registers:
      return peripheral_register(address, value, true);
    default:
      value = 0;
      return false;
    }
  }

  bool peripheral_register(std::uint16_t address, std::uint16_t& value, bool effects) {
    value = 0;
    switch (address) {
    case 0177010:
      value = plane_address_;
      return true;
    case 0177012:
      value = plane0_data_;
      return true;
    case 0177014:
      value = planes12_data_;
      return true;
    case 0177016:
      value = pen_;
      return true;
    case 0177020:
      value = paper_low_;
      return true;
    case 0177022:
      value = paper_high_;
      return true;
    case 0177024:
      if (effects) {
        load_paper();
      }
      return true;
    case 0177026:
      value = plane_mask_;
      return true;
    case 0177054:
      value = map_;
      return true;
    case 0177060:
    case 0177062:
    case 0177064: {
      devices_channel(value, static_cast<std::size_t>(address - 0177060) / 2, effects);
      return true;
    }
    case 0177066:
      value = channels_.receiver_status();
      return true;
    case 0177070:
    case 0177072:
    case 0177074:
      return true;
    case 0177076:
      value = channels_.sender_status();
      return true;
    case 0177100: // the parallel port's 8255: port A, and B with the printer's lines at rest
      value = static_cast<std::uint16_t>(printer_data_ | 0xFF00);
      return true;
    case 0177102:
      value = printer_control_ & 0x0F;
      return true;
    case 0177130:
      value = effects ? disks_.controller().read_status(device_clock_) : std::uint16_t{0};
      return true;
    case 0177132:
      value = effects ? disks_.controller().read_data(device_clock_) : std::uint16_t{0};
      return true;
    case 0177700:
      polled_ = polled_ || effects;
      value = keyboard_.status();
      return true;
    case 0177702:
      polled_ = polled_ || effects;
      value = effects ? keyboard_.read_data(peripheral_requests_) : keyboard_.peek_data();
      return true;
    case 0177704:
      value = kDriveKind;
      return true;
    case 0177710:
      value = effects ? timer_.read_status() : timer_.peek_status();
      return true;
    case 0177712:
      value = timer_.reload();
      return true;
    case 0177714:
      value = effects ? timer_.read_count() : timer_.count();
      return true;
    case 0177716:
      value = system_;
      return true;
    default:
      return false;
    }
  }
  void devices_channel(std::uint16_t& value, std::size_t number, bool effects) {
    uknc::Channel& channel = channels_.to_peripheral(number);
    value = effects ? channel.read() : channel.data;
  }

  bool peripheral_write(std::uint16_t address, std::uint16_t value, Lanes lanes) {
    switch (place_of(address).store) {
    case Store::Ram:
      peripheral_debug_.ram_access(address, true);
      write_lanes(plane0_, address, value, lanes);
      return true;
    case Store::Registers:
      peripheral_debug_.port_write(address, static_cast<std::uint8_t>(value & 0xFF));
      return write_peripheral_register(address, value, lanes);
    default:
      return false;
    }
  }

  // A write to one byte of a register clears the other, unless the register has the bytes apart.
  bool write_peripheral_register(std::uint16_t address, std::uint16_t value, Lanes lanes) {
    const auto low = static_cast<std::uint8_t>(value & 0xFF);
    switch (address) {
    case 0177010:
      plane_address_ = value;
      plane0_data_ = plane0_[value];
      planes12_data_ = word_at(planes12_, 2 * std::size_t{value});
      return true;
    case 0177012:
      plane0_data_ = low;
      plane0_[plane_address_] = low;
      return true;
    case 0177014:
      planes12_data_ = merge(planes12_data_, value, lanes);
      write_lanes(planes12_, 2 * std::size_t{plane_address_}, value, lanes);
      return true;
    case 0177016:
      pen_ = value & 7;
      return true;
    case 0177020:
      paper_low_ = value;
      return true;
    case 0177022:
      paper_high_ = value;
      return true;
    case 0177024:
      draw_dots(low);
      return true;
    case 0177026:
      plane_mask_ = value & 7;
      return true;
    case 0177054:
      map_ = value & kMapBits;
      return true;
    case 0177066:
      channels_.write_receiver_status(low);
      return true;
    case 0177070:
    case 0177072:
      channels_.to_central(address == 0177070 ? 0 : 1).write(low);
      return true;
    case 0177076:
      channels_.write_sender_status(low);
      return true;
    case 0177100:
      if (lanes != Lanes::High) {
        printer_data_ = low;
      }
      return true;
    case 0177102:
      if (lanes != Lanes::High) {
        printer_control_ = low & 0xF0;
      }
      if (lanes != Lanes::Low) {
        printer_data_ = 0xFF; // the 8255's mode word clears its outputs, which are inverted
      }
      return true;
    case 0177130:
      disks_.controller().write_control(value, device_clock_);
      return true;
    case 0177132:
      disks_.controller().write_data(value, device_clock_);
      return true;
    case 0177700:
      keyboard_.write_status(value, peripheral_requests_);
      return true;
    case 0177710:
      timer_.write_status(value);
      update_speaker(clock_);
      return true;
    case 0177712:
      timer_.write_reload(value);
      update_speaker(clock_);
      return true;
    case 0177716:
      write_system(value);
      return true;
    case 0177060:
    case 0177062:
    case 0177064:
    case 0177074:
    case 0177702:
    case 0177704:
    case 0177714:
      return true;
    default:
      return false;
    }
  }

  void write_system(std::uint16_t value) {
    const std::uint16_t before = system_;
    system_ = static_cast<std::uint16_t>((system_ & kTapeIn) | (value & kSystemBits));
    if ((system_ & kCentralHeld) != 0) {
      hold_central();
    } else if ((system_ & kCentralPower) != 0) {
      if (!central_runs_ && (before & kCentralPower) == 0) {
        release_central();
      }
    } else if (central_runs_ && (before & kCentralPower) != 0) {
      central_power_fails_ = true;
    }
    update_speaker(clock_);
    const bool output = (system_ & kTapeOut) != 0;
    tape_sound_.set_level(synth_, sound_time(), output);
    cassette_.output(output);
  }

  // ---- eight dots at once: 177016 to 177026 ----
  // The paper registers have four bits for a dot, of which three count, and four dots each.
  void load_paper() {
    const std::array<int, 3> planes = {plane0_[plane_address_], planes12_[2 * std::size_t{plane_address_}],
                                       planes12_[2 * std::size_t{plane_address_} + 1]};
    int low = 0;
    int high = 0;
    for (std::size_t plane = 0; plane < planes.size(); ++plane) {
      for (int dot = 0; dot < 4; ++dot) {
        low |= ((planes[plane] >> dot) & 1) << (4 * dot + static_cast<int>(plane));
        high |= ((planes[plane] >> (dot + 4)) & 1) << (4 * dot + static_cast<int>(plane));
      }
    }
    paper_low_ = static_cast<std::uint16_t>(low);
    paper_high_ = static_cast<std::uint16_t>(high);
  }
  void draw_dots(std::uint8_t dots) {
    const std::array<std::uint8_t*, 3> planes = {&plane0_[plane_address_], &planes12_[2 * std::size_t{plane_address_}],
                                                 &planes12_[2 * std::size_t{plane_address_} + 1]};
    for (std::size_t plane = 0; plane < planes.size(); ++plane) {
      if (((plane_mask_ >> plane) & 1) != 0) {
        continue;
      }
      int byte = 0;
      for (int dot = 0; dot < 4; ++dot) {
        byte |= ((paper_low_ >> (4 * dot + static_cast<int>(plane))) & 1) << dot;
        byte |= ((paper_high_ >> (4 * dot + static_cast<int>(plane))) & 1) << (dot + 4);
      }
      *planes[plane] = static_cast<std::uint8_t>(((pen_ >> plane) & 1) != 0 ? byte | dots : byte & ~dots);
    }
  }

  [[nodiscard]] std::uint8_t peripheral_requests() const {
    return static_cast<std::uint8_t>((peripheral_event_ ? devices::kVm2Event : 0) |
                                     (peripheral_requests_.any() ? devices::kVm2Vectored : 0));
  }
  std::uint16_t peripheral_take(devices::K1801Vm2Request request) {
    peripheral_debug_.interrupt();
    if (request == devices::kVm2Event) {
      peripheral_event_ = false;
      return 0;
    }
    return request == devices::kVm2Vectored ? peripheral_requests_.take() : std::uint16_t{0};
  }
  void peripheral_reset() {
    system_ = static_cast<std::uint16_t>(system_ & kSystemAfterReset);
    channels_.reset_by_peripheral();
    update_speaker(clock_);
  }

  // ---- for the debugger ----
  static std::uint8_t byte_of(std::uint16_t word, std::uint16_t address) {
    return static_cast<std::uint8_t>((address & 1) != 0 ? word >> 8 : word & 0xFF);
  }
  [[nodiscard]] std::uint8_t central_peek(std::uint16_t address) {
    if (address < kCentralRegisters || central_.halt_mode()) {
      return planes12_[address];
    }
    std::uint16_t value = 0;
    central_register(static_cast<std::uint16_t>(address & 0xFFFE), value, false);
    return byte_of(value, address);
  }
  void central_poke(std::uint16_t address, std::uint8_t value) {
    if (address < kCentralRegisters || central_.halt_mode()) {
      planes12_[address] = value;
    }
  }
  [[nodiscard]] std::uint8_t peripheral_peek(std::uint16_t address) {
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    const Place place = place_of(even);
    std::uint16_t value = 0;
    switch (place.store) {
    case Store::Ram:
      return plane0_[address];
    case Store::Rom:
      return place.rom[address & 1];
    case Store::Registers:
      peripheral_register(even, value, false);
      return byte_of(value, address);
    default:
      return 0xFF;
    }
  }
  void peripheral_poke(std::uint16_t address, std::uint8_t value) {
    if (place_of(address).store == Store::Ram) {
      plane0_[address] = value;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"uknc"}; }

  static constexpr std::size_t kTrapNumber = 6;
  static constexpr std::uint16_t kDriveKind = 010000; // 177704: drives of eighty tracks
  static constexpr std::int64_t kSerialByte = std::int64_t{kClockHz} * 10 / 9600;
  static constexpr std::int64_t kNetworkByte = std::int64_t{kClockHz} * 10 / 57600;

  std::vector<std::uint8_t> plane0_ = std::vector<std::uint8_t>(kPlane);
  std::vector<std::uint8_t> planes12_ = std::vector<std::uint8_t>(2 * kPlane); // by turns, as the words are
  std::vector<std::uint8_t> rom_;
  std::array<std::vector<std::uint8_t>, kCartridges> cartridges_;

  CentralBus central_bus_{*this};
  PeripheralBus peripheral_bus_{*this};
  CentralProcessor central_;
  PeripheralProcessor peripheral_;
  uknc::VectorRequests central_requests_;
  uknc::VectorRequests peripheral_requests_;
  Channels channels_{central_requests_, peripheral_requests_};
  uknc::Timer timer_;
  Display display_;
  SerialPort network_{central_requests_, 9, 0360, kNetworkByte};
  SerialPort serial_{central_requests_, 7, 0370, kSerialByte};
  Vp128Station disks_;
  uknc::Keyboard keyboard_;
  std::int64_t device_clock_ = 0;
  Cassette cassette_;
  std::array<ImageSlot, kCartridges> cartridge_slots_;
  Light light_{cassette_, disks_};
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Display::kWidth) * Display::kShown, 0xFF000000u);
  bool colour_ = true;
  int line_ = 0; // the next to begin
  std::int64_t next_tick_ = 0;

  std::uint16_t map_ = kMapStart; // 177054
  std::uint16_t system_ = 0;      // 177716
  bool central_runs_ = false;
  bool central_event_ = false;
  bool central_power_fails_ = false;
  bool peripheral_event_ = false;

  std::uint16_t central_plane_address_ = 0; // 176640
  std::uint16_t trap_control_ = 0;          // 176644
  std::uint16_t trap_address_ = 0;          // 176646
  std::uint16_t plane_address_ = 0;         // 177010
  std::uint8_t plane0_data_ = 0;
  std::uint16_t planes12_data_ = 0;
  std::uint8_t pen_ = 0;
  std::uint16_t paper_low_ = 0;
  std::uint16_t paper_high_ = 0;
  std::uint8_t plane_mask_ = 0; // planes that drawing leaves alone
  std::uint8_t printer_data_ = 0xFF;
  std::uint8_t printer_control_ = 0;

  Pdp11Debug<CentralProcessor> central_debug_;
  Pdp11Debug<PeripheralProcessor> peripheral_debug_;
  SpaceDomain central_space_;
  SpaceDomain peripheral_space_;
  ByteSpanDomain planes12_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain plane0_domain_{"Plane 0", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class UkncFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"uknc",
                                "",
                                "UKNC",
                                "UKNC",
                                "Vitrine contributors",
                                "The UKNC (Elektronika MS 0511), the Soviet school computer with two PDP-11s on chips: "
                                "one for programs, one for the 640x288 picture, the keyboard, the disks and the sound.",
                                "Elektronika",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "two Soviet 1801VM2 (DEC PDP-11), 8 MHz and 6.25 MHz",
         "gate arrays, 640x288 in 8 colours of 16 with a palette for each line", "beeper", "192K",
         "floppy disk (1801VP1-128), cassette, cartridge"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", kModel, {{kModel, "UKNC"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("monitor", "Monitor", "The machine came with either.", "colour",
                      {{"colour", "Colour"}, {"mono", "Monochrome"}});
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      schema.add_enum("debugger", "Debugger's processor",
                      "Which of the two the debugger, the disassembler and traces show. It counts from the next start.",
                      "central", {{"central", "Central"}, {"peripheral", "Peripheral"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kList = {
        {kFirmware,
         "UKNC ROM",
         true,
         {{"b3c7c678c41ffa9b37f654fbf20fef7d19e6407b", 0x8000, "UKNC ROM, 32K"},
          {"3009c138715059216db4cc284134713de89c0158", kRomSize, "UKNC ROM, without the last 512 bytes"}}}};
    return kList;
  }

  std::map<std::string, std::string> default_bindings() const override { return uknc::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Uknc>(params); }

private:
  static constexpr const char* kModel = "ms0511";
};

} // namespace

const emu::CoreFactory& uknc_factory() {
  static const UkncFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
