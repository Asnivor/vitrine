// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/pcw16.cpp (the ports of the Super I/O chip, the mouse's and the power switch's)
// Original: SPDX-License-Identifier: GPL-2.0-or-later, copyright-holders: Kevin Thacker

// Amstrad's PcW16 of 1995: a Z80 at 16 MHz inside Amstrad's Anne chip, a megabyte of RAM, a megabyte of flash memory
// that is its disk, a PC's diskette drive, serial ports, keyboard and mouse. docs/pcw16.md has the details.

#include "cores/pcw16/pcw16.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/ibmpc/at_keys.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/pcw16/anne.h"
#include "cores/pcw16/mouse.h"
#include "devices/io/ins8250/ins8250.h"
#include "devices/nvram/i28f008sa/i28f008sa.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::pcw16;

constexpr std::int64_t kCpuHz = 16'000'000;
constexpr std::size_t kPageSize = 0x4000;
constexpr std::size_t kSystemSize = 0x80000; // the start of the flash as the machine was sold
constexpr std::size_t kBootSize = 0x10000;   // the part that is write-protected

// Time within a line is in ticks of the 48 MHz crystal, three to a cycle.
constexpr std::int64_t kCrystal = 3;
constexpr std::int64_t kLineTicks = 1600;
constexpr std::int64_t kFrameCycles = Picture::kFrameLines * kLineTicks / kCrystal;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("ram", "Memory", "The machine was sold with 1M.", "1024",
               {{"512", "512K"}, {"1024", "1M"}, {"2048", "2M"}});
    s.add_enum("flash", "Flash memory", "Where the system and the documents are. The machine was sold with 1M.", "1",
               {{"1", "1M"}, {"2", "2M"}});
    s.add_bool("second_drive", "Second disk drive", "The machine was sold with one.", false);
    s.add_bool("colour", "Colour monitor",
               "The chip can drive a colour monitor, but the machine was only sold with a paper white one.", false);
    s.add_string("clock", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                 "1996-06-01 12:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("beeper_volume", "Beeper", "The volume of the beeper.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> system_file(const CoreCreateParams& params) {
  auto file = params.firmware ? params.firmware("pcw16.system") : std::nullopt;
  if (!file || file->size() != kSystemSize) {
    throw std::runtime_error("The PcW16 needs its system \"pcw16.system\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(file->begin(), file->end());
}

class Pcw16 final : public cpm::CpmMachine<Pcw16>, private devices::FdcHost, private SaveRam {
  using Base = cpm::CpmMachine<Pcw16>;

public:
  explicit Pcw16(const CoreCreateParams& params)
      : Base("PcW16 Controller", static_cast<double>(kCpuHz), devices::FloppyDriveProfile::kFloppy35),
        system_(system_file(params)),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024),
        flash_count_(params.sync_settings.get_string("flash") == "2" ? 2 : 1),
        picture_(params.sync_settings.get_bool("colour")), keys_(controller_def_, ibmpc::KeyboardKind::kPcw16),
        mouse_(controller_def_) {
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock"));
    if (!start) {
      throw std::runtime_error("The PcW16's clock needs a date like 1996-06-01 12:00:00.");
    }
    start_ = *start;
    standby_ = controller_def_.add_button("Standby", "Power");
    add_power_buttons();
    add_floppy_slots(params.sync_settings.get_bool("second_drive") ? 2 : 1,
                     {"img", "ima", "dsk", "imd", "td0", "hfe", "scp", "mfi"});
    has_printer_ = true;
    fdc_.host = this;
    fdc_.ready_tied = true;
    fdc_.ready_all_units = true;
    fdc_.ready_changes_share_irq = true;
    fdc_.waits_for_disk = true;
    fdc_.nested_ids = true;
    fdc_.drives = {&drives_[0], &drives_[1]};
    fdc_.configure_timing(kCpuHz);
    for (auto& chip : flash_) {
      chip.set_vpp(true);
    }
    load_save_ram({});
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    return {picture_.pixels().data(), Picture::kWidth, Picture::kHeight,
            Picture::kWidth,          Picture::kWidth, Picture::kHeight};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kFrameCycles)};
  }
  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 6000;
    const int level = kLoudest * static_cast<int>(settings.get_int("beeper_volume")) / 100;
    volume_ = level;
  }
  void sync_state(StateArchive& ar) override {
    ar.section("pcw16", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync_array("banks", std::span(banks_));
        ar.sync("line", line_);
        ar.sync("line_at", line_at_);
        ar.sync("served", served_);
        ar.sync("count", count_);
        ar.sync("fdc_line", fdc_line_);
        ar.sync("fdc_interrupt", fdc_interrupt_);
        ar.sync("fdc_time", fdc_time_);
        ar.sync("drive_control", drive_control_);
        ar.sync_array("head_at", std::span(head_at_));
        ar.sync("outputs", outputs_);
        ar.sync("bleep", bleep_);
        ar.sync("bleep_high", bleep_high_);
        ar.sync("bleep_level", bleep_level_);
        ar.sync("tick_at", tick_at_);
        ar.sync("step_at", step_at_);
        ar.sync("flash_time", flash_time_);
        ar.sync("serial_time", serial_time_);
        ar.sync("mouse_at", mouse_at_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_control", printer_control_);
        ar.sync_array("ram", std::span(ram_));
      });
      picture_.sync_state(ar);
      port_.sync_state(ar);
      clock_.sync_state(ar);
      ar.section("keyboard", 1, [&] {
        keys_.sync_state(ar);
        keyboard_.sync_state(ar);
      });
      mouse_.sync_state(ar);
      ar.section("serial", 1, [&] {
        for (auto& chip : serial_) {
          chip.sync_state(ar);
        }
      });
      for (int i = 0; i < flash_count_; ++i) {
        flash_[static_cast<std::size_t>(i)].sync_state(ar, "flash" + std::to_string(i));
      }
      fdc_.sync_state(ar);
      sync_disks(ar);
      ar.sync_array("changed", std::span(changed_)); // after the disks, which set it as they go in
    });
    if (ar.is_reading()) {
      update_pages();
      select_drive();
    }
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    // Every kind of memory has a wait at the least where the CPU fetches an instruction.
    ++cpu_.TotalExecutedCycles;
    return read(address);
  }
  std::uint8_t read(std::uint16_t address) {
    const std::size_t bank = address >> 14;
    wait_for(bank);
    const std::uint8_t* page = pages_[bank];
    if (page != nullptr) {
      return page[address & (kPageSize - 1)];
    }
    advance_flash();
    return read_slowly(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    const std::size_t bank = address >> 14;
    wait_for(bank);
    if (std::uint8_t* page = writable_[bank]) {
      page[address & (kPageSize - 1)] = value;
    } else {
      write_flash(address, value);
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    const std::uint8_t* page = pages_[address >> 14];
    return page != nullptr ? page[address & (kPageSize - 1)] : read_slowly(address);
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* page = writable_[address >> 14]) {
      page[address & (kPageSize - 1)] = value;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    display_goes_first();
    next_sync_ = now();
    port &= 0xFF;
    switch (port >> 3) {
    case 0x18 >> 3:
      return read_floppy(port & 7);
    case 0x20 >> 3:
      catch_up_serial();
      return serial_[kMousePort].read(port & 7);
    case 0x28 >> 3:
      catch_up_serial();
      return serial_[kFreePort].read(port & 7);
    case 0x38 >> 3:
      return read_printer(port & 7);
    default:
      break;
    }
    switch (port) {
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return banks_[port & 3];
    case 0xF4:
      polled_ = true;
      return port_.read_data();
    case 0xF5: {
      const int pointer = line_ < Picture::kActiveLines ? line_ * 2 : 0;
      return static_cast<std::uint8_t>(port_.status() | (pointer >> 6 & 0x0C));
    }
    case 0xF6:
      return kJumpers;
    case 0xF7: {
      const std::uint8_t count = count_;
      count_ = 0;
      return count;
    }
    case 0xF8:
      catch_up_floppy();
      return interrupts() | (in_flyback() ? kFlyback : 0);
    default:
      return port >= 0xF9 ? clock_.read(port - 0xF9) : 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    display_goes_first();
    next_sync_ = now();
    port &= 0xFF;
    switch (port >> 3) {
    case 0x18 >> 3:
      write_floppy_port(port & 7, value);
      return;
    case 0x20 >> 3:
      catch_up_serial();
      serial_[kMousePort].write(port & 7, value);
      return;
    case 0x28 >> 3:
      catch_up_serial();
      serial_[kFreePort].write(port & 7, value);
      return;
    case 0x38 >> 3:
      write_printer(port & 7, value);
      return;
    default:
      break;
    }
    if (port >= 0xF9) {
      clock_.write(port - 0xF9, value);
      return;
    }
    if (port >= 0xE0 && port < 0xF0) {
      picture_.set_colour(port & 15, value);
      return;
    }
    switch (port) {
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      banks_[port & 3] = value;
      update_page(port & 3);
      break;
    case 0xF4:
      port_.write_data(value);
      break;
    case 0xF5:
      port_.write_control(value);
      break;
    case 0xF7:
      picture_.set_control(value);
      break;
    case 0xF8:
      control_system(value);
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    display_goes_first();
    return 0xFF;
  }

  void catch_up_disks() { catch_up_floppy(); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up_floppy();
    catch_up_serial();
    while (time * kCrystal >= line_at_ + kLineTicks) {
      line_at_ += kLineTicks;
      line_ = (line_ + 1) % Picture::kFrameLines;
      start_line();
    }
    if (time >= tick_at_) {
      tick_at_ += kCpuHz / 256;
      clock_.tick();
    }
    if (time >= step_at_) {
      step_at_ += kCpuHz / 1000;
      keyboard_.advance(1000);
      port_.step(keyboard_);
      advance_flash();
    }
    if (time >= mouse_at_) {
      if (const auto byte = mouse_.take()) {
        serial_[kMousePort].receive(*byte);
        mouse_at_ = time + kCpuHz * 10 / kMouseBaud;
      }
    }
    cpu_.FlagI = interrupts_cpu();
    // The controller asks for each byte of a disk by an interrupt, where that is wanted.
    constexpr std::int64_t kDiskSlice = 64;
    const std::int64_t next_line = (line_at_ + kLineTicks + kCrystal - 1) / kCrystal;
    next_sync_ = fdc_.active() ? std::min(next_line, time + kDiskSlice) : next_line;
    next_sync_ = std::max(next_sync_, time + 1);
  }

private:
  static constexpr std::size_t kMousePort = 0; // the serial ports, at 20h and 28h
  static constexpr std::size_t kFreePort = 1;
  static constexpr std::int64_t kMouseBaud = 1200;

  // The system status register.
  static constexpr std::uint8_t kPictureInterrupt = 0x01;
  static constexpr std::uint8_t kKeyboardInterrupt = 0x02;
  static constexpr std::uint8_t kFlyback = 0x04;
  static constexpr std::uint8_t kSerial2Interrupt = 0x08;
  static constexpr std::uint8_t kSerial1Interrupt = 0x10;
  static constexpr std::uint8_t kFloppyInterrupt = 0x40;
  // Two flash chips, 120 ns: a wait in every cycle.
  static constexpr std::uint8_t kJumpers = 0x05;

  enum class FloppyLine : std::uint8_t { kNmi, kInt, kNone };

  // ---- memory ----
  [[nodiscard]] bool is_ram(std::size_t bank) const { return (banks_[bank] & 0x80) != 0; }

  // The picture's circuits want the RAM once in each 32 ticks of the 48 MHz clock while a line is fetched. For half of
  // that they take it only while the CPU is busy elsewhere; then they insist, and the CPU waits.
  static constexpr std::int64_t kSlotTicks = 32;
  static constexpr std::int64_t kInsistAt = 16;
  static constexpr std::int64_t kFetchTicks = 9;

  void wait_for(std::size_t bank) {
    if (!is_ram(bank)) {
      ++cpu_.TotalExecutedCycles;
      display_goes_first();
      return;
    }
    const std::int64_t ticks = now() * kCrystal - line_at_;
    const std::int64_t slot = ticks / kSlotTicks;
    if (line_ >= Picture::kActiveLines || slot == served_ || slot >= kFetchSlots) {
      return;
    }
    const std::int64_t phase = ticks % kSlotTicks;
    if (phase >= kInsistAt && phase < kInsistAt + kFetchTicks) {
      cpu_.TotalExecutedCycles += (kInsistAt + kFetchTicks - phase + kCrystal - 1) / kCrystal;
    }
  }
  // The CPU is at something other than the RAM.
  void display_goes_first() {
    const std::int64_t ticks = now() * kCrystal - line_at_;
    if (ticks % kSlotTicks < kInsistAt) {
      served_ = ticks / kSlotTicks;
    }
  }
  static constexpr std::int64_t kFetchSlots = 42; // the pointer, a pause and 40 words

  void update_pages() {
    for (std::size_t bank = 0; bank < banks_.size(); ++bank) {
      update_page(bank);
    }
  }
  void update_page(std::size_t bank) {
    const std::uint8_t page = banks_[bank];
    pages_[bank] = nullptr;
    writable_[bank] = nullptr;
    if ((page & 0x80) != 0) {
      std::size_t at = (page & 0x7F) * kPageSize;
      if (ram_.size() == 0x80000) {
        at &= 0xFFFFF; // the chips have no use for the line above
      }
      if (at < ram_.size()) {
        pages_[bank] = writable_[bank] = ram_.data() + at;
      }
    } else if (page < 4) {
      pages_[bank] = system_.data() + page * kPageSize;
    } else if (const auto chip = static_cast<std::size_t>(page >> 6);
               chip < static_cast<std::size_t>(flash_count_) && flash_[chip].reads_array()) {
      pages_[bank] = flash_[chip].data() + (page & 0x3F) * kPageSize;
    }
  }
  [[nodiscard]] std::uint8_t read_slowly(std::uint16_t address) const {
    const std::uint8_t page = banks_[address >> 14];
    const auto chip = static_cast<std::size_t>(page >> 6);
    if (chip >= static_cast<std::size_t>(flash_count_)) {
      return 0xFF;
    }
    return flash_[chip].read(flash_address(address));
  }
  [[nodiscard]] std::uint32_t flash_address(std::uint16_t address) const {
    return static_cast<std::uint32_t>((banks_[address >> 14] & 0x3F) * kPageSize + (address & (kPageSize - 1)));
  }
  void write_flash(std::uint16_t address, std::uint8_t value) {
    const std::uint8_t page = banks_[address >> 14];
    const auto chip = static_cast<std::size_t>(page >> 6);
    if (page < 4 || chip >= static_cast<std::size_t>(flash_count_)) {
      return;
    }
    advance_flash();
    flash_[chip].write(flash_address(address), value);
    update_pages();
  }
  void advance_flash() {
    const auto time = now();
    for (auto& chip : flash_) {
      chip.advance(static_cast<std::uint64_t>(time - flash_time_));
    }
    flash_time_ = time;
  }

  // ---- the picture and the interrupts ----
  [[nodiscard]] bool in_flyback() const {
    return line_ >= Picture::kActiveLines + Picture::kBorder && line_ < Picture::kFrameLines - Picture::kBorder;
  }
  void start_line() {
    constexpr int kFirstInterrupt = Picture::kActiveLines + Picture::kBorder + 2; // where the sync starts
    constexpr int kInterruptLines = Picture::kFrameLines / 3;
    constexpr int kBleepLines = 4; // half a wave of 3.75 kHz
    served_ = -1;
    picture_.draw_line(line_, ram_);
    if (line_ % kInterruptLines == kFirstInterrupt % kInterruptLines) {
      count_picture_interrupt();
    }
    if (line_ % kBleepLines == 0) {
      bleep_high_ = !bleep_high_;
      const int level = bleep_ ? (bleep_high_ ? volume_ : -volume_) : 0;
      if (level != bleep_level_) {
        synth_.add_delta(audio_time(), level - bleep_level_, level - bleep_level_);
        bleep_level_ = level;
      }
    }
    if (line_ == Picture::kActiveLines + Picture::kBorder) {
      frame_done_ = true;
    }
  }
  void count_picture_interrupt() { count_ = static_cast<std::uint8_t>(std::min(count_ + 1, 15)); }

  [[nodiscard]] std::uint8_t interrupts() const {
    return static_cast<std::uint8_t>(
        (count_ != 0 ? kPictureInterrupt : 0) | (port_.interrupt() ? kKeyboardInterrupt : 0) |
        (serial_requests(kFreePort) ? kSerial2Interrupt : 0) | (serial_requests(kMousePort) ? kSerial1Interrupt : 0) |
        (floppy_requests() ? kFloppyInterrupt : 0));
  }
  [[nodiscard]] bool serial_requests(std::size_t port) const {
    return serial_[port].interrupt() && serial_[port].out2();
  }
  [[nodiscard]] bool floppy_requests() const { return fdc_interrupt_ && (drive_control_ & 0x08) != 0; }
  [[nodiscard]] bool interrupts_cpu() const {
    const std::uint8_t all = interrupts();
    return (all & (fdc_line_ == FloppyLine::kInt ? 0xFF : ~kFloppyInterrupt)) != 0;
  }

  void control_system(std::uint8_t value) {
    switch (value & 15) {
    case 0x1:
      reset_machine();
      break;
    case 0x2:
    case 0x3:
    case 0x4:
      fdc_line_ = static_cast<FloppyLine>((value & 15) - 2);
      update_nmi();
      break;
    case 0x5:
      catch_up_floppy();
      fdc_.terminal_count();
      break;
    case 0x7:
      picture_.drive(true);
      break;
    case 0x8:
      picture_.drive(false);
      break;
    case 0xB:
      bleep_ = true;
      break;
    case 0xC:
      bleep_ = false;
      break;
    case 0xF:
      outputs_ = value >> 4;
      break;
    default:
      break;
    }
  }

  // ---- the floppy disks ----
  void on_fdc_interrupt(bool level) override {
    fdc_interrupt_ = level;
    update_nmi();
  }
  void update_nmi() { cpu_.SetNonMaskableInterrupt(fdc_line_ == FloppyLine::kNmi && floppy_requests()); }
  void catch_up_floppy() {
    const auto time = now();
    if (time > fdc_time_) {
      fdc_.clock(static_cast<int>(time - fdc_time_));
      fdc_time_ = time;
      // A drive shows that its disk was changed until its head has stepped with one in.
      for (std::size_t drive = 0; drive < drives_.size(); ++drive) {
        if (const int cylinder = drives_[drive].current_cylinder(); cylinder != head_at_[drive]) {
          head_at_[drive] = cylinder;
          changed_[drive] = changed_[drive] && !drives_[drive].disk;
        }
      }
    }
    const bool line = fdc_.int_line();
    if (line != fdc_interrupt_) {
      on_fdc_interrupt(line);
    }
  }
  std::uint8_t read_floppy(int port) {
    catch_up_floppy();
    switch (port) {
    case 4:
      return fdc_.read_status();
    case 5: {
      const std::uint8_t value = fdc_.read_data();
      catch_up_floppy();
      return value;
    }
    case 7: {
      const std::size_t drive = drive_control_ & 3;
      return drive < changed_.size() && changed_[drive] ? 0x80 : 0x00;
    }
    default:
      return 0xFF;
    }
  }
  void write_floppy_port(int port, std::uint8_t value) {
    constexpr std::array<int, 4> kRates{500, 300, 250, 1000};
    constexpr std::uint8_t kRunning = 0x04;
    catch_up_floppy();
    switch (port) {
    case 2: {
      const bool starts = (drive_control_ & kRunning) == 0 && (value & kRunning) != 0;
      drive_control_ = value;
      select_drive();
      if ((value & kRunning) == 0 || starts) {
        fdc_.reset();
      }
      break;
    }
    case 5:
      fdc_.write_data(value);
      break;
    case 7:
      fdc_.data_rate_kbps = kRates[value & 3];
      break;
    default:
      break;
    }
    catch_up_floppy();
  }
  // The register selects the drive, and only one whose motor it runs; the controller's own unit number goes nowhere.
  void select_drive() {
    constexpr int kFirstMotor = 0x10;
    for (std::size_t drive = 0; drive < drives_.size(); ++drive) {
      drives_[drive].motor_on = floppy_slot(drive) && (drive_control_ & (kFirstMotor << drive)) != 0;
    }
    const std::size_t selected = drive_control_ & 3;
    const bool present = selected < drives_.size() && drives_[selected].motor_on;
    fdc_.drives.fill(present ? &drives_[selected] : nullptr);
  }

  // ---- the serial and parallel ports ----
  void catch_up_serial() {
    // The chip divides 24 MHz by 13.
    const std::int64_t clocks = now() * 3 / 26;
    if (clocks > serial_time_) {
      std::uint8_t sent = 0;
      for (auto& chip : serial_) {
        chip.clock(clocks - serial_time_);
        static_cast<void>(chip.take_sent(sent)); // nothing takes it
      }
      serial_time_ = clocks;
    }
  }
  [[nodiscard]] std::uint8_t read_printer(int port) const {
    constexpr std::uint8_t kReady = 0xDF; // not busy, no acknowledge, paper, on line, no error
    return port == 0 ? printer_data_ : port == 1 ? kReady : port == 2 ? printer_control_ | 0xE0 : 0xFF;
  }
  void write_printer(int port, std::uint8_t value) {
    constexpr std::uint8_t kStrobe = 0x01;
    if (port == 0) {
      printer_data_ = value;
    } else if (port == 2) {
      if ((value & ~printer_control_ & kStrobe) != 0) {
        print(printer_data_);
      }
      printer_control_ = value & 0x1F;
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    clock_.set(start_);
    keyboard_.power_on();
    keys_.reset();
    mouse_.reset();
    for (auto& chip : flash_) {
      chip.power_on();
    }
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    catch_up_floppy();
    banks_ = {};
    picture_.reset();
    port_.reset();
    for (auto& chip : serial_) {
      chip.reset();
    }
    serial_[kMousePort].set_modem_inputs({true, true, false, true});
    fdc_line_ = FloppyLine::kNone;
    drive_control_ = 0;
    select_drive();
    fdc_.reset();
    outputs_ = 0;
    bleep_ = false;
    printer_control_ = 0;
    update_pages();
    count_ = 1;
    cpu_.Reset();
    next_sync_ = now();
  }
  void read_controls(const InputFrame& input) override {
    keys_.update(input, keyboard_);
    mouse_.update(input);
    // The power switch is the second port's ring indicator, on while the machine is.
    serial_[kFreePort].set_modem_inputs({false, false, !input.pressed(standby_), false});
    next_sync_ = now();
  }

  // ---- MediaBay: the floppies ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& /*name*/) const override {
    return devices::load_pc_disk(image).disk;
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override;
  void disk_changed(std::size_t drive) override { changed_[drive] = true; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    auto out = Base::drives();
    for (auto& drive : out) {
      drive.kind = "3.5inch";
    }
    return out;
  }

  // ---- SaveRam: the flash memory ----
  [[nodiscard]] std::string save_ram_name() const override {
    return "PcW16-flash-" + std::to_string(flash_count_) + "M";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> out;
    for (int i = 0; i < flash_count_; ++i) {
      const std::uint8_t* data = flash_[static_cast<std::size_t>(i)].data();
      out.insert(out.end(), data, data + devices::I28f008sa::kSize);
    }
    return out;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    constexpr std::size_t kChip = devices::I28f008sa::kSize;
    const bool fits = data.size() == static_cast<std::size_t>(flash_count_) * kChip;
    flash_[0].load(fits ? data.first(kChip) : std::span<const std::uint8_t>(system_));
    if (flash_count_ > 1) {
      flash_[1].load(fits ? data.subspan(kChip) : std::span<const std::uint8_t>{});
    }
    update_pages();
  }
  [[nodiscard]] void* query_service(ServiceId id) override {
    return id == ServiceId::SaveRam ? static_cast<SaveRam*>(this) : Base::query_service(id);
  }

  // ---- what the host sees ----
  void more_registers(std::vector<RegisterValue>& out) const override {
    for (std::size_t bank = 0; bank < banks_.size(); ++bank) {
      out.push_back({"Page " + std::to_string(bank), banks_[bank], 8});
    }
    out.push_back({"Line", static_cast<std::uint64_t>(line_), 16});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override { out.insert(out.end(), {&ram_domain_, &boot_domain_}); }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.keyboard_layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return keys_.keyboard_style(); }

  std::vector<std::uint8_t> system_;
  std::vector<std::uint8_t> ram_;
  const int flash_count_;
  std::array<devices::I28f008sa, 2> flash_{devices::I28f008sa(static_cast<std::uint32_t>(kCpuHz)),
                                           devices::I28f008sa(static_cast<std::uint32_t>(kCpuHz))};
  Picture picture_;
  KeyboardPort port_;
  Clock clock_;
  Calendar start_;
  ibmpc::AtKeys keys_;
  devices::AtKeyboard keyboard_;
  SerialMouse mouse_;
  std::array<devices::Ins8250, 2> serial_{devices::Ins8250(devices::Ins8250::Model::k16550A),
                                          devices::Ins8250(devices::Ins8250::Model::k16550A)};
  devices::Upd765 fdc_;
  std::size_t standby_ = 0;

  std::array<std::uint8_t, 4> banks_{};
  std::array<const std::uint8_t*, 4> pages_{};
  std::array<std::uint8_t*, 4> writable_{};

  int line_ = Picture::kActiveLines + Picture::kBorder;
  std::int64_t line_at_ = 0; // when it began, in 48 MHz ticks
  std::int64_t served_ = -1; // the last of the line's slots in which the picture has had the RAM
  std::uint8_t count_ = 1;   // the picture's interrupts since the last look
  FloppyLine fdc_line_ = FloppyLine::kNone;
  bool fdc_interrupt_ = false;
  std::int64_t fdc_time_ = 0;
  std::uint8_t drive_control_ = 0;
  std::array<bool, 2> changed_{};
  std::array<int, 2> head_at_{};
  int outputs_ = 0; // the light and the monitor's power
  bool bleep_ = false;
  bool bleep_high_ = false;
  int bleep_level_ = 0;
  int volume_ = 0;
  std::int64_t tick_at_ = 0;
  std::int64_t step_at_ = 0;
  std::int64_t flash_time_ = 0;
  std::int64_t serial_time_ = 0; // in the ports' own clocks
  std::int64_t mouse_at_ = 0;
  std::uint8_t printer_data_ = 0;
  std::uint8_t printer_control_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain boot_domain_{"Boot ROM", std::span(system_).first(kBootSize), false};
};

// The disks are a PC's, of 720K or 1.44M.
std::optional<Pcw16::Written> Pcw16::write_floppy(const devices::FluxDisk& disk, const std::string& name) const {
  constexpr int kHighDensityCells = 150'000; // between the two densities' tracks
  const auto first = disk.track(0, 0);
  const bool high = first != nullptr && first->cell_count() > kHighDensityCells;
  const devices::DiskGeometry geometry{disk.cylinders(), 2, high ? 18 : 9, 512, 1, 78};
  auto written = devices::checked_disk(
      disk, devices::pc_sectors_from_flux(disk, geometry), "img",
      [geometry](std::span<const std::uint8_t> image) { return devices::flux_from_pc_sectors(image, geometry); });
  if (!name.ends_with("." + written.extension) && !(written.extension == "img" && name.ends_with(".ima"))) {
    written.converted = true;
  }
  return written;
}

class Pcw16Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pcw16",
                                "Amstrad PcW16",
                                "PcW16",
                                "Amstrad PcW16",
                                "Vitrine contributors",
                                "A word processor with a desktop, a mouse and its documents in flash memory.",
                                "Amstrad",
                                1995};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80 compatible, 16 MHz (in Amstrad's Anne chip)", "Anne: 640 x 480 in paper white", "Beeper",
         "1M, and 1M of flash memory (Intel 28F008SA)", "3.5-inch disk drive, 1.44M (Winbond W83787 Super I/O)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pcw16.system",
         "PcW16 flash memory with system 1.12",
         true,
         {{"8a5c05de92e7b2c5acdfb038217503ad363285b5", kSystemSize, "pcw045.sys", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pcw16>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return ibmpc::Keyboard::bindings();
  }
};

} // namespace

const CoreFactory& pcw16_factory() {
  static const Pcw16Factory factory;
  return factory;
}

} // namespace vitrine::cores
