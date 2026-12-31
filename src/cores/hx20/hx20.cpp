// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/epson/hx20.cpp (the ports' wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Epson HX-20 (1982), the first notebook computer: two HD6301s, a display of four lines of twenty characters, a
// printer, a microcassette drive and a battery.
//
//   the main processor                         the slave, from its own ROM
//   &0020  keyboard strobes                    port 1  printer, loudspeaker
//   &0022  keyboard columns 0 to 7             port 2  RS-232 in or the cartridge's data; the line to the main one
//   &0026  LCD select, key interrupt, bay      port 3  cassette recorder, RS-232 control, the power
//   &0028  columns 8 and 9, power switch       port 4  the cartridge bay
//   &002A  LCD data, and its clock on reads
//   &0030  the expansion unit's banks
//   &0040  an MC146818 clock, 64 registers
//   &0100  RAM, 16K; with the expansion unit's 16K at &4000
//   &6000  the option ROM's socket
//   &8000  ROM, 32K
//
// The two talk over their serial ports at 38,400 baud, and the main one sends the slave commands to print, to sound, to
// work the tapes and to receive. What the ROMs do was read from the ROMs and from Epson's software reference manual. See
// docs/hx20.md.

#include "cores/hx20/hx20.h"

#include "cores/hx20/keyboard.h"
#include "cores/hx20/microcassette.h"
#include "cores/hx20/rom_cartridge.h"
#include "cores/hx20/serial_computer.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/epson_tf20.h"
#include "cores/shared/hd6301_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/printer/epson_m160/epson_m160.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/upd7227/upd7227.h"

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

constexpr int kClockHz = hx20::Microcassette::kClockHz; // 2.4576 MHz / 4
constexpr int kFrameCycles = kClockHz / 60;

constexpr std::size_t kRomChip = 0x2000;
constexpr std::size_t kRomChips = 4;
constexpr std::uint16_t kRomBase = 0x8000;
constexpr std::size_t kSlaveRom = 0x1000;
constexpr std::uint16_t kSlaveRomBase = 0xF000;
constexpr std::uint16_t kRamStart = 0x0100;
constexpr std::uint16_t kExpansionBase = 0x4000; // the expansion unit's RAM
constexpr std::uint16_t kOptionBase = 0x6000;
constexpr std::size_t kInternalRam = 0x80; // of each processor
constexpr std::size_t kClockRegisters = 64;

constexpr int kColumns = 120;
constexpr int kRows = 32;
constexpr int kMargin = 4;
constexpr std::uint32_t kPaper = 0xFF97A292;
constexpr std::uint32_t kInk = 0xFF2C3440;

// The control latch, &26.
constexpr std::uint8_t kLcdSelect = 0x07; // 1 to 6
constexpr std::uint8_t kLcdCommand = 0x08;
constexpr std::uint8_t kKeyInterrupt = 0x10;
constexpr std::uint8_t kUnitSelect = 0x20; // POUT, to the disk unit
constexpr std::uint8_t kBayClock1 = 0x40; // MO1
constexpr std::uint8_t kBayClock2 = 0x80; // MO2

// Read at &28, over columns 8 and 9.
constexpr std::uint8_t kSwitchedOn = 0x40;
constexpr std::uint8_t kLcdReady = 0x80;

// The slave's port 3.
constexpr std::uint8_t kRecorderOff = 0x01;
constexpr std::uint8_t kNotRequestToSend = 0x02;
constexpr std::uint8_t kTapeIn = 0x04;
constexpr std::uint8_t kTapeOut = 0x08;
constexpr std::uint8_t kSlaveFlag = 0x10;
constexpr std::uint8_t kSerialPower = 0x40;
constexpr std::uint8_t kPowerOff = 0x80;

struct Dump {
  const char* id;
  const char* sha1;
  const char* name;
};
struct RomSet {
  const char* id;
  std::array<Dump, kRomChips> chips; // from &8000 up
};
constexpr Dump kChip8000{"hx20.v11.8000", "f15c537824b7effde9d9b9a21e92a081fb089371", "ROM 1.1, &8000 (12E)"};
constexpr Dump kChipA000{"hx20.v11.a000", "3163954ed9981f70f590ee98bcc8e19e4be6527a", "ROM 1.1, &A000 (13E)"};
constexpr Dump kChipC000{"hx20.v11.c000", "b282d7233b2689820fcf718dbe1e93d623b67e4f", "ROM 1.1, &C000 (14E)"};
constexpr RomSet kRomSets[] = {
    {"1.1",
     {{kChip8000, kChipA000, kChipC000,
       {"hx20.v11.e000", "e0b5cf107a9387e34a0e46f54328b89696c0bdc5", "ROM 1.1, &E000 (15E)"}}}},
    {"1.0",
     {{{"hx20.v10.8000", "292ace94b4dad267aa7786dc64e68ac6f3c98aa7", "ROM 1.0, &8000 (15E)"},
       {"hx20.v10.a000", "ebae367b0fa5f42ac78424df2534312296fd6fdc", "ROM 1.0, &A000 (14E)"},
       {"hx20.v10.c000", "3248a1ddf0d8df7e9f2fe96955385218d760c4ad", "ROM 1.0, &C000 (13E)"},
       {"hx20.v10.e000", "8fba63037f2418aee9e933a353b052a5ed816ead", "ROM 1.0, &E000 (12E)"}}}},
};
constexpr RomSet kEuropeanRoms = {
    "1.1",
    {{kChip8000, kChipA000, kChipC000,
      {"hx20.v11e.e000", "860c3579c45e96c5e6a877f4fbe77abacb0d674e", "European ROM 1.1, &E000 (15E)"}}}};
constexpr Dump kDiskUnitDump{"hx20.tf20", "c9bdf393f757ba5d8f838108ceb2b079be1d616e",
                             "the TF-20 disk unit's ROM (tfx.15e)"};
constexpr Dump kSlaveDump{"hx20.slave", "c6b54163bb268e4f4f5c79aa2e83ec51f775b16a", "the slave processor's ROM"};

constexpr std::string_view kEuropeanModel = "HX20E";

const RomSet& find_roms(std::string_view model, std::string_view version) {
  if (model == kEuropeanModel) {
    return kEuropeanRoms;
  }
  for (const RomSet& set : kRomSets) {
    if (version == set.id) {
      return set;
    }
  }
  throw std::runtime_error("HX-20: no such ROM: " + std::string(version));
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Dump& dump, std::size_t size) {
  auto rom = params.firmware ? params.firmware(dump.id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error(std::string("The HX-20 needs its firmware (") + dump.id + "): see the firmware manager.");
  }
  return std::move(*rom);
}

// What a port's pins are at: the bits it drives, and the levels of the others.
std::uint8_t pins(std::uint8_t value, std::uint8_t direction, std::uint8_t idle) {
  return static_cast<std::uint8_t>((value & direction) | (idle & ~direction));
}

// A line between the two processors, which take turns: its changes wait here, with their times, until the one that
// listens gets there.
class SerialLine {
public:
  void reset() {
    first_ = 0;
    count_ = 0;
    before_ = true;
    level_ = true;
  }
  void set(std::int64_t time, bool level) {
    if (level == level_) {
      return;
    }
    if (count_ == kRoom) {
      drop();
    }
    changes_[(first_ + count_) % kRoom] = {time, level};
    ++count_;
    level_ = level;
  }
  // The level now, for a look at the pin.
  [[nodiscard]] bool level() const { return level_; }
  // At a time no earlier than the last asked for.
  bool at(std::int64_t time) {
    while (count_ > 0 && changes_[first_].time <= time) {
      drop();
    }
    return before_;
  }

  void sync_state(StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      archive.sync("first", first_);
      archive.sync("count", count_);
      archive.sync("before", before_);
      archive.sync("level", level_);
      for (std::size_t index = 0; index < kRoom; ++index) {
        const std::string number = std::to_string(index);
        archive.sync("time_" + number, changes_[index].time);
        archive.sync("level_" + number, changes_[index].level);
      }
      if (archive.is_reading() && (first_ >= kRoom || count_ > kRoom)) {
        throw StateError("state: the HX-20's serial line is out of range");
      }
    });
  }

private:
  static constexpr std::uint32_t kRoom = 32;
  struct Change {
    std::int64_t time = 0;
    bool level = true;
  };
  void drop() {
    before_ = changes_[first_].level;
    first_ = (first_ + 1) % kRoom;
    --count_;
  }

  std::array<Change, kRoom> changes_{};
  std::uint32_t first_ = 0;
  std::uint32_t count_ = 0;
  bool before_ = true; // the changes still waiting
  bool level_ = true;
};

class Hx20;

struct MainLink {
  static constexpr bool kExternalPage = true;
  Hx20* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void io_write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t direction);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
  void serial_tx_event(bool /*high*/, std::int64_t /*time*/) {} // port_out() has it
  std::uint8_t serial_rx_at(std::int64_t time);
};
struct SlaveLink {
  Hx20* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
  void io_write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t direction);
  void instruction_start(std::uint16_t /*pc*/) {}
  void interrupt_taken(std::uint16_t /*vector*/) {}
  void serial_tx_event(bool /*high*/, std::int64_t /*time*/) {}
  std::uint8_t serial_rx_at(std::int64_t time);
};
using MainCpu = devices::M6801<MainLink, true>;
using SlaveCpu = devices::M6801<SlaveLink, true>;

class Hx20 final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
  friend struct MainLink;
  friend struct SlaveLink;

public:
  explicit Hx20(const CoreCreateParams& params)
      : MachineBase("Epson HX-20", kClockHz, kFrameCycles), main_link_{this}, slave_link_{this}, main_(main_link_),
        slave_(slave_link_), keyboard_(controller_,
                                       hx20::find_country(params.sync_settings.get_string("country"),
                                                          params.sync_settings.get_string("model") == kEuropeanModel),
                                       params.sync_settings.get_string("drives") != "none"),
        printer_(kClockHz), computer_(kClockHz, baud(params)),
        receiver_(static_cast<std::uint32_t>(kClockHz), static_cast<std::uint32_t>(baud(params))),
        serial_slot_(
            {"serial", "RS-232 port (a computer)", {"asc", "bas", "txt"}, true},
            [](std::span<const std::uint8_t>, const std::string&) {},
            [this](std::span<const std::uint8_t> file, const std::string&, bool) { computer_.insert(file); }),
        cartridge_slot_(
            {"cartridge", "ROM cartridge", {"rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (!hx20::RomCartridge::fits(image.size())) {
                throw std::runtime_error("A ROM cartridge holds 8K, 16K or 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) { cartridge_.insert(image); }),
        option_slot_(
            {"option", "Option ROM", {"rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kRomChip) {
                throw std::runtime_error("An option ROM holds up to 8K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) {
              option_rom_.assign(image.begin(), image.end());
              option_rom_.resize(kRomChip, 0); // the empty socket reads 0
            }),
        cassette_({}, no_format, clock_, kClockHz),
        debug_(main_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const std::string model = sync.get_string("model");
    for (const Dump& chip : find_roms(model, sync.get_string("rom")).chips) {
      const auto part = load_rom(params, chip, kRomChip);
      rom_.insert(rom_.end(), part.begin(), part.end());
    }
    slave_rom_ = load_rom(params, kSlaveDump, kSlaveRom);
    option_rom_.assign(kRomChip, 0);
    const std::string kilobytes = sync.get_string("ram");
    ram_.assign(static_cast<std::size_t>(std::stoi(kilobytes)) * 1024, 0);
    save_name_ = model + "-" + kilobytes + "K";
    pixels_.assign(static_cast<std::size_t>(kWidth * kHeight), kPaper);

    cassette_.add_buttons(controller_);
    switch_button_ = controller_.add_button("Power Switch", "Power");
    add_power_buttons();
    bay_.attach(serial_slot_);
    bay_.attach(microcassette_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(cartridge_slot_);
    bay_.attach(option_slot_);

    if (const auto& drives = sync.get_string("drives"); drives != "none") {
      disk_unit_ = std::make_unique<EpsonTf20>(load_rom(params, kDiskUnitDump, EpsonTf20::kRomSize),
                                               EpsonTf20::kFirstAddress, 0);
      disk_unit_->attach(bay_);
      if (drives == "two_tf20") {
        disk_unit_second_ = std::make_unique<EpsonTf20>(load_rom(params, kDiskUnitDump, EpsonTf20::kRomSize),
                                                        EpsonTf20::kSecondAddress, 2);
        disk_unit_second_->attach(bay_);
      }
    }

    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.clear_rows();
    receiver_.clear_printed();
    begin_frame(input);
    keyboard_.sample(input);
    keys_changed();
    cassette_.sample(input);
    turn_switch(input.pressed(switch_button_));
    while (frame_cycle_ < kFrameCycles) {
      step();
    }
    receiver_.advance(main_.cycles());
    if (!powered_ || (control_ & kKeyInterrupt) != 0) {
      polled_ = true; // it waits for its switch, or for a key to interrupt it
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("hx20", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("strobes", strobes_);
      archive.sync("columns", columns_);
      archive.sync("control", control_);
      archive.sync("lcd_data", lcd_data_);
      archive.sync("expansion_rom", expansion_rom_);
      archive.sync("main_port_2", main_port_2_);
      archive.sync("slave_port_2", slave_port_2_);
      archive.sync("slave_port_3", slave_port_3_);
      archive.sync("slave_port_4", slave_port_4_);
      archive.sync("powered", powered_);
      archive.sync("switched_on", switched_on_);
      archive.sync("switch_held", switch_held_);
      archive.sync("alarm", alarm_);
      archive.sync("rtc_part", rtc_part_);
      main_.sync_state(archive);
      archive.section("slave", 1, [&] { slave_.sync_state(archive); });
      to_slave_.sync_state(archive, "to_slave");
      to_main_.sync_state(archive, "to_main");
      rtc_.sync_state(archive);
      for (auto& driver : drivers_) {
        driver.sync_state(archive);
      }
      keyboard_.sync_state(archive);
      printer_.sync_state(archive);
      beeper_.sync_state(archive);
      serial_slot_.sync_state(archive);
      computer_.sync_state(archive);
      receiver_.sync_state(archive);
      microcassette_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
      option_slot_.sync_state(archive);
      cassette_.sync_state(archive);
      if (disk_unit_) {
        disk_unit_->sync_state(archive);
        to_unit_.sync_state(archive, "to_unit");
        from_unit_.sync_state(archive, "from_unit");
        archive.sync("unit_time", unit_time_);
      }
      if (disk_unit_second_) {
        disk_unit_second_->sync_state(archive, "epson_tf20_second");
      }
    });
  }

private:
  static constexpr int kWidth = kColumns + 2 * kMargin;
  static constexpr int kHeight = kRows + 2 * kMargin;
  static constexpr int kDrivers = 6;
  static constexpr int kDriversAcross = 3;

  static int baud(const CoreCreateParams& params) { return std::stoi(params.sync_settings.get_string("baud")); }
  // Its tapes have no format of their own.
  static std::vector<devices::TapeBlock> no_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
    throw devices::TapeFormatError("An HX-20 tape is a WAV or CSW recording");
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(microcassette_);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    if (disk_unit_) {
      offer<DriveActivity>(*disk_unit_);
      offer<DiskInfo>(*disk_unit_);
    }
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    slave_domain_.rebind(std::span<std::uint8_t>(slave_rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(slave_domain_);
  }

  // ---- power and reset ----
  // The battery out and in again.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    rtc_ = {};
    rtc_.set_time(1984, 1, 1, 1, 0, 0, 0);
    rtc_part_ = 0;
    alarm_ = false;
    switched_on_ = true;
    keyboard_.power_on();
    printer_.power_on();
    receiver_.power_on();
    microcassette_.power_on();
    cartridge_.power_on();
    for (auto& driver : drivers_) {
      driver.reset();
    }
    release_lines();
    main_.power_on();
    slave_.power_on();
    powered_ = true;
    if (disk_unit_) {
      to_unit_.reset();
      from_unit_.reset();
      unit_time_ = slave_.cycles();
      disk_unit_->power_on();
    }
    if (disk_unit_second_) {
      disk_unit_second_->power_on();
    }
  }

  // The button at the side, and what the switch or the clock's alarm do. The memory stays.
  void reset_line() override {
    release_lines();
    main_.reset();
    slave_.reset();
    powered_ = true;
  }

  // Everything the two processors drive, as while they are held in reset.
  void release_lines() {
    strobes_ = 0xFF;
    lcd_data_ = 0;
    expansion_rom_ = false;
    keys_changed();
    write_control(0);
    to_slave_.reset();
    to_main_.reset();
    main_port_2(0, 0);
    slave_port_1(0, 0);
    slave_port_2(0, 0);
    slave_port_3(0, 0);
    slave_port_4(0, 0);
  }

  void turn_switch(bool pressed) {
    if (pressed && !switch_held_) {
      switched_on_ = !switched_on_;
      if (switched_on_ && !powered_) {
        reset_line();
      }
    }
    switch_held_ = pressed;
  }

  // The slave does it, once the main processor has put everything away.
  void turn_off() {
    powered_ = false;
    alarm_ = rtc_.irq();
    release_lines();
  }

  // ---- the clock ----
  void step() {
    if (!powered_) {
      constexpr int kOffCycles = 64;
      if (disk_unit_) { // which has a switch of its own
        for (int cycle = 0; cycle < kOffCycles; ++cycle) {
          disk_unit_->run_clock(true, true);
        }
      }
      if (disk_unit_second_) {
        for (int cycle = 0; cycle < kOffCycles; ++cycle) {
          disk_unit_second_->run_clock(true, true);
        }
      }
      advance_clock(kOffCycles);
      run_calendar(kOffCycles);
      const bool alarm = rtc_.irq();
      if (alarm && !alarm_) {
        reset_line();
      }
      alarm_ = alarm;
      return;
    }
    if (main_.cycles() < slave_.cycles()) {
      main_.flush_serial_rx(main_.cycles());
      const bool key = (control_ & kKeyInterrupt) != 0 && key_down();
      main_.set_irq(rtc_.irq() || key || !switched_on_);
      run_calendar(main_.step());
      return;
    }
    slave_.flush_serial_rx(slave_.cycles());
    const int cycles = slave_.step();
    advance_clock(cycles);
    printer_.advance(cycles);
    microcassette_.advance(cycles);
    computer_.advance(cycles);
    run_disk_unit();
    slave_.set_tin(slave_input());
    if ((slave_port_3_ & kPowerOff) != 0) {
      turn_off();
    }
  }

  // The disk unit's line has the processors' clock, sixteen to a bit.
  void run_disk_unit() {
    static_assert(EpsonTf20::kSerialHz == kClockHz);
    const bool select = (control_ & kUnitSelect) != 0;
    for (; disk_unit_ && unit_time_ < slave_.cycles(); ++unit_time_) {
      const bool sent = to_unit_.at(unit_time_);
      disk_unit_->run_clock(sent, select);
      bool answer = disk_unit_->send_line();
      if (disk_unit_second_) { // it hangs on the first: both hear everything, and the one that is meant answers
        disk_unit_second_->run_clock(sent, select);
        answer = answer && disk_unit_second_->send_line();
      }
      from_unit_.set(unit_time_, answer);
    }
  }

  void run_calendar(int cycles) {
    // 614,400 cycles are a million microseconds.
    constexpr int kMicroseconds = 625;
    constexpr int kCycles = 384;
    rtc_part_ += cycles * kMicroseconds;
    if (rtc_part_ >= kCycles) {
      rtc_.advance(rtc_part_ / kCycles);
      rtc_part_ %= kCycles;
    }
  }

  // ---- the keyboard ----
  void keys_changed() { columns_ = keyboard_.read(strobes_); }
  // Column 9, the shifts and the switches, doesn't interrupt.
  [[nodiscard]] bool key_down() const {
    constexpr std::uint16_t kKeys = 0x1FF;
    return (columns_ & kKeys) != kKeys;
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek_memory(std::uint16_t address) const {
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    if (const auto at = ram_at(address)) {
      return ram_[*at];
    }
    return address >= kOptionBase ? option_rom_[address - kOptionBase] : 0xFF;
  }
  [[nodiscard]] std::optional<std::size_t> ram_at(std::uint16_t address) const {
    const bool there = address >= kRamStart && address < ram_.size() && (address < kExpansionBase || !expansion_rom_);
    return there ? std::optional<std::size_t>(address) : std::nullopt;
  }

  // The debugger's view, which changes nothing.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    std::uint8_t value = 0;
    if (main_.peek_internal(address, value)) {
      return value;
    }
    if (address >= kRamStart) {
      return peek_memory(address);
    }
    if (address >= kClockBase) {
      auto chip = rtc_;
      chip.set_address(static_cast<std::uint8_t>(address - kClockBase));
      return chip.read();
    }
    switch (address) {
    case 0x22: return static_cast<std::uint8_t>(columns_ & 0xFF);
    case 0x28: return status();
    default: return 0xFF;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (main_.poke_internal(address, value)) {
      return;
    }
    if (const auto at = ram_at(address)) {
      ram_[*at] = value;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (address >= kRamStart) {
      return peek_memory(address);
    }
    if (address >= kClockBase) {
      rtc_.set_address(static_cast<std::uint8_t>(address - kClockBase));
      return rtc_.read();
    }
    switch (address) {
    case 0x22: polled_ = true; return static_cast<std::uint8_t>(columns_ & 0xFF);
    case 0x28: polled_ = true; return status();
    case 0x2A:
    case 0x2B: clock_lcd(); return 0xFF;
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33: switch_bank(address); return 0xFF;
    default: return 0xFF;
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (const auto at = ram_at(address)) {
      ram_[*at] = value;
      return;
    }
    if (address >= kRamStart) {
      return;
    }
    if (address >= kClockBase) {
      rtc_.set_address(static_cast<std::uint8_t>(address - kClockBase));
      rtc_.write(value);
      return;
    }
    switch (address) {
    case 0x20:
      strobes_ = value;
      keys_changed();
      break;
    case 0x26: write_control(value); break;
    case 0x2A:
    case 0x2B: lcd_data_ = value; break;
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33: switch_bank(address); break;
    default: break;
    }
  }

  // The expansion unit's latch follows the address, on a read or a write.
  void switch_bank(std::uint16_t address) { expansion_rom_ = (address & 2) == 0; }

  // ---- the main processor's ports ----
  [[nodiscard]] std::uint8_t status() const {
    const auto keys = static_cast<std::uint8_t>((columns_ >> 8) & 3);
    const bool ready = std::all_of(drivers_.begin(), drivers_.end(), [](const auto& driver) { return driver.output(); });
    return static_cast<std::uint8_t>(0x3C | keys | (switched_on_ ? kSwitchedOn : 0) | (ready ? kLcdReady : 0));
  }

  void write_control(std::uint8_t value) {
    control_ = value;
    const int select = value & kLcdSelect;
    for (int index = 0; index < kDrivers; ++index) {
      auto& driver = drivers_[static_cast<std::size_t>(index)];
      driver.set_selected(index + 1 == select);
      driver.set_command((value & kLcdCommand) != 0);
    }
    cartridge_.set_count_clock((value & kBayClock1) != 0);
    cartridge_.set_shift_clock((value & kBayClock2) != 0);
  }

  // A read of the LCD's address is a pulse of its clock, with the next bit of what was written there.
  void clock_lcd() {
    for (auto& driver : drivers_) {
      driver.clock((lcd_data_ & 1) != 0);
    }
    lcd_data_ >>= 1;
  }

  std::uint8_t main_port_in(int port) {
    switch (port) {
    case 0: {
      // Data set ready and clear to send are low while a computer is at the other end of the cable, as one always is.
      constexpr std::uint8_t kExternalInterrupt = 0x08; // none
      constexpr std::uint8_t kPowerGood = 0x10;
      constexpr std::uint8_t kNoKey = 0x20;
      constexpr std::uint8_t kPeripheral = 0x40; // the disk unit's line, high at rest
      constexpr std::uint8_t kBay = 0x80;
      const bool bay = cartridge_.inserted() ? cartridge_.output() : microcassette_.counter_line();
      const bool answer =
          !disk_unit_ || disk_unit_->answer_line() || (disk_unit_second_ && disk_unit_second_->answer_line());
      return static_cast<std::uint8_t>(kExternalInterrupt | kPowerGood | (key_down() ? 0 : kNoKey) |
                                       (answer ? kPeripheral : 0) | (bay ? kBay : 0));
    }
    case 1: {
      constexpr std::uint8_t kMode = 0x80; // 4, latched at reset
      constexpr std::uint8_t kFlag = 0x04;
      constexpr std::uint8_t kReceive = 0x08;
      const bool receive = slave_selected() ? to_main_.level() : from_unit_.level();
      return static_cast<std::uint8_t>(kMode | ((slave_port_3_ & kSlaveFlag) != 0 ? kFlag : 0) |
                                       (receive ? kReceive : 0));
    }
    default: return 0xFF;
    }
  }

  [[nodiscard]] bool slave_selected() const {
    constexpr std::uint8_t kSlave = 0x04;
    return (main_port_2_ & kSlave) != 0;
  }

  void main_port_2(std::uint8_t value, std::uint8_t direction) {
    constexpr std::uint8_t kTransmit = 0x10;
    main_port_2_ = pins(value, direction, 0xFF);
    const bool level = (main_port_2_ & kTransmit) != 0;
    to_slave_.set(main_.cycles(), !slave_selected() || level);
    to_unit_.set(main_.cycles(), slave_selected() || level);
    send_line();
  }

  // RS-232's TXD is the main processor's, but the slave has its driver's power.
  void send_line() {
    constexpr std::uint8_t kSerialData = 0x02;
    const bool powered = (slave_port_3_ & kSerialPower) != 0;
    receiver_.line(main_.cycles(), !powered || (main_port_2_ & kSerialData) != 0);
  }

  // ---- the slave's ports ----
  // Port 2's bit 0, which is also the timer's input.
  [[nodiscard]] bool slave_input() const {
    constexpr std::uint8_t kBaySelected = 0x20;
    if ((slave_port_4_ & kBaySelected) == 0) {
      return computer_.level();
    }
    return !cartridge_.inserted() && microcassette_.data_line();
  }

  std::uint8_t slave_port_in(int port) {
    switch (port) {
    case 0: {
      constexpr std::uint8_t kLineEnd = 0x40; // low for it
      constexpr std::uint8_t kTiming = 0x80;
      return static_cast<std::uint8_t>((printer_.line_end() ? 0 : kLineEnd) | (printer_.timing() ? kTiming : 0));
    }
    case 1: {
      constexpr std::uint8_t kMode = 0xE0; // 7, latched at reset
      constexpr std::uint8_t kReceive = 0x08;
      return static_cast<std::uint8_t>(kMode | (slave_input() ? 1 : 0) | (to_slave_.level() ? kReceive : 0));
    }
    case 2: return cassette_.ear() ? kTapeIn : 0;
    default: {
      // Carrier detect is low: there is one.
      constexpr std::uint8_t kSense = 0x40;
      const bool sense = !cartridge_.inserted() && microcassette_.sense_line();
      return static_cast<std::uint8_t>(((control_ & kBayClock2) != 0 ? 1 : 0) | (sense ? kSense : 0));
    }
    }
  }

  void slave_port_1(std::uint8_t value, std::uint8_t direction) {
    constexpr std::uint8_t kMotorOff = 0x10;
    constexpr std::uint8_t kSpeaker = 0x20;
    const std::uint8_t out = pins(value, direction, kMotorOff);
    // The port has them the other way round, the rightmost head in bit 0.
    std::uint8_t heads = 0;
    for (int head = 0; head < devices::EpsonM160::kHeads; ++head) {
      const int bit = devices::EpsonM160::kHeads - 1 - head;
      heads = static_cast<std::uint8_t>(heads | (((out >> bit) & 1) << head));
    }
    printer_.set_heads(heads);
    printer_.set_motor((out & kMotorOff) == 0);
    beeper_.set_level(synth_, sound_time(), (out & kSpeaker) != 0);
  }

  void slave_port_2(std::uint8_t value, std::uint8_t direction) {
    constexpr std::uint8_t kBayData = 0x02;
    constexpr std::uint8_t kTransmit = 0x10;
    slave_port_2_ = pins(value, direction, kTransmit);
    microcassette_.set_write_data((slave_port_2_ & kBayData) != 0);
    to_main_.set(slave_.cycles(), (slave_port_2_ & kTransmit) != 0);
  }

  void slave_port_3(std::uint8_t value, std::uint8_t direction) {
    slave_port_3_ = pins(value, direction, kRecorderOff | kNotRequestToSend);
    cassette_.motor((slave_port_3_ & kRecorderOff) == 0);
    cassette_.output((slave_port_3_ & kTapeOut) != 0);
    computer_.set_lines((slave_port_3_ & kSerialPower) != 0, (slave_port_3_ & kNotRequestToSend) == 0);
    send_line();
  }

  void slave_port_4(std::uint8_t value, std::uint8_t direction) {
    constexpr std::uint8_t kBrake = 0x02;
    constexpr std::uint8_t kBay4 = 0x04;
    constexpr std::uint8_t kBay3 = 0x08;
    constexpr std::uint8_t kBay2 = 0x10;
    slave_port_4_ = pins(value, direction, 0);
    printer_.set_brake((slave_port_4_ & kBrake) != 0);
    const bool bay2 = (slave_port_4_ & kBay2) != 0;
    const bool bay3 = (slave_port_4_ & kBay3) != 0;
    const bool bay4 = (slave_port_4_ & kBay4) != 0;
    microcassette_.set_power(bay4 && !cartridge_.inserted());
    microcassette_.set_command_data(bay3);
    microcassette_.set_clock(bay2);
    cartridge_.set_power(bay3);
    cartridge_.set_counter_clear(bay2);
    cartridge_.set_shift_enable(bay4);
  }

  // ---- the picture ----
  [[nodiscard]] bool lit(int column, int row) const {
    using Driver = devices::Upd7227;
    const int index = (row / Driver::kRows) * kDriversAcross + column / Driver::kColumns;
    return drivers_[static_cast<std::size_t>(index)].lit(column % Driver::kColumns, row % Driver::kRows);
  }
  void draw() {
    for (int row = 0; row < kRows; ++row) {
      std::uint32_t* line = pixels_.data() + (row + kMargin) * kWidth + kMargin;
      for (int column = 0; column < kColumns; ++column) {
        line[column] = powered_ && lit(column, row) ? kInk : kPaper;
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"hx20"}; }

  // A printer on the RS-232 port gets characters, and the machine's own prints dots.
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return receiver_.printed(); }
  [[nodiscard]] int dot_width() const override { return devices::EpsonM160::kDots; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return printer_.rows(); }

  // What the battery keeps: the memory, the main processor's own and the clock.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_);
    for (std::size_t byte = 0; byte < kInternalRam; ++byte) {
      kept.push_back(peek(static_cast<std::uint16_t>(kInternalRam + byte)));
    }
    for (std::size_t reg = 0; reg < kClockRegisters; ++reg) {
      kept.push_back(peek(static_cast<std::uint16_t>(kClockBase + reg)));
    }
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    power_on();
    if (data.size() != ram_.size() + kInternalRam + kClockRegisters) {
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    data = data.subspan(ram_.size());
    for (std::size_t byte = 0; byte < kInternalRam; ++byte) {
      main_.poke_internal(static_cast<std::uint16_t>(kInternalRam + byte), data[byte]);
    }
    data = data.subspan(kInternalRam);
    // Register B first: it says how the time is written.
    constexpr std::size_t kRegisterB = 11;
    constexpr std::size_t kRegisterC = 12;
    constexpr std::size_t kRegisterD = 13;
    const auto put = [&](std::size_t reg) {
      rtc_.set_address(static_cast<std::uint8_t>(reg));
      rtc_.write(data[reg]);
    };
    put(kRegisterB);
    for (std::size_t reg = 0; reg < kClockRegisters; ++reg) {
      if (reg != kRegisterB && reg != kRegisterC && reg != kRegisterD) {
        put(reg);
      }
    }
  }

  static constexpr std::uint16_t kClockBase = 0x40;

  MainLink main_link_;
  SlaveLink slave_link_;
  MainCpu main_;
  SlaveCpu slave_;
  SerialLine to_slave_;
  SerialLine to_main_;
  std::unique_ptr<EpsonTf20> disk_unit_;
  std::unique_ptr<EpsonTf20> disk_unit_second_;
  SerialLine to_unit_;
  SerialLine from_unit_;
  std::int64_t unit_time_ = 0;
  devices::Mc146818 rtc_;
  std::array<devices::Upd7227, kDrivers> drivers_;
  hx20::Keyboard keyboard_;
  devices::EpsonM160 printer_;
  hx20::SerialComputer computer_;
  devices::SerialPrinter receiver_;
  hx20::RomCartridge cartridge_;
  ImageSlot serial_slot_;
  hx20::Microcassette microcassette_;
  ImageSlot cartridge_slot_;
  ImageSlot option_slot_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"speaker"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> slave_rom_;
  std::vector<std::uint8_t> option_rom_;
  std::vector<std::uint8_t> ram_; // from address 0; its first 256 bytes are never seen
  std::vector<std::uint32_t> pixels_;
  std::string save_name_;
  std::size_t switch_button_ = 0;

  std::uint8_t strobes_ = 0xFF;
  std::uint16_t columns_ = 0x3FF;
  std::uint8_t control_ = 0;
  std::uint8_t lcd_data_ = 0;
  bool expansion_rom_ = false; // the expansion unit's sockets are in, not its RAM
  std::uint8_t main_port_2_ = 0xFF;
  std::uint8_t slave_port_2_ = 0;
  std::uint8_t slave_port_3_ = 0;
  std::uint8_t slave_port_4_ = 0;
  bool powered_ = true;
  bool switched_on_ = true;
  bool switch_held_ = false;
  bool alarm_ = false; // the clock's interrupt when last seen, while the machine is off
  int rtc_part_ = 0;

  Hd6301Debug<MainCpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain slave_domain_{"Slave ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t MainLink::read(std::uint16_t address) {
  if (!machine_->main_.opcode_fetch()) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read(address);
}
void MainLink::write(std::uint16_t address, std::uint8_t value) {
  if (address < kRamStart) {
    machine_->debug_.port_write(address, value);
  } else {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t MainLink::port_in(int port) { return machine_->main_port_in(port); }
void MainLink::port_out(int port, std::uint8_t value, std::uint8_t direction) {
  if (port == 1) {
    machine_->main_port_2(value, direction);
  }
}
void MainLink::instruction_start(std::uint16_t pc) { machine_->debug_.instruction(pc); }
void MainLink::interrupt_taken(std::uint16_t /*vector*/) { machine_->debug_.interrupt(); }
std::uint8_t MainLink::serial_rx_at(std::int64_t time) {
  const bool slave = machine_->to_main_.at(time), unit = machine_->from_unit_.at(time);
  return (machine_->slave_selected() ? slave : unit) ? 1 : 0;
}

std::uint8_t SlaveLink::read(std::uint16_t address) {
  return address >= kSlaveRomBase ? machine_->slave_rom_[address - kSlaveRomBase] : 0xFF;
}
std::uint8_t SlaveLink::port_in(int port) { return machine_->slave_port_in(port); }
void SlaveLink::port_out(int port, std::uint8_t value, std::uint8_t direction) {
  switch (port) {
  case 0: machine_->slave_port_1(value, direction); break;
  case 1: machine_->slave_port_2(value, direction); break;
  case 2: machine_->slave_port_3(value, direction); break;
  default: machine_->slave_port_4(value, direction); break;
  }
}
std::uint8_t SlaveLink::serial_rx_at(std::int64_t time) { return machine_->to_slave_.at(time) ? 1 : 0; }

class Hx20Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"hx20", "Epson HX-20", "As sold, with 16K and the American keyboard.", {{"model", std::string("HX20")}}},
        {"hx20-32k",
         "Epson HX-20, 32K",
         "With the expansion unit's 16K, for the longer programs.",
         {{"model", std::string("HX20")}, {"ram", std::string("32")}}},
        {"hx20-tf20",
         "Epson HX-20 with a TF-20",
         "With the expansion unit's 16K and two 5.25\" drives. BASIC loads Disk BASIC from the system disk in the "
         "first.",
         {{"model", std::string("HX20")}, {"ram", std::string("32")}, {"drives", std::string("tf20")}}},
        {"hx20e",
         "Epson HX-20, German",
         "As sold in mainland Europe, with its own ROM and keyboards.",
         {{"model", std::string("HX20E")}, {"country", std::string("germany")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"hx20",
                                "",
                                "HX-20",
                                "Epson HX-20",
                                "Vitrine contributors",
                                "Epson's notebook computer, with Microsoft BASIC in ROM, a display of four lines by "
                                "twenty characters, a printer and a microcassette drive. To set it up the first time, "
                                "hold CTRL and press @, then type the date and time and press RETURN.",
                                "Epson",
                                1982};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"HX20", "two Hitachi HD6301s, 614 kHz", "NEC uPD7227, 120x32 LCD", "beeper", "16K or 32K",
         "Microcassettes, cassettes, 5.25\" disk (TF-20), ROM cartridge, option ROM, serial port, printer"},
        {"HX20E", "two Hitachi HD6301s, 614 kHz", "NEC uPD7227, 120x32 LCD", "beeper", "16K or 32K",
         "Microcassettes, cassettes, 5.25\" disk (TF-20), ROM cartridge, option ROM, serial port, printer"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "HX20",
                      {{"HX20", "Epson HX-20 (1982)"}, {"HX20E", "Epson HX-20, European (1983)"}});
      schema.add_enum("ram", "RAM", "Kept by the battery. The second 16K is the expansion unit's.", "16",
                      {{"16", "16K"}, {"32", "32K, with the expansion unit"}});
      schema.add_enum("country", "Keyboard",
                      "The machine's switches: its keys and characters. The European ROM has Norway, France, Germany, "
                      "Sweden and Denmark; the other has all but Norway, and no ASCII ones.",
                      "usa",
                      {{"usa", "USA"},
                       {"england", "England"},
                       {"france", "France"},
                       {"germany", "Germany"},
                       {"denmark", "Denmark"},
                       {"sweden", "Sweden"},
                       {"italy", "Italy"},
                       {"spain", "Spain"},
                       {"norway", "Norway"},
                       {"france_ascii", "France, ASCII"},
                       {"germany_ascii", "Germany, ASCII"},
                       {"sweden_ascii", "Sweden, ASCII"}});
      schema.add_enum("rom", "ROM", "The European machine has 1.1 only.", "1.1", {{"1.1", "1.1"}, {"1.0", "1.0"}});
      schema.add_enum(
          "drives", "Disk drives",
          "What is on the high-speed serial line. The TF-20 starts from the system disk in its first drive, and a "
          "second one from a system disk of its own.",
          "none", {{"none", "None"}, {"tf20", "TF-20 (two 5.25\" drives)"}, {"two_tf20", "Two TF-20s (four drives)"}});
      schema.add_enum("baud", "Serial speed",
                      "The computer's on the RS-232 port, with eight bits and no parity: LOAD\"COM0:(68N2F)\" for 4800.",
                      "4800",
                      {{"300", "300 baud"},
                       {"600", "600 baud"},
                       {"1200", "1200 baud"},
                       {"2400", "2400 baud"},
                       {"4800", "4800 baud"}});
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
      const auto add = [&](const Dump& dump, std::size_t size) {
        const bool known = std::any_of(list.begin(), list.end(), [&](const auto& other) { return other.id == dump.id; });
        if (!known) {
          list.push_back({dump.id, std::string("HX-20: ") + dump.name, false, {{dump.sha1, size, dump.name}}});
        }
      };
      add(kSlaveDump, kSlaveRom);
      add(kDiskUnitDump, EpsonTf20::kRomSize);
      for (const RomSet& set : kRomSets) {
        for (const Dump& chip : set.chips) {
          add(chip, kRomChip);
        }
      }
      for (const Dump& chip : kEuropeanRoms.chips) {
        add(chip, kRomChip);
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"country"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"country", std::string(model == kEuropeanModel ? "germany" : "usa")}};
  }

  std::map<std::string, std::string> default_bindings() const override { return hx20::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Hx20>(params); }
};

} // namespace

const CoreFactory& hx20_factory() {
  static const Hx20Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
