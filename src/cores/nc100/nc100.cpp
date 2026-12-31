// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Wilbert Pol, Kevin Thacker, Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/nc.cpp (GPL-2.0-or-later): the NC200's ports, its interrupts' bits and the known
//               ROMs. The rest was written from Cliff Lawson's I/O specification of the NC100.

// The Amstrad Notepad computers: the NC100 (1992), the NC150 with twice its memory, sold in France and Italy, and the
// NC200 (1993), with a larger display that folds up and a 3.5" disk drive. A CMOS Z80, a gate array, an LCD, and memory
// that a battery keeps:
//
//   port 00      where in the first 64K of RAM the display is
//   port 10-13   what each 16K of the address space holds: ROM, RAM or the memory card, and which 16K of it
//   port 20      the card's wait states; NC200: the disk's motor and the controller's TC
//   port 30      serial speed, the printer's strobe, the card's attribute memory
//   port 40      the printer's data; port 80 the NC200's printer busy
//   port 50-53   two tone channels
//   port 60, 90  the interrupts' mask and status: the keyboard's scan, 100 times a second, is one
//   port 70      power off; NC200: the display's light
//   port A0      the card and the batteries
//   port B0-B9   the keyboard
//   port C0-C1   the uPD71051 serial chip
//   port D0-DF   the clock: a TC8521, or the NC200's MC146818 at D0 and D1
//   port E0-E1   the NC200's uPD765A
//
// See docs/nc100.md.

#include "cores/nc100/nc100.h"

#include "cores/nc100/keyboard.h"
#include "cores/nc100/legends.h"
#include "cores/nc100/memory_card.h"
#include "cores/nc100/tones.h"
#include "cores/nc100/xmodem_sender.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/rtc/rp5c01/rp5c01.h"

#include <algorithm>
#include <array>
#include <charconv>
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
using nc100::Country;

// Russell Marks measured 4.606 MHz on an NC100, whose data sheet says 6: this is the nearest that divides into the
// serial port's clock, as a machine with one crystal would have it.
constexpr int kClockHz = 4'608'000;
constexpr int kFramesPerSecond = 50; // the LCD's own rate isn't known
constexpr int kFrameCycles = kClockHz / kFramesPerSecond;
constexpr int kScanCycles = kClockHz / 100;            // the keyboard's
constexpr int kServiceCycles = 32;                     // how often everything but the processor is brought up to date
constexpr int kSlowestSerialPeriod = 1920;             // 16 clocks to a bit at 150 baud
constexpr int kDiskInterruptDelay = kClockHz / 10'000; // MAME's: without it the ROM misses the interrupt

constexpr std::size_t kBankSize = 16 * 1024;

// The interrupts' bits, which the NC200 moved.
constexpr std::uint8_t kKeyScan = 0x08;
constexpr std::uint8_t kNc100Receive = 0x01;
constexpr std::uint8_t kNc100Transmit = 0x02;
constexpr std::uint8_t kNc100PrinterAck = 0x04;
constexpr std::uint8_t kNc200PrinterAck = 0x01;
constexpr std::uint8_t kNc200Receive = 0x04;
constexpr std::uint8_t kNc200PowerButton = 0x10;
constexpr std::uint8_t kNc200Disk = 0x20;
constexpr std::uint8_t kNc200DiskChange = 0x40;

// Port 30.
constexpr std::uint8_t kPrinterStrobe = 0x40; // low while it strobes
constexpr std::uint8_t kSerialOff = 0x08;     // the UART held in reset, its clock stopped

struct SystemRom {
  const char* id; // the setting's value
  const char* model;
  const char* firmware;
  const char* label;
  const char* sha1;
  std::size_t size;
  Country country;
};
constexpr std::size_t kSmallRom = 256 * 1024;
constexpr std::size_t kLargeRom = 512 * 1024;
constexpr SystemRom kSystems[] = {
    {"1.06", "NC100", "nc100.v106", "NC100, 1.06, British", "ff030dd334ca867d620ee4a94b142ef0d93b69b6", kSmallRom,
     Country::British},
    {"1.00", "NC100", "nc100.v100", "NC100, 1.00, British", "ce217d5a298b959ccc3d7bc5c93b1dba043f1339", kSmallRom,
     Country::British},
    {"de", "NC100", "nc100.de", "NC100, German", "2efb26911832bf1456d76d2508e24c0733dc216d", kSmallRom,
     Country::German},
    {"dk", "NC100", "nc100.dk", "NC100, Danish", "30321011384c5e10204b9a837430c36fc63580d2", kSmallRom,
     Country::Danish},
    {"sv", "NC100", "nc100.sv", "NC100, Swedish", "1ca716c46400e2acfc4665c8e12acc3762f1e401", kSmallRom,
     Country::Swedish},
    {"fr", "NC150", "nc100.nc150fr", "NC150, French", "f141d409dc72dc1e6662c21a147231c4df3be6b8", kLargeRom,
     Country::French},
    {"it", "NC150", "nc100.nc150it", "NC150, Italian", "67eb6bce0b0d4668401d9c8f5a900dc6bd135c21", kLargeRom,
     Country::Italian},
    {"2.02", "NC200", "nc100.nc200v202", "NC200, 2.02", "d849fb808a84b6f73a7d5d2676d35c3629809764", kLargeRom,
     Country::British},
    {"2.01", "NC200", "nc100.nc200v201", "NC200, 2.01", "fb5c93b0a3e199202c6a12548d2617f7a09bae47", kLargeRom,
     Country::British},
};

// The ROM chosen, or the model's first where that one is another model's.
const SystemRom& find_system(const SettingsValues& sync) {
  const std::string& model = sync.get_string("model");
  const std::string& rom = sync.get_string("rom");
  const SystemRom* first = nullptr;
  for (const SystemRom& system : kSystems) {
    if (model != system.model) {
      continue;
    }
    if (rom == system.id) {
      return system;
    }
    first = first != nullptr ? first : &system;
  }
  if (first == nullptr) {
    throw std::runtime_error("NC100: no such model: " + model);
  }
  return *first;
}

struct DateTime {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
};
// "YYYY-MM-DD HH:MM:SS"
std::optional<DateTime> parse_date_time(std::string_view text) {
  constexpr std::size_t kLength = 19;
  if (text.size() != kLength) {
    return std::nullopt;
  }
  const auto number = [&](std::size_t at, std::size_t digits) {
    int value = -1;
    const char* end = text.data() + at + digits;
    return std::from_chars(text.data() + at, end, value).ptr == end ? value : -1;
  };
  const DateTime out{number(0, 4), number(5, 2), number(8, 2), number(11, 2), number(14, 2), number(17, 2)};
  const bool valid = out.year >= 1980 && out.year < 2080 && out.month >= 1 && out.month <= 12 && out.day >= 1 &&
                     out.day <= 31 && out.hour >= 0 && out.hour < 24 && out.minute >= 0 && out.minute < 60 &&
                     out.second >= 0 && out.second < 60;
  return valid ? std::optional<DateTime>(out) : std::nullopt;
}
// 1 for Sunday to 7, as the MC146818 counts them (Sakamoto's method).
int day_of_week(const DateTime& date) {
  constexpr int kMonths[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int year = date.month < 3 ? date.year - 1 : date.year;
  return (year + year / 4 - year / 100 + year / 400 + kMonths[date.month - 1] + date.day) % 7 + 1;
}

// The displays, which are photographed with their light on and off in docs/nc100.md's sources.
constexpr int kLcdWidth = 480;
constexpr int kLcdBytes = 64; // a row's, of which the last four aren't shown
constexpr int kMargin = 8;    // the glass round the dots
constexpr int kFullWidth = kLcdWidth + 2 * kMargin;
struct Glass {
  std::uint32_t clear;
  std::uint32_t dark;
};
constexpr Glass kReflective = {0xFFAEB993, 0xFF43597F};
constexpr Glass kLit = {0xFF8CC4BC, 0xFF234C86};

constexpr devices::DiskGeometry kDiskGeometry = {80, 2, 9, 512, 1, 80};
constexpr DiskMechanism kDiskMechanism = {devices::FloppyDriveProfile::kFloppy35, "3.5inch", false, 0, 1};

class NC100;

struct Link {
  NC100* machine_;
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

class NC100 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link;

public:
  explicit NC100(const CoreCreateParams& params)
      : MachineBase("Amstrad " + params.sync_settings.get_string("model"), kClockHz, kFrameCycles),
        system_(find_system(params.sync_settings)), nc200_(params.sync_settings.get_string("model") == "NC200"),
        cpu_(Link{this}), keyboard_(controller_, system_.country, nc200_), card_slot_([this] { card_ = nullptr; }),
        serial_slot_(
            {"serial", "Serial port (a computer, XMODEM)", {"txt", "bas"}, true},
            [](std::span<const std::uint8_t>, const std::string&) {},
            [this](std::span<const std::uint8_t> file, const std::string&, bool) { sender_.insert(file); }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    battery_low_ = sync.get_string("battery") == "low";
    auto rom = params.firmware ? params.firmware(system_.firmware) : std::nullopt;
    if (!rom || rom->empty() || rom->size() % kBankSize != 0 || rom->size() > system_.size) {
      throw std::runtime_error("The " + sync.get_string("model") + " needs its firmware (" + system_.firmware +
                               "): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    const auto date = parse_date_time(sync.get_string("clock"));
    if (!date) {
      throw std::runtime_error("The clock's start must be a date and time from 1980 to 2079, as 1992-10-01 09:00:00.");
    }
    date_ = *date;
    date_text_ = sync.get_string("clock");
    ram_.assign((sync.get_string("model") == "NC100" ? 64 : 128) * std::size_t{1024}, 0);
    save_name_ = sync.get_string("model") + "-" + system_.id;
    if (const std::string size = sync.get_string("card"); size != "none") {
      fitted_.emplace(static_cast<std::size_t>(std::stoi(size)) * 1024);
      save_name_ += "-card" + size;
    }
    height_ = nc200_ ? 128 : 64;
    pixels_.assign(static_cast<std::size_t>(kFullWidth) * static_cast<std::size_t>(height_ + 2 * kMargin),
                   kReflective.clear);

    on_button_ = controller_.add_button("On/Off", "Power");
    add_power_buttons();
    bay_.attach(card_slot_);
    if (nc200_) {
      disk_ = std::make_unique<Upd765Station>(kDiskGeometry, std::vector<std::string>{"img", "ima", "dsk"}, kClockHz,
                                              kDiskMechanism);
      // The controller's READY is tied, as the disk's motor is switched by a port and not by a drive's own logic.
      disk_->controller().ready_tied = true;
      disk_->attach(bay_);
    }
    bay_.attach(serial_slot_);
    offer_services();
    put_settings(params.settings);
    uart_.set_data_set_ready(true);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    begin_frame(input);
    keyboard_.sample(input);
    press_on_button(input.pressed(on_button_));
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_service_) {
        service();
      }
      if (on_ && !reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    tones_.run_to(synth_, clock_, clock_ - frame_cycle_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int height = height_ + 2 * kMargin;
    return {pixels_.data(), kFullWidth, height, kFullWidth, kFullWidth, height, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tones_.set_volume(static_cast<int>(settings.get_int("volume")) / 2); // there are two
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("nc100", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("on", on_);
      archive.sync("on_held", on_held_);
      archive.sync("turned_on", turned_on_);
      archive.sync_array("banks", std::span(banks_));
      archive.sync("display", display_);
      archive.sync("card_control", card_control_);
      archive.sync("control", control_);
      archive.sync("power", power_);
      archive.sync("mask", mask_);
      archive.sync("status", status_);
      archive.sync("receive", receive_);
      archive.sync("transmit", transmit_);
      archive.sync("next_service", next_service_);
      archive.sync("next_scan", next_scan_);
      archive.sync("serial_caught_up", serial_caught_up_);
      archive.sync("serial_part", serial_part_);
      archive.sync("serial_clock", serial_clock_);
      archive.sync("sender_due", sender_due_);
      cpu_.sync_state(archive);
      uart_.sync_state(archive);
      tones_.sync_state(archive);
      printer_.sync_state(archive);
      serial_slot_.sync_state(archive); // first: another file rewinds the sender
      sender_.sync_state(archive);
      if (nc200_) {
        mc146818_.sync_state(archive);
        archive.sync("disk_interrupt", disk_interrupt_);
        archive.sync("disk_due", disk_due_);
        archive.sync("disk_changed", disk_changed_);
        archive.sync("disk_cylinder", disk_cylinder_);
        disk_->sync_state(archive);
      } else {
        rp5c01_.sync_state(archive);
      }
      if (fitted_) {
        fitted_->sync_state(archive);
      }
      card_slot_.sync_state(archive);
    });
    if (archive.is_reading()) {
      disk_in_ = nc200_ ? disk_->drive(0).disk.get() : nullptr;
      map_memory();
    }
  }

private:
  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    offer<SaveRam>(*this);
    if (disk_) {
      light_.emplace(*disk_);
      offer<DriveLight>(*light_);
      offer<DriveActivity>(*disk_);
      offer<DiskInfo>(*disk_);
    }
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
    if (nc200_) {
      mc146818_ = devices::Mc146818{};
      mc146818_.set_time(date_.year, date_.month, date_.day, day_of_week(date_), date_.hour, date_.minute,
                         date_.second);
    } else {
      rp5c01_ = devices::Rp5c01{};
      rp5c01_.start(date_text_);
    }
    sender_.rewind();
    reset_line();
  }

  // The reset button, and what the machine does when it is turned on.
  void reset_line() override {
    on_ = true;
    banks_.fill(0);
    display_ = 0;
    card_control_ = 0x80;
    power_ = 0x01;
    mask_ = 0;
    status_ = 0;
    control_ = 0xFF;
    uart_.reset();
    receive_ = false;
    transmit_ = false;
    tones_.reset();
    if (disk_) {
      disk_->reset(clock_);
      disk_interrupt_ = false;
      disk_due_ = 0;
    }
    map_memory();
    cpu_.ResetLine();
    update_interrupt();
  }

  // While the machine is on, its program turns it off: the button only interrupts it.
  void press_on_button(bool held) {
    const bool pressed = held && !on_held_;
    on_held_ = held;
    turned_on_ = turned_on_ && held;
    if (!on_) {
      polled_ = true; // nothing but the button is looked at
      if (pressed) {
        reset_line();
        turned_on_ = true;
      }
      return;
    }
    if (nc200_) {
      if (pressed) {
        raise(kNc200PowerButton);
      }
    } else {
      cpu_.SetNonMaskableInterrupt(held && !turned_on_);
    }
  }

  void power_off() {
    on_ = false;
    tones_.run_to(synth_, clock_, clock_ - frame_cycle_);
    tones_.reset();
    if (disk_) {
      disk_->catch_up(clock_);
      disk_->set_motors(false);
    }
  }

  // ---- time ----
  // Everything but the processor, brought up to now.
  void service() {
    next_service_ = clock_ + kServiceCycles;
    if (clock_ >= next_scan_) {
      next_scan_ += kScanCycles;
      if (nc200_) {
        constexpr int kMicroseconds = 10'000;
        mc146818_.advance(kMicroseconds);
      } else {
        rp5c01_.advance(kScanCycles, kClockHz);
      }
      status_ |= kKeyScan;
    }
    run_serial();
    if (disk_) {
      run_disk();
    }
    update_interrupt();
  }

  void run_serial() {
    const std::int64_t elapsed = clock_ - serial_caught_up_;
    serial_caught_up_ = clock_;
    if ((control_ & kSerialOff) != 0) {
      return;
    }
    const int period = kSlowestSerialPeriod >> (control_ & 0x07);
    serial_part_ += elapsed;
    serial_clock_ += serial_part_ / period;
    serial_part_ %= period;
    uart_.run_to(serial_clock_);
    if (const int sent = uart_.take_sent(); sent >= 0) {
      sender_.heard(static_cast<std::uint8_t>(sent));
    }
    if (serial_clock_ >= sender_due_ && !uart_.receive_ready()) {
      if (const auto byte = sender_.next()) {
        constexpr int kCharacterClocks = 160; // ten bits
        uart_.receive(*byte);
        sender_due_ = serial_clock_ + kCharacterClocks;
      }
    }
    watch_serial_lines();
  }

  // The chip's two ready lines interrupt as they rise. The NC200 has only the receiver's.
  void watch_serial_lines() {
    const bool receive = uart_.receive_ready();
    const bool transmit = uart_.transmit_ready();
    if (receive && !receive_) {
      status_ |= nc200_ ? kNc200Receive : kNc100Receive;
    }
    if (transmit && !transmit_ && !nc200_) {
      status_ |= kNc100Transmit;
    }
    receive_ = receive;
    transmit_ = transmit;
  }

  void run_disk() {
    disk_->catch_up(clock_);
    const bool interrupt = disk_->controller().int_pending();
    if (interrupt && !disk_interrupt_) {
      disk_due_ = clock_ + kDiskInterruptDelay;
    }
    disk_interrupt_ = interrupt;
    if (disk_due_ != 0 && clock_ >= disk_due_) {
      disk_due_ = 0;
      status_ |= kNc200Disk;
    }
    // The drive's disk-change line: active from when a disk goes until the head steps with one in. The ROM enables its
    // interrupt for a moment to look at it (&E2B2 and &E2CF in bank 0E).
    const auto& drive = disk_->drive(0);
    if (drive.disk.get() != disk_in_) {
      disk_in_ = drive.disk.get();
      disk_changed_ = true;
    } else if (drive.disk != nullptr && drive.current_cylinder() != disk_cylinder_) {
      disk_changed_ = false;
    }
    disk_cylinder_ = drive.current_cylinder();
    const bool line = disk_changed_ && drive.motor_on;
    status_ = static_cast<std::uint8_t>((status_ & ~kNc200DiskChange) | (line ? kNc200DiskChange : 0));
  }

  // ---- interrupts ----
  void raise(std::uint8_t source) {
    status_ |= source;
    update_interrupt();
  }
  void update_interrupt() { cpu_.FlagI = (status_ & mask_) != 0; }

  // ---- memory ----
  enum : int { kRom = 0, kRam = 1, kCard = 2 };
  [[nodiscard]] static int kind_of(std::uint8_t bank) { return bank >> 6; }

  // The card from a file, or else the one the settings put there.
  [[nodiscard]] nc100::MemoryCard* card() {
    if (card_ == nullptr) {
      card_ = card_slot_.card();
      if (card_ == nullptr && fitted_) {
        card_ = &*fitted_;
      }
    }
    return card_;
  }

  void map_memory() {
    card_ = nullptr;
    for (std::size_t quarter = 0; quarter < banks_.size(); ++quarter) {
      map_quarter(quarter);
    }
  }
  void map_quarter(std::size_t quarter) {
    const std::size_t offset = (banks_[quarter] & 0x3Fu) * kBankSize;
    const int kind = kind_of(banks_[quarter]);
    write_[quarter] = kind == kRam ? ram_.data() + offset % ram_.size() : nullptr;
    read_[quarter] = kind == kRam ? write_[quarter] : kind == kCard ? nullptr : rom_.data() + offset % rom_.size();
  }

  [[nodiscard]] std::size_t card_offset(std::uint16_t address) const {
    return (banks_[address >> 14] & 0x3Fu) * kBankSize + (address & (kBankSize - 1));
  }

  // A card's attribute memory isn't there on these: they answer with their common memory for both.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (const std::uint8_t* memory = read_[address >> 14]) {
      return memory[address & (kBankSize - 1)];
    }
    nc100::MemoryCard* in = card();
    return in != nullptr ? in->data()[card_offset(address) & (in->size() - 1)] : 0xFF;
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* memory = write_[address >> 14]) {
      memory[address & (kBankSize - 1)] = value;
      return;
    }
    if (kind_of(banks_[address >> 14]) != kCard) {
      return;
    }
    nc100::MemoryCard* in = card();
    if (in != nullptr && !in->write_protected) {
      in->data()[card_offset(address) & (in->size() - 1)] = value;
      in->changed = true;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t card_and_battery_status() {
    constexpr std::uint8_t kNoCard = 0x80;
    constexpr std::uint8_t kCardProtected = 0x40;
    constexpr std::uint8_t kNc100MainsAdaptor = 0x20; // on the NC200 this is a spent lithium battery
    constexpr std::uint8_t kCardBatteryGood = 0x10;
    // The other bits are 0: good batteries (bit 3 is the NC100's own, bit 2 the NC200's), and the NC100's printer
    // neither busy nor acknowledging.
    auto status = static_cast<std::uint8_t>(kCardBatteryGood | (nc200_ ? 0 : kNc100MainsAdaptor));
    if (battery_low_) {
      status |= nc200_ ? 0x04 : 0x08;
    }
    const nc100::MemoryCard* in = card();
    if (in == nullptr) {
      status |= kNoCard | kCardProtected;
    } else if (in->write_protected) {
      status |= kCardProtected;
    }
    return status;
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 0x1:
      return banks_[port & 3];
    case 0x8:
      return nc200_ ? 0x00 : 0xFF; // the NC200's printer isn't busy
    case 0x9:
      return static_cast<std::uint8_t>(~status_);
    case 0xA:
      return card_and_battery_status();
    case 0xB:
      return read_keyboard(port & 0x0F);
    case 0xC: {
      run_serial();
      const std::uint8_t value = (port & 1) != 0 ? uart_.status() : uart_.read_data();
      watch_serial_lines();
      return value;
    }
    case 0xD:
      if (nc200_) {
        return (port & 1) != 0 ? mc146818_.read() : 0xFF;
      }
      rp5c01_.select(port);
      return static_cast<std::uint8_t>(0xF0 | rp5c01_.read());
    case 0xE:
      if (disk_) {
        run_disk();
        return (port & 1) != 0 ? disk_->controller().read_data() : disk_->controller().read_status();
      }
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  [[nodiscard]] std::uint8_t read_keyboard(int line) {
    polled_ = true;
    if (line >= nc100::Keyboard::kLines) {
      return 0xFF;
    }
    // The last byte ends the NC100's scan. The NC200's program clears the interrupt itself.
    if (line == nc100::Keyboard::kLines - 1 && !nc200_) {
      status_ = static_cast<std::uint8_t>(status_ & ~kKeyScan);
      update_interrupt();
    }
    return keyboard_.line(static_cast<std::size_t>(line));
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port >> 4) {
    case 0x0:
      display_ = static_cast<std::uint8_t>(value & (nc200_ ? 0xE0 : 0xF0));
      break;
    case 0x1:
      banks_[port & 3] = value;
      map_quarter(port & 3);
      break;
    case 0x2:
      write_card_control(value);
      break;
    case 0x3:
      write_control(value);
      break;
    case 0x4:
      printer_.data(value);
      break;
    case 0x5:
      tones_.run_to(synth_, clock_, clock_ - frame_cycle_);
      tones_.write(port & 3, value, clock_);
      break;
    case 0x6:
      mask_ = value;
      break;
    case 0x7:
      power_ = value;
      if ((value & 0x01) == 0) {
        power_off();
      }
      break;
    case 0x9:
      status_ &= value;
      break;
    case 0xC:
      run_serial();
      if ((port & 1) != 0) {
        uart_.write_control(value);
      } else {
        uart_.write_data(value);
      }
      watch_serial_lines();
      break;
    case 0xD:
      write_clock(port, value);
      break;
    case 0xE:
      if (disk_ && (port & 1) != 0) {
        run_disk();
        disk_->controller().write_data(value);
      }
      break;
    default:
      break;
    }
    update_interrupt();
  }

  void write_card_control(std::uint8_t value) {
    constexpr std::uint8_t kMotorOff = 0x04;
    constexpr std::uint8_t kTerminalCount = 0x01;
    if (disk_) {
      run_disk();
      disk_->set_motors((value & kMotorOff) == 0);
      if ((value & kTerminalCount) != 0 && (card_control_ & kTerminalCount) == 0) {
        disk_->controller().terminal_count();
      }
    }
    card_control_ = value;
  }

  void write_control(std::uint8_t value) {
    run_serial();
    if ((control_ & kSerialOff) != 0 && (value & kSerialOff) == 0) {
      uart_.reset();
    }
    const bool strobed = (control_ & kPrinterStrobe) == 0 && (value & kPrinterStrobe) != 0;
    control_ = value;
    printer_.strobe((value & kPrinterStrobe) == 0);
    if (strobed) { // the printer has it, and says so
      status_ |= nc200_ ? kNc200PrinterAck : kNc100PrinterAck;
    }
    watch_serial_lines();
  }

  void write_clock(std::uint8_t port, std::uint8_t value) {
    if (!nc200_) {
      rp5c01_.select(port);
      rp5c01_.write(value);
    } else if ((port & 1) != 0) {
      mc146818_.write(value);
    } else {
      mc146818_.set_address(value);
    }
  }

  // ---- the display ----
  void draw() {
    constexpr std::uint8_t kLightOff = 0x04; // the NC200's
    const Glass glass = nc200_ && on_ && (power_ & kLightOff) == 0 ? kLit : kReflective;
    std::fill(pixels_.begin(), pixels_.end(), glass.clear);
    if (!on_) {
      return;
    }
    for (int y = 0; y < height_; ++y) {
      const std::uint8_t* row = ram_.data() + display_ * 256 + y * kLcdBytes;
      std::uint32_t* out = pixels_.data() + (y + kMargin) * kFullWidth + kMargin;
      for (int x = 0; x < kLcdWidth; ++x) {
        if ((row[x / 8] & (0x80 >> (x % 8))) != 0) {
          out[x] = glass.dark;
        }
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"nc100"}; }

  // What the batteries keep: the memory, the clock chip's own and the card the settings put in. The clock itself
  // starts at the settings' date.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> kept(ram_);
    const auto keep = [&](const auto& bytes) { kept.insert(kept.end(), bytes.begin(), bytes.end()); };
    if (nc200_) {
      keep(mc146818_.ram());
    } else {
      keep(rp5c01_.ram());
    }
    if (fitted_) {
      keep(fitted_->bytes());
    }
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const std::size_t clock_bytes = nc200_ ? mc146818_.ram().size() : rp5c01_.ram().size();
    if (data.size() != ram_.size() + clock_bytes + (fitted_ ? fitted_->size() : 0)) {
      power_on();
      return;
    }
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    data = data.subspan(ram_.size());
    if (nc200_) {
      mc146818_.set_ram(data.first(clock_bytes));
    } else {
      std::copy_n(data.begin(), clock_bytes, rp5c01_.ram().begin());
    }
    if (fitted_) {
      fitted_->restore(data.subspan(clock_bytes));
    }
  }

  const SystemRom& system_;
  const bool nc200_;
  bool battery_low_ = false;
  DateTime date_;
  std::string date_text_;
  std::string save_name_;

  Cpu cpu_;
  nc100::Keyboard keyboard_;
  devices::I8251 uart_;
  devices::Rp5c01 rp5c01_;
  devices::Mc146818 mc146818_;
  nc100::Tones tones_{kClockHz};
  ParallelPrinter printer_;
  nc100::XmodemSender sender_;
  std::unique_ptr<Upd765Station> disk_; // the NC200's
  std::optional<DiskLight> light_;
  nc100::CardSlot card_slot_;
  ImageSlot serial_slot_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::optional<nc100::MemoryCard> fitted_; // the card the settings chose
  nc100::MemoryCard* card_ = nullptr;       // the one in the slot now, once card() has looked
  std::array<const std::uint8_t*, 4> read_{};
  std::array<std::uint8_t*, 4> write_{};
  std::vector<std::uint32_t> pixels_;
  int height_ = 0;

  bool on_ = true;
  std::size_t on_button_ = 0;
  bool on_held_ = false;
  bool turned_on_ = false;              // by the press that isn't over yet
  std::array<std::uint8_t, 4> banks_{}; // ports 10 to 13
  std::uint8_t display_ = 0;            // port 00
  std::uint8_t card_control_ = 0x80;    // port 20
  std::uint8_t control_ = 0xFF;         // port 30
  std::uint8_t mask_ = 0;               // port 60
  std::uint8_t power_ = 0x01;           // port 70
  std::uint8_t status_ = 0;             // port 90: a set bit for each source that waits
  bool receive_ = false;                // the serial chip's lines when last looked at
  bool transmit_ = false;
  std::int64_t next_service_ = 0;
  std::int64_t next_scan_ = kScanCycles;
  std::int64_t serial_caught_up_ = 0;
  std::int64_t serial_part_ = 0;
  std::int64_t serial_clock_ = 0; // sixteen to a bit
  std::int64_t sender_due_ = 0;

  bool disk_interrupt_ = false;
  std::int64_t disk_due_ = 0; // when its interrupt reaches the gate array; 0: none on its way
  bool disk_changed_ = true;
  std::int32_t disk_cylinder_ = 0;
  const devices::FluxDisk* disk_in_ = nullptr;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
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

class NC100Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"nc100", "Amstrad NC100", "The Notepad, in green, red, yellow and blue.", {{"model", std::string("NC100")}}},
        {"nc100-card",
         "Amstrad NC100 with a memory card",
         "A 256K card for documents, which the machine keeps.",
         {{"model", std::string("NC100")}, {"card", std::string("256")}}},
        {"nc150",
         "Amstrad NC150",
         "The French and Italian model, with 128K and a spreadsheet.",
         {{"model", std::string("NC150")}, {"rom", std::string("fr")}}},
        {"nc200",
         "Amstrad NC200",
         "Sixteen lines that fold up, a spreadsheet and a disk drive.",
         {{"model", std::string("NC200")}, {"rom", std::string("2.02")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "nc100",
        "",
        "NC100, NC200",
        "Amstrad NC100, NC150 and NC200",
        "Vitrine contributors",
        "Amstrad's Notepad portable computers, with the Protext word processor, a calculator, a diary and BBC BASIC. "
        "Press the yellow and red keys together to start the word processor. Files are kept in battery-backed memory, "
        "and the On/Off button turns the machine on and off.",
        "Amstrad",
        1992};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"NC100", "Z80 (CMOS), 4.6 MHz", "480x64 LCD", "two tone channels", "64K, memory cards to 1M",
         "PCMCIA memory card, serial port"},
        {"NC150", "Z80 (CMOS), 4.6 MHz", "480x64 LCD", "two tone channels", "128K, memory cards to 1M",
         "PCMCIA memory card, serial port"},
        {"NC200", "Z80 (CMOS), 4.6 MHz", "480x128 LCD with a light", "two tone channels", "128K, memory cards to 1M",
         "3.5\" disk (NEC uPD765A), PCMCIA memory card, serial port"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model", "The machine.", "NC100",
          {{"NC100", "Amstrad NC100 (1992)"}, {"NC150", "Amstrad NC150 (1992)"}, {"NC200", "Amstrad NC200 (1993)"}});
      std::vector<SettingOption> systems;
      for (const auto& rom : kSystems) {
        systems.push_back({rom.id, rom.label});
      }
      schema.add_enum("rom", "System ROM", "The version of the built-in programs, each country's with its keyboard.",
                      "1.06", std::move(systems));
      for (const auto& rom : kSystems) {
        schema.option_models("rom", rom.id, {rom.model});
      }
      schema.add_enum(
          "card", "Memory card",
          "A card that stays in the slot and is kept with the machine's memory. One inserted from a file "
          "takes its place.",
          "none", {{"none", "None"}, {"64", "64K"}, {"128", "128K"}, {"256", "256K"}, {"512", "512K"}, {"1024", "1M"}});
      schema.add_string("clock", "Clock start",
                        "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS (1980 to 2079). It counts "
                        "emulated time from there, never the computer's, so a run repeats.",
                        "1992-10-01 09:00:00");
      schema.add_enum("battery", "Battery", "With low batteries the Notepad warns of them.", "full",
                      {{"full", "Full"}, {"low", "Low"}});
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
            {rom.firmware, std::string("The ROM of the ") + rom.label, false, {{rom.sha1, rom.size, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"rom", "card"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const auto* rom = std::find_if(std::begin(kSystems), std::end(kSystems),
                                   [&](const SystemRom& system) { return model == system.model; });
    return {{"rom", std::string(rom != std::end(kSystems) ? rom->id : "1.06")}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = nc100::Keyboard::bindings();
    bindings["On/Off"] = "End";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<NC100>(params);
  }
};

} // namespace

const emu::CoreFactory& nc100_factory() {
  static const NC100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
