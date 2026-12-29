// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px4.cpp (GPL-2.0-or-later): the gate arrays' registers, the interrupts, the
// capsules'
//               place in memory, the PX-4+'s RAM disk, the DIP switches, the display's colours and the known ROMs.

// The Epson PX-4 (1985; the HC-40 in Japan) and PX-4+: a CMOS Z80 with 64K of RAM that a battery keeps, CP/M in ROM,
// two ROM capsules and an LCD of 40 by 8 characters that the processor draws itself. A uPD7508 has the keyboard, the
// clock and the power (../shared/epson_sub_cpu.h):
//
//   port 00-03   the free-running counter, now and when the cassette's signal changed; the serial speed; the cassette
//   port 04      which interrupts wait, and which are let through
//   port 05      what is in memory: ROM, RAM or a capsule
//   port 06      the uPD7508's data
//   port 08-0B   the display: where it is in RAM, its first line, on and off
//   port 10-13   the cartridge, of which there is none
//   port 14-16   the serial unit (serial_unit.h)
//   port 17-19   the printer, what the serial unit is connected to, the lights and the loudspeaker
//   port 90-94   the PX-4+'s RAM disk
//
// See docs/px4.md.

#include "cores/px4/px4.h"

#include "cores/px4/serial_unit.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/epson_drive_line.h"
#include "cores/shared/epson_drives.h"
#include "cores/shared/epson_keyboard.h"
#include "cores/shared/epson_sub_cpu.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <bit>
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

constexpr int kClockHz = 3'686'400; // a crystal of 7.3728 MHz
constexpr int kFramesPerSecond = 72;
constexpr int kFrameCycles = kClockHz / kFramesPerSecond;
constexpr int kServiceCycles = 32; // how often everything but the processor is brought up to date
constexpr int kCounterCycles = 6;  // to a count of the free-running counter
constexpr int kOverflowCycles = 0x10000 * kCounterCycles;
constexpr std::size_t kRomSize = 32 * 1024;
constexpr std::size_t kRamDiskSize = 128 * 1024;

// The interrupts' bits. The lowest that waits gives the vector.
constexpr std::uint8_t kSubCpuInterrupt = 0x01;
constexpr std::uint8_t kSerialInterrupt = 0x02;
constexpr std::uint8_t kCassetteInterrupt = 0x04;
constexpr std::uint8_t kOverflowInterrupt = 0x08;

struct SystemRom {
  const char* model;
  const char* firmware;
  const char* label;
  const char* sha1;
};
constexpr SystemRom kSystems[] = {
    {"PX4", "px4.rom", "PX-4", "3d32ec79a317de7c84c378302e95f48d56505502"},
    {"PX4+", "px4.plus", "PX-4+", "baceee076c12f5a16f7a26000e9bc395d021c455"},
};

struct Country {
  const char* id;
  const char* label;
  std::uint8_t switches;
};
constexpr Country kCountries[] = {
    {"ascii", "United States (ASCII)", 0x0F},
    {"uk", "United Kingdom", 0x0C},
    {"fr", "France", 0x0E},
    {"de", "Germany", 0x0D},
    {"dk", "Denmark", 0x0B},
    {"se", "Sweden", 0x0A},
    {"no", "Norway", 0x06},
    {"it", "Italy", 0x09},
    {"es", "Spain", 0x08},
};
constexpr std::uint8_t kOtherSwitches = 0x70; // the list device is the printer on the parallel connector

// The display's glass, in MAME's colours.
constexpr int kLcdWidth = 240;
constexpr int kLcdHeight = 64;
constexpr int kLcdBytes = 32; // a row's, of which the last two aren't shown
constexpr int kMargin = 6;
constexpr int kWidth = kLcdWidth + 2 * kMargin;
constexpr int kHeight = kLcdHeight + 2 * kMargin;
constexpr std::uint32_t kGlass = 0xFF8A9294;
constexpr std::uint32_t kPlusGlass = 0xFF959D82;
constexpr std::uint32_t kDark = 0xFF5C5358;

void check_capsule(std::span<const std::uint8_t> image, const std::string&) {
  constexpr std::size_t kSmallest = 2 * 1024;
  constexpr std::size_t kLargest = 32 * 1024;
  if (image.size() < kSmallest || image.size() > kLargest || !std::has_single_bit(image.size())) {
    throw std::runtime_error("A PX-4 ROM capsule has 2K to 32K.");
  }
}

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t>, std::string_view) {
  throw devices::TapeFormatError("The PX-4's tapes are recordings: WAV or CSW files.");
}

class PX4;

struct Link {
  PX4* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class PX4 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link;

public:
  explicit PX4(const CoreCreateParams& params)
      : MachineBase(params.sync_settings.get_string("model") == "PX4+" ? "Epson PX-4+" : "Epson PX-4", kClockHz,
                    kFrameCycles),
        plus_(params.sync_settings.get_string("model") == "PX4+"), cpu_(Link{this}),
        keyboard_(controller_, epson_keyboard_rows(true)), sub_(EpsonSubCpu::Model::PX4, kClockHz), serial_(kClockHz),
        cassette_({}, no_other_tapes, clock_, kClockHz), capsule_slots_{capsule_slot(0), capsule_slot(1)},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const SystemRom& system = kSystems[plus_ ? 1 : 0];
    auto rom = params.firmware ? params.firmware(system.firmware) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error(std::string("The ") + system.label + " needs its firmware (" + system.firmware +
                               "): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    clock_start_ = sync.get_string("clock");
    if (!sub_.power_on(clock_start_)) {
      throw std::runtime_error("The clock's start must be a date and time from 1980 to 2079, as 1985-06-01 09:00:00.");
    }
    const std::string& chosen = sync.get_string("country");
    const auto* country = std::find_if(std::begin(kCountries), std::end(kCountries),
                                       [&](const Country& one) { return chosen == one.id; });
    country = country != std::end(kCountries) ? country : std::begin(kCountries);
    sub_.set_switches(static_cast<std::uint8_t>(kOtherSwitches | country->switches));
    save_name_ = std::string(system.label) + "-" + country->id;
    ram_disk_.assign(plus_ ? kRamDiskSize : 0, 0);
    pixels_.assign(static_cast<std::size_t>(kWidth) * kHeight, glass());

    power_switch_ = controller_.add_button("On/Off", "Power");
    add_power_buttons();
    for (ImageSlot& slot : capsule_slots_) {
      bay_.attach(slot);
    }
    if (sync.get_string("drives") == "tf20") {
      drives_ = std::make_unique<EpsonDrives>(kClockHz);
      drives_->attach(bay_);
      line_ = std::make_unique<EpsonDriveLine>(*drives_);
    }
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
    move_switch(input.pressed(power_switch_));
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_service_) {
        service();
      }
      if (on_ && !reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("px4", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync_vector("ram_disk", ram_disk_);
      archive.sync("ram_disk_address", ram_disk_address_);
      archive.sync("on", on_);
      archive.sync("switch_held", switch_held_);
      archive.sync("bank", bank_);
      archive.sync("control", control_);
      archive.sync("mask", mask_);
      archive.sync("overflow", overflow_);
      archive.sync("edge", edge_);
      archive.sync("ear", ear_);
      archive.sync("captured", captured_);
      archive.sync("edge_time", edge_time_);
      archive.sync("sub_data", sub_data_);
      archive.sync("display", display_);
      archive.sync("display_line", display_line_);
      archive.sync("connections", connections_);
      archive.sync("next_overflow", next_overflow_);
      archive.sync("next_service", next_service_);
      cpu_.sync_state(archive);
      serial_.sync_state(archive);
      speaker_.sync_state(archive);
      printer_.sync_state(archive);
      sub_.sync_state(archive);
      for (ImageSlot& slot : capsule_slots_) {
        slot.sync_state(archive);
      }
      cassette_.sync_state(archive);
      if (drives_) {
        drives_->sync_state(archive);
        line_->sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      map_memory();
    }
  }

private:
  enum Connection : std::uint8_t { kToCartridge = 0, kToSerialLine = 1, kToRs232 = 2, kFromRs232ToSerialLine = 3 };

  [[nodiscard]] std::uint32_t glass() const { return plus_ ? kPlusGlass : kGlass; }

  ImageSlot capsule_slot(std::size_t index) {
    const std::string number = std::to_string(index + 1);
    const char* drive = index == 0 ? " (drive B:)" : " (drive C:)";
    return {{"capsule" + number, "ROM capsule " + number + drive, {"rom", "bin"}, true},
            check_capsule,
            [this, index](std::span<const std::uint8_t> image, const std::string&, bool) {
              capsules_[index].assign(image.begin(), image.end());
              map_memory();
            }};
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    offer<SaveRam>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (drives_) {
      light_.emplace(*drives_);
      offer<DriveLight>(*light_);
      offer<DriveActivity>(*drives_);
      offer<DiskInfo>(*drives_);
    } else {
      offer<DriveLight>(cassette_);
    }
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    ram_disk_domain_.rebind(std::span<std::uint8_t>(ram_disk_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    if (plus_) {
      add_domain(ram_disk_domain_);
    }
  }

  // ---- power and reset ----
  // The batteries out and in again: the memory and the clock start afresh.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(ram_disk_.begin(), ram_disk_.end(), std::uint8_t{0});
    reset_line();
    sub_.power_on(clock_start_);
  }

  void reset_line() override { start(false); }

  void start(bool woken) {
    on_ = true;
    bank_ = 0;
    control_ = 0;
    mask_ = 0;
    overflow_ = false;
    edge_ = false;
    display_line_ = 0;
    connections_ = 0;
    next_overflow_ = clock_ + kOverflowCycles;
    serial_.reset();
    cassette_.motor(false);
    if (drives_) {
      drives_->reset();
      line_->reset();
    }
    sub_.main_reset(woken);
    map_memory();
    cpu_.ResetLine();
    update_interrupt();
  }

  // The slide switch, which a press moves to its other place. Off only tells the program, which puts things in order
  // and has the uPD7508 cut the power.
  void move_switch(bool held) {
    const bool moved = held && !switch_held_;
    switch_held_ = held;
    if (moved && on_) {
      sub_.switch_off();
    } else if (moved) {
      start(true);
    }
    polled_ = polled_ || !on_; // nothing else is looked at
  }

  void power_off() {
    on_ = false;
    cassette_.motor(false);
    speaker_.set_level(synth_, sound_time(), false);
  }

  // ---- time ----
  void service() {
    next_service_ = clock_ + kServiceCycles;
    polled_ = sub_.run_to(clock_, keyboard_) || polled_;
    if (clock_ >= next_overflow_) {
      next_overflow_ += kOverflowCycles;
      overflow_ = true;
    }
    watch_cassette();
    run_serial();
    if (drives_) {
      drives_->run_to(clock_);
    }
    update_interrupt();
  }

  [[nodiscard]] std::uint16_t counter() const { return static_cast<std::uint16_t>(clock_ / kCounterCycles); }

  // The counter is kept as the signal changes, in the direction the control register asks for.
  void watch_cassette() {
    constexpr int kFalling = 1;
    constexpr int kRising = 2;
    const bool ear = cassette_.ear();
    if (ear != ear_) {
      const int wanted = (control_ >> 1) & 3;
      if ((wanted & (ear ? kRising : kFalling)) != 0) {
        edge_time_ = counter();
        edge_ = true;
      }
      ear_ = ear;
    }
  }

  void run_serial() {
    const auto connection = static_cast<Connection>((connections_ >> 2) & 3);
    const auto sent = serial_.run_to(clock_);
    if (!line_) {
      return;
    }
    if (sent && (connection == kToSerialLine || connection == kFromRs232ToSerialLine)) {
      line_->heard(*sent, clock_);
    }
    if (connection == kToSerialLine && serial_.can_receive(clock_)) {
      if (const auto byte = line_->next(clock_)) {
        serial_.receive(*byte, clock_);
      }
    }
  }

  // ---- interrupts ----
  [[nodiscard]] std::uint8_t waiting() const {
    return static_cast<std::uint8_t>((sub_.interrupt() ? kSubCpuInterrupt : 0) |
                                     (serial_.received() ? kSerialInterrupt : 0) | (edge_ ? kCassetteInterrupt : 0) |
                                     (overflow_ ? kOverflowInterrupt : 0));
  }
  void update_interrupt() { cpu_.FlagI = (waiting() & mask_) != 0; }
  [[nodiscard]] std::uint8_t vector() const {
    const auto let_through = static_cast<std::uint8_t>(waiting() & mask_);
    return let_through == 0 ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(0xF0 | std::countr_zero(let_through) << 1);
  }

  // ---- memory, in pages of 8K ----
  static constexpr std::size_t kPage = 0x2000;
  static constexpr std::size_t kPages = 8;

  void map_memory() {
    for (std::size_t page = 0; page < kPages; ++page) {
      read_[page] = write_[page] = ram_.data() + page * kPage;
    }
    const int mode = bank_ >> 4;
    if (mode == 0) { // the RAM under the ROM can't be written while the ROM is there
      for (std::size_t page = 0; page < kRomSize / kPage; ++page) {
        read_[page] = rom_.data() + page * kPage;
        write_[page] = nullptr;
      }
    }
    // 8K, 16K or 32K of a capsule, which end at DFFF. Its address lines are the processor's.
    constexpr int kCapsule = 0x8;
    constexpr int kSecond = 0x4;
    constexpr std::size_t kEnd = 7;
    if ((mode & kCapsule) != 0 && (mode & 3) != 3) {
      const auto& capsule = capsules_[(mode & kSecond) != 0 ? 1 : 0];
      const std::size_t size = kPage << (mode & 3);
      for (std::size_t page = kEnd - size / kPage; page < kEnd; ++page) {
        const std::size_t offset = page * kPage & (size - 1);
        const bool there = capsule.size() >= kPage;
        read_[page] = there ? capsule.data() + (offset & (capsule.size() - 1)) : nothing_.data();
        write_[page] = nullptr;
      }
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return read_[address / kPage][address % kPage]; }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* memory = write_[address / kPage]) {
      memory[address % kPage] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0x00:
      captured_ = counter();
      return static_cast<std::uint8_t>(captured_);
    case 0x01:
      return static_cast<std::uint8_t>(captured_ >> 8);
    case 0x02:
      return static_cast<std::uint8_t>(edge_time_);
    case 0x03:
      edge_ = false;
      update_interrupt();
      return static_cast<std::uint8_t>(edge_time_ >> 8);
    case 0x04:
      return waiting();
    case 0x05: {
      constexpr std::uint8_t kBarCodeReader = 0x02; // nothing in front of it
      constexpr std::uint8_t kSubCpuReady = 0x0C;   // it always is
      return static_cast<std::uint8_t>((bank_ & 0xF0) | kSubCpuReady | kBarCodeReader | (cassette_.ear() ? 1 : 0));
    }
    case 0x06:
      return sub_data_;
    case 0x14: {
      const std::uint8_t value = serial_.read_data();
      update_interrupt();
      return value;
    }
    case 0x15:
      return serial_.status();
    case 0x16: {
      // The printer is ready, the serial lines are at rest, and there is no cartridge.
      constexpr std::uint8_t kNoUnit = 0x04;
      constexpr std::uint8_t kReceiveLine = 0x08;
      constexpr std::uint8_t kCartridgeSelect = 0x40; // low: one that shakes hands, which the ROM then waits for
      return static_cast<std::uint8_t>(kCartridgeSelect | kReceiveLine | (drives_ ? 0 : kNoUnit));
    }
    case 0x93:
      return plus_ ? next_of_ram_disk() : std::uint8_t{0xFF};
    case 0x94:
      return plus_ ? 0x7F : 0xFF; // bit 7: no RAM disk
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x00:
      control_ = value;
      serial_.set_speed(value >> 4);
      break;
    case 0x01:
      write_command(value);
      break;
    case 0x02:
      cassette_.output((value & 0x01) != 0);
      cassette_.motor((value & 0x02) != 0);
      break;
    case 0x04:
      mask_ = value;
      break;
    case 0x05:
      bank_ = value;
      map_memory();
      break;
    case 0x06:
      sub_data_ = value;
      break;
    case 0x08:
      display_ = value;
      break;
    case 0x09:
      display_line_ = value;
      break;
    case 0x14:
      serial_.write_data(value, clock_);
      break;
    case 0x15:
      serial_.write_mode(value);
      break;
    case 0x16:
      serial_.write_command(value);
      break;
    case 0x17:
      printer_.data(value);
      break;
    case 0x18:
      connections_ = value;
      break;
    case 0x19: {
      constexpr std::uint8_t kStrobe = 0x01;
      constexpr std::uint8_t kSpeaker = 0x80;
      printer_.strobe((value & kStrobe) != 0);
      speaker_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
      break;
    }
    case 0x90:
      ram_disk_address_ = (ram_disk_address_ & 0xFFFF00) | value;
      break;
    case 0x91:
      ram_disk_address_ = (ram_disk_address_ & 0xFF00FF) | value << 8;
      break;
    case 0x92:
      ram_disk_address_ = (ram_disk_address_ & 0x00FFFF) | (value & 0x07) << 16;
      break;
    case 0x93:
      if (static_cast<std::size_t>(ram_disk_address_) < ram_disk_.size()) {
        ram_disk_[static_cast<std::size_t>(ram_disk_address_)] = value;
      }
      step_ram_disk();
      break;
    default:
      break;
    }
    update_interrupt();
  }

  void write_command(std::uint8_t value) {
    constexpr std::uint8_t kExchange = 0x02;
    constexpr std::uint8_t kClearOverflow = 0x04;
    if ((value & kExchange) != 0) {
      sub_data_ = sub_.exchange(sub_data_);
      if (sub_.take_power_off()) {
        power_off();
      }
    }
    if ((value & kClearOverflow) != 0) {
      overflow_ = false;
    }
  }

  // The RAM disk's address goes on by itself within 256 bytes.
  void step_ram_disk() { ram_disk_address_ = (ram_disk_address_ & 0xFFFF00) | ((ram_disk_address_ + 1) & 0xFF); }
  [[nodiscard]] std::uint8_t next_of_ram_disk() {
    const auto address = static_cast<std::size_t>(ram_disk_address_);
    step_ram_disk();
    return address < ram_disk_.size() ? ram_disk_[address] : std::uint8_t{0xFF};
  }

  // ---- the display ----
  void draw() {
    constexpr std::uint8_t kDisplayOn = 0x80;
    std::fill(pixels_.begin(), pixels_.end(), glass());
    if (!on_ || (display_line_ & kDisplayOn) == 0) {
      return;
    }
    const std::uint8_t* memory = ram_.data() + (display_ & 0xF8) * 256;
    for (int line = 0; line < kLcdHeight; ++line) {
      const int row = (line - display_line_) & (kLcdHeight - 1);
      std::uint32_t* out = pixels_.data() + (row + kMargin) * kWidth + kMargin;
      for (int x = 0; x < kLcdWidth; ++x) {
        if ((memory[line * kLcdBytes + x / 8] & (0x80 >> (x % 8))) != 0) {
          out[x] = kDark;
        }
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"px8"}; } // the PX-8's colours

  // What the battery keeps. A machine that has it starts as with its power switch, with its files as they were. The
  // clock itself starts at the settings' date.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_);
    kept.insert(kept.end(), ram_disk_.begin(), ram_disk_.end());
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() != ram_.size() + ram_disk_.size()) {
      power_on();
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    std::copy(data.begin() + static_cast<std::ptrdiff_t>(ram_.size()), data.end(), ram_disk_.begin());
    start(true);
  }

  const bool plus_;
  std::string clock_start_;
  std::string save_name_;
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  ParallelPrinter printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  EpsonSubCpu sub_;
  px4::SerialUnit serial_;
  std::unique_ptr<EpsonDrives> drives_;
  std::unique_ptr<EpsonDriveLine> line_;
  std::optional<DiskLight> light_;
  Cassette cassette_;
  std::array<ImageSlot, 2> capsule_slots_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(0x10000, 0);
  std::vector<std::uint8_t> ram_disk_; // the PX-4+'s
  std::vector<std::uint8_t> nothing_ = std::vector<std::uint8_t>(kPage, 0xFF);
  std::array<std::vector<std::uint8_t>, 2> capsules_;
  std::array<const std::uint8_t*, kPages> read_{};
  std::array<std::uint8_t*, kPages> write_{};
  std::vector<std::uint32_t> pixels_;

  std::size_t power_switch_ = 0;
  bool switch_held_ = false;
  bool on_ = true;
  std::int32_t ram_disk_address_ = 0;
  std::uint8_t bank_ = 0;         // port 5
  std::uint8_t control_ = 0;      // port 0
  std::uint8_t mask_ = 0;         // port 4
  std::uint8_t sub_data_ = 0;     // port 6
  std::uint8_t display_ = 0;      // port 8
  std::uint8_t display_line_ = 0; // port 9
  std::uint8_t connections_ = 0;  // port 18
  bool overflow_ = false;         // the free-running counter came round
  bool edge_ = false;             // the cassette's signal changed
  bool ear_ = false;
  std::uint16_t captured_ = 0;  // the counter when port 0 was read
  std::uint16_t edge_time_ = 0; // and when the signal changed
  std::int64_t next_overflow_ = 0;
  std::int64_t next_service_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain ram_disk_domain_{"RAM disk", std::span<std::uint8_t>{}};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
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
std::uint8_t Link::FetchDB() { return machine_->vector(); }

class PX4Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"px4", "Epson PX-4", "The smaller CP/M portable, with 40 columns.", {{"model", std::string("PX4")}}},
        {"px4-tf20",
         "Epson PX-4 with a TF-20",
         "Two floppy drives on the serial line.",
         {{"model", std::string("PX4")}, {"drives", std::string("tf20")}}},
        {"px4plus", "Epson PX-4+", "The later one, with a RAM disk of 128K.", {{"model", std::string("PX4+")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "px4",
        "",
        "Epson PX-4",
        "Epson PX-4 and PX-4+",
        "Vitrine contributors",
        "A smaller version of Epson's PX-8 with a 40-column display that folds up. It runs CP/M from ROM and has two "
        "ROM capsule slots, a cassette connector and battery-backed memory for files.",
        "Epson",
        1985};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"PX4", "Z80 (CMOS), 3.6864 MHz; uPD7508", "240x64 LCD, 40x8 characters", "one-bit loudspeaker", "64K",
         "ROM capsules, cassettes, 5.25\" disk (TF-20)"},
        {"PX4+", "Z80 (CMOS), 3.6864 MHz; uPD7508", "240x64 LCD, 40x8 characters", "one-bit loudspeaker",
         "64K, RAM disk of 128K", "ROM capsules, cassettes, 5.25\" disk (TF-20)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "PX4",
                      {{"PX4", "Epson PX-4 (1985)"}, {"PX4+", "Epson PX-4+ (1985)"}});
      std::vector<SettingOption> countries;
      for (const auto& country : kCountries) {
        countries.push_back({country.id, country.label});
      }
      schema.add_enum(
          "country", "Country",
          "The switches that choose the characters and what the keys give. The keyboard on the screen shows the "
          "American one's.",
          kCountries[0].id, std::move(countries));
      schema.add_enum("drives", "Disk drives", "What is on the serial line.", "none",
                      {{"none", "None"}, {"tf20", "TF-20 (two 5.25\" drives)"}});
      schema.add_string("clock", "Clock start",
                        "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS (1980 to 2079). It counts "
                        "emulated time from there, never the computer's, so a run repeats.",
                        "1985-06-01 09:00:00");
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
      for (const auto& rom : kSystems) {
        list.push_back(
            {rom.firmware, std::string("The ROM of the ") + rom.label, false, {{rom.sha1, kRomSize, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(epson_keyboard_rows(true));
    bindings["On/Off"] = "Home";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<PX4>(params); }
};

} // namespace

const emu::CoreFactory& px4_factory() {
  static const PX4Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
