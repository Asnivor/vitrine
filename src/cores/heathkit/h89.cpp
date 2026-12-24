// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Heath's All-in-One Computer of 1979: the H19 terminal's case with a second Z80 beside it, on a board of its own that
// talks to the terminal by a serial line. The H88 has the cassette interface, the H89 a disk drive.
//
//   &0000  the monitor ROM, 2K
//   &1400  1K of RAM for the disk's ROM, which can be written while the controller says so
//   &1800  the disk controller's ROM, 2K
//   &2000  RAM
//
// With the general purpose port's bit 5 set, the first 8K are RAM too: for CP/M. In a machine of 48K or less it is the
// memory above the rest that moves there.
//
// The memory's and the ports' maps, the interrupts and the single-step logic are described by MAME's driver
// (src/mame/heathzenith/h89.cpp, src/devices/bus/heathzenith/, BSD-3-Clause, Sandro Ronco and Mark Garlanger). See
// docs/heathkit.md.

#include "cores/heathkit/h89.h"

#include "cores/heathkit/cassette_card.h"
#include "cores/heathkit/h17_drives.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ins8250/ins8250.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::heathkit {
namespace {

using namespace vitrine::emu;

// The terminal's crystal, which the computer's board has too.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuClocks = 6;
constexpr int kDiskClocks = kClockHz / devices::H17Controller::kClockHz;
constexpr int kTimerClocks = kClockHz / 500; // 2 ms
// The two computers in the case run side by side, a few states of each at a time.
constexpr int kTerminalClocks = 16 * kCpuClocks;

constexpr std::uint16_t kFloppyRam = 0x1400;
constexpr std::uint16_t kFloppyRom = 0x1800;
constexpr std::uint16_t kMainRam = 0x2000;
constexpr std::size_t kAddressSpace = 0x10000;
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kMonitorSize = 2 * kKilobyte;
constexpr std::size_t kFloppyRomSize = 2 * kKilobyte;

class H89;

struct Link {
  H89* machine_;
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

class H89 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit H89(const CoreCreateParams& params)
      : MachineBase("Heathkit", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        has_disks_(params.sync_settings.get_string("model") != "h88"), cpu_(Link{this}), console_(controller_, params),
        cassette_(clock_, kClockHz), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const std::string memory = sync.get_string("ram");
    const std::size_t sold_with = has_disks_ ? 48 : 16;
    ram_size_ = (memory == "model" ? sold_with : static_cast<std::size_t>(std::stoi(memory))) * kKilobyte;
    monitor_ = required_firmware(params, has_disks_ ? "heathkit.mtr89" : "heathkit.mtr88", kMonitorSize);
    if (has_disks_) {
      floppy_rom_ = required_firmware(params, "heathkit.h17", kFloppyRomSize);
      disks_.attach(bay_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
      offer<DriveLight>(disks_);
    } else {
      cassette_.attach(controller_, bay_);
      cassette_.set_accelerated(sync.get_bool("accelerate"));
      offer<TapeDeckStatus>(cassette_.player());
      offer<DriveLight>(cassette_);
    }
    add_power_buttons();

    constexpr int kNoMemoryTest = 0x20;
    constexpr int kBaud19200 = 0x40;
    constexpr int kAutoBoot = 0x80;
    switches_ = static_cast<std::uint8_t>((sync.get_bool("memory_test") ? 0 : kNoMemoryTest) |
                                          (sync.get_string("baud") == "19200" ? kBaud19200 : 0) |
                                          (has_disks_ && sync.get_bool("auto_boot") ? kAutoBoot : 0));

    monitor_domain_.rebind(std::span(monitor_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(monitor_domain_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    console_.sample(input);
    if (console_.keyboard().reset() && !terminal_reset_held_) {
      reset_line();
    }
    terminal_reset_held_ = console_.keyboard().reset();
    if (!has_disks_) {
      cassette_.sample(input);
    }
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not

    const bool held = reset_held_ || terminal_reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      if (!held) {
        cpu_.ExecuteOne();
      }
      advance_clock(kCpuClocks);
      if (clock_ >= next_event_) {
        run_devices();
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override {
    console_.put_settings(settings);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("h89", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("floppy_ram", std::span(floppy_ram_));
      archive.sync("port", port_);
      archive.sync("waiting_levels", waiting_levels_);
      archive.sync("fetches_to_step", fetches_to_step_);
      archive.sync("terminal_reset_held", terminal_reset_held_);
      archive.sync("break_seen", break_seen_);
      archive.sync("next_timer", next_timer_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("next_event", next_event_);
      archive.sync("serial_clock", serial_clock_);
      cpu_.sync_state(archive);
      serial_.sync_state(archive);
      console_.sync_state(archive);
      if (has_disks_) {
        disks_.sync_state(archive);
      } else {
        cassette_.sync_state(archive);
        tape_sound_.sync_state(archive);
      }
    });
  }

private:
  // The interrupt levels, each of which calls its number times eight.
  enum Level : std::uint8_t { kTimerLevel = 1, kStepLevel = 2, kConsoleLevel = 3 };
  // The general purpose port.
  static constexpr int kSingleStep = 0x01;
  static constexpr int kTimerOn = 0x02;
  static constexpr int kRamAtZero = 0x20;
  static constexpr int kSecondSide = 0x40;
  // The single-step logic counts instruction fetches from the EI that ends the monitor's routine.
  static constexpr int kWaitingForEi = 3;

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    floppy_ram_.fill(0);
    console_.terminal().power_on();
    reset_line();
  }

  void reset_line() override {
    cpu_.Reset();
    cpu_.FlagI = false;
    cpu_.SetNonMaskableInterrupt(false);
    waiting_levels_ = 0;
    serial_.reset();
    console_.terminal().reset();
    if (has_disks_) {
      disks_.controller().reset();
    } else {
      cassette_.reset();
    }
    write_general_port(0);
    exchange();
  }

  // ---- memory ----
  // Where an address is in the RAM chips, or past their end.
  [[nodiscard]] std::size_t ram_place(std::uint16_t address) const {
    if (ram_size_ == kAddressSpace) {
      return address;
    }
    if (address >= kMainRam) {
      // with RAM at 0 the top 8K have gone there
      const std::size_t end = (port_ & kRamAtZero) != 0 ? ram_size_ : ram_size_ + kMainRam;
      return address < end ? static_cast<std::size_t>(address - kMainRam) : kAddressSpace;
    }
    return (port_ & kRamAtZero) != 0 ? ram_size_ - kMainRam + address : kAddressSpace;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kMainRam && (port_ & kRamAtZero) == 0) {
      if (address < monitor_.size()) {
        return monitor_[address];
      }
      if (has_disks_ && address >= kFloppyRom) {
        return floppy_rom_[address - kFloppyRom];
      }
      return has_disks_ && address >= kFloppyRam ? floppy_ram_[address - kFloppyRam] : 0xFF;
    }
    const std::size_t place = ram_place(address);
    return place < ram_.size() ? ram_[place] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (has_disks_ && (port_ & kRamAtZero) == 0 && address >= kFloppyRam && address < kFloppyRom &&
        disks_.controller().ram_writable()) {
      floppy_ram_[address - kFloppyRam] = value;
    }
    const std::size_t place = ram_place(address);
    if (place < ram_.size()) {
      ram_[place] = value;
    }
  }

  // ---- interrupts ----
  void set_level(Level level, bool on) {
    const auto bit = static_cast<std::uint8_t>(1 << level);
    waiting_levels_ = static_cast<std::uint8_t>(on ? waiting_levels_ | bit : waiting_levels_ & ~bit);
    cpu_.FlagI = waiting_levels_ != 0;
  }
  // What the processor finds on its bus: a call to the lowest level's routine.
  [[nodiscard]] std::uint8_t interrupt_instruction() const {
    constexpr int kRestart = 0xC7;
    constexpr int kNothing = 0x00;
    if (waiting_levels_ == 0) {
      return kNothing;
    }
    return static_cast<std::uint8_t>(kRestart | std::countr_zero(waiting_levels_) << 3);
  }
  void fetched(std::uint8_t value) {
    constexpr int kEnableInterrupts = 0xFB;
    if (fetches_to_step_ == 0 || (fetches_to_step_ == kWaitingForEi && value != kEnableInterrupts)) {
      return;
    }
    --fetches_to_step_;
    if (fetches_to_step_ == 0) {
      set_level(kStepLevel, true);
    }
  }

  // ---- the ports ----
  enum Port : std::uint8_t {
    kDisk = 0x7C,
    kSerial = 0xE8,
    kGeneral = 0xF2,
    kCassetteData = 0xF8,
    kCassetteControl = 0xF9
  };
  static constexpr int kDiskPorts = 4;
  static constexpr int kSerialPorts = 8;

  [[nodiscard]] bool is_disk(std::uint8_t port) const { return has_disks_ && port / kDiskPorts == kDisk / kDiskPorts; }
  // The H8's front panel was here. Touching it interrupts the processor, whose monitor then does what the panel would
  // have.
  [[nodiscard]] static bool is_panel(std::uint8_t port) {
    return port == 0xF0 || port == 0xF1 || port == 0xFA || port == 0xFB;
  }
  void panel_touched() {
    cpu_.SetNonMaskableInterrupt(true);
    cpu_.SetNonMaskableInterrupt(false);
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (is_disk(port)) {
      disks_.controller().run_to(clock_ / kDiskClocks);
      return disks_.controller().read(port - kDisk);
    }
    if (port / kSerialPorts == kSerial / kSerialPorts) {
      run_serial();
      const std::uint8_t value = serial_.read(port - kSerial);
      exchange();
      return value;
    }
    if (is_panel(port)) {
      panel_touched();
      return 0;
    }
    if (port == kGeneral) {
      return switches_;
    }
    if (!has_disks_ && port == kCassetteData) {
      return cassette_.read_data();
    }
    if (!has_disks_ && port == kCassetteControl) {
      return cassette_.read_status();
    }
    return 0xFF;
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    if (is_disk(port)) {
      disks_.controller().run_to(clock_ / kDiskClocks);
      disks_.controller().write(port - kDisk, value);
    } else if (port / kSerialPorts == kSerial / kSerialPorts) {
      run_serial();
      serial_.write(port - kSerial, value);
      exchange();
    } else if (is_panel(port)) {
      panel_touched();
    } else if (port == kGeneral) {
      write_general_port(value);
    } else if (!has_disks_ && port == kCassetteData) {
      cassette_.write_data(value);
    } else if (!has_disks_ && port == kCassetteControl) {
      cassette_.write_control(value);
    }
  }

  void write_general_port(std::uint8_t value) {
    port_ = value;
    set_level(kTimerLevel, false);
    if ((value & kSingleStep) == 0) {
      fetches_to_step_ = kWaitingForEi;
      set_level(kStepLevel, false);
    }
    if (has_disks_) {
      disks_.controller().run_to(clock_ / kDiskClocks);
      disks_.controller().set_side((value & kSecondSide) != 0 ? 1 : 0);
    }
  }

  // ---- everything that goes on beside the processor ----
  void run_devices() {
    if (clock_ >= next_timer_) {
      next_timer_ += kTimerClocks;
      if ((port_ & kTimerOn) != 0) {
        set_level(kTimerLevel, true);
      }
    }
    if (clock_ >= next_terminal_) {
      next_terminal_ += kTerminalClocks;
      console_.run_to(clock_, synth_, sound_time());
      run_serial();
      exchange();
    }
    if (!has_disks_) {
      cassette_.catch_up();
      tape_sound_.set_level(synth_, sound_time(), cassette_.sound());
    }
    next_event_ = std::min(next_timer_, next_terminal_);
  }

  // The computer's serial chip has a crystal of 1.8432 MHz: three clocks in twenty.
  void run_serial() {
    const std::int64_t now = clock_ * 3 / 20;
    serial_.clock(now - serial_clock_);
    serial_clock_ = now;
  }
  // The wires between the two chips.
  void exchange() {
    auto& terminal = console_.terminal();
    std::uint8_t value = 0;
    if (terminal.take_sent(value)) {
      serial_.receive(value);
    }
    if (terminal.sending_break() && !break_seen_) {
      serial_.receive(0, devices::Ins8250::kBreak | devices::Ins8250::kFramingError);
    }
    break_seen_ = terminal.sending_break();
    if (serial_.take_sent(value)) {
      terminal.receive(value);
    }
    terminal.set_modem_lines({serial_.request_to_send(), serial_.data_terminal_ready(), true});
    serial_.set_modem_inputs({terminal.request_to_send(), terminal.data_terminal_ready(), false, false});
    set_level(kConsoleLevel, serial_.interrupt());
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"heathkit"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  const bool has_disks_;
  Cpu cpu_;
  H19Console console_;
  devices::Ins8250 serial_{devices::Ins8250::Model::k8250};
  CassetteCard cassette_;
  H17Drives disks_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape"};

  std::array<std::uint8_t, kAddressSpace> ram_{};
  std::array<std::uint8_t, kKilobyte> floppy_ram_{};
  std::vector<std::uint8_t> monitor_;
  std::vector<std::uint8_t> floppy_rom_;
  std::size_t ram_size_ = 0;
  std::uint8_t switches_ = 0; // SW501

  std::uint8_t port_ = 0;           // the general purpose port
  std::uint8_t waiting_levels_ = 0; // a bit for each interrupt
  int fetches_to_step_ = kWaitingForEi;
  bool terminal_reset_held_ = false;
  bool break_seen_ = false;
  std::int64_t next_timer_ = kTimerClocks;
  std::int64_t next_terminal_ = kTerminalClocks;
  std::int64_t next_event_ = 0;
  std::int64_t serial_clock_ = 0; // in its own clocks

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain monitor_domain_{"Monitor ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->peek(address);
  if ((machine_->port_ & H89::kSingleStep) != 0) {
    machine_->fetched(value);
  }
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
std::uint8_t Link::FetchDB() { return machine_->interrupt_instruction(); }

} // namespace

std::unique_ptr<emu::Core> create_h89(const emu::CoreCreateParams& params) { return std::make_unique<H89>(params); }

} // namespace vitrine::cores::heathkit
