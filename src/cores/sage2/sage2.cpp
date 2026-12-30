// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/sage/sage2.cpp (BSD-3-Clause, Curt Coder), for the memory map, the ports' bits and the
// interrupts' wiring
// Modifications: written anew as a machine of Vitrine's

// The Sage II (Sage Computer Technology, Reno, 1982): a 68000 at 8 MHz with up to 512K of RAM and two 5.25-inch
// drives of 640K in a low box, and no picture of its own: it talks to a terminal at 19200 baud. Its systems are the
// UCSD p-System, which it was sold with, and CP/M-68K.
//
//   &000000  RAM, 128K to 512K. After a reset the ROM is here, until the first read of it at its own address.
//   &FE0000  the ROM, 8K: the start-up test, the loader and a debugger
//   &FFC000  the devices, each on the low byte of its words:
//     &FFC001  8253 (U75): counter 0 divides 64 kHz for the other 8253, counters 1 and 2 make the two baud rates
//     &FFC011  the IEEE-488 controller, which isn't here
//     &FFC021  8255: the switches J7 (A) and J6 (B), and the disk drives' lines (C)
//     &FFC031  8251: the second serial port ("modem")
//     &FFC041  8259
//     &FFC051  uPD765
//     &FFC061  8255: the printer's data (A), its and the disk's status (B), the control lines (C)
//     &FFC071  8251: the terminal
//     &FFC081  8253 (U74): the system's timers
//
// The 68000's interrupts: 1 the 8259 (asked which by its poll command, for the 68000 gives it no acknowledge), 5 a
// character from the terminal, 6 the disk controller when the program lets it, 7 a memory parity error, which never
// comes. The 8259's inputs: 0 and 6 the timers, 1 to 3 the serial ports, 5 the printer's acknowledge, 7 a line of the
// second 8255.
//
// The ROM was read to find what it needs (the addresses are its own): it sizes the memory by writing and reading
// (&01A2), sets the terminal's rate from J7 (&02A0) and takes the disk's bytes by watching the controller's INT line in
// the 8255 (&1672). See docs/sage2.md.

#include "cores/sage2/sage2.h"

#include "Moira.h"
#include "cores/cpm/mono_screen.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/terminal_keyboard.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"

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
namespace sage2 {

using namespace vitrine::emu;
using devices::AsciiTerminal;

constexpr int kClockHz = 8'000'000;   // the 16 MHz crystal, halved
constexpr int kFrameCycles = 133'333; // the terminal's picture: 60 a second
constexpr int kTickCycles = 125;      // 64 kHz, which the timers count
constexpr int kBaudCycles = 13;       // 615.4 kHz, which the baud rates are divided from
constexpr std::int64_t kTerminalBaud = 19'200;
constexpr std::int64_t kCharacterCycles = kClockHz * 10 / kTerminalBaud;

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::uint32_t kRamSpace = 0x080000;
constexpr std::uint32_t kRomStart = 0xFE0000;
constexpr std::uint32_t kRomEnd = 0xFE4000;
constexpr std::uint32_t kDevices = 0xFFC000;
constexpr std::uint32_t kDevicesEnd = 0xFFC100;
constexpr std::size_t kRomHalf = 0x1000;
constexpr std::size_t kKilobyte = 1024;

// The devices, by the sixteen addresses each has.
constexpr std::uint32_t kBaudTimers = 0x00;
constexpr std::uint32_t kFloppyPort = 0x20;
constexpr std::uint32_t kModemPort = 0x30;
constexpr std::uint32_t kInterrupts = 0x40;
constexpr std::uint32_t kFloppyController = 0x50;
constexpr std::uint32_t kPrinterPort = 0x60;
constexpr std::uint32_t kTerminalPort = 0x70;
constexpr std::uint32_t kIntervalTimers = 0x80; // and all above it

// The first 8255's port C: the disk drives.
constexpr std::uint8_t kTerminalCount = 0x01;  // TC+
constexpr std::uint8_t kDrivesReady = 0x02;    // RDY+: what the controller's READY input is given
constexpr std::uint8_t kFloppyInterrupt = 0x04; // FDIE+: the controller's INT reaches the 68000
constexpr std::uint8_t kSelect0 = 0x08;        // SL0-
constexpr std::uint8_t kSelect1 = 0x10;        // SL1-
constexpr std::uint8_t kMotorsOff = 0x20;      // MOT-
constexpr std::uint8_t kFloppyReset = 0x80;    // FRES+

// The second 8255's port B, all inputs.
constexpr std::uint8_t kFloppyRequest = 0x01;  // FDI+: the controller's INT
constexpr std::uint8_t kWriteProtected = 0x02; // WP+
constexpr std::uint8_t kNoRing = 0x04;         // RG-
constexpr std::uint8_t kNoCarrier = 0x08;      // CD-
constexpr std::uint8_t kPrinterSelected = 0x40;
constexpr std::uint8_t kPrinterNoFault = 0x80;
// And its port C, all outputs.
constexpr std::uint8_t kSoftwareInterrupt = 0x04; // SI+, to the 8259's input 7
constexpr std::uint8_t kPrinterStrobe = 0x10;     // STROBE-
constexpr std::uint8_t kKeepAcknowledge = 0x40;   // low clears the printer's acknowledge

// The switches J7.
constexpr std::uint8_t kBaud19200 = 0x07;
constexpr std::uint8_t kBootDebugger = 0x30;
constexpr std::uint8_t kBootFloppy = 0x20;
constexpr std::uint8_t kDrives96Tpi = 0x40;
constexpr std::uint8_t kNoService = 0x80;
// J6: the machine's address on the IEEE-488 bus, as it left the works.
constexpr std::uint8_t kBusAddress = 0x07;

// The 8259's inputs.
enum Request {
  kTimer2 = 0,
  kModemReceived,
  kTerminalSent,
  kModemSent,
  kModemLine,
  kPrinterAcknowledge,
  kTimer0,
  kSoftware,
};

// The 68000's levels.
constexpr int kControllerLevel = 1;
constexpr int kTerminalLevel = 5;
constexpr int kFloppyLevel = 6;

constexpr const char* kRomEven = "sage2.u17";
constexpr const char* kRomOdd = "sage2.u18";

// 80 tracks on each of two sides, of eight sectors of 512 bytes.
constexpr devices::DiskGeometry kDiskGeometry{80, 2, 8, 512, 1, 80};

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Sage II needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<std::uint8_t> system_rom(const CoreCreateParams& params) {
  const auto even = firmware_data(params, kRomEven, kRomHalf);
  const auto odd = firmware_data(params, kRomOdd, kRomHalf);
  std::vector<std::uint8_t> rom(even.size() + odd.size());
  for (std::size_t index = 0; index < even.size(); ++index) {
    rom[2 * index] = even[index];
    rom[2 * index + 1] = odd[index];
  }
  return rom;
}

AsciiTerminal::Type terminal_type(const std::string& name) {
  return name == "adm3a"  ? AsciiTerminal::Type::kAdm3a
         : name == "vt52" ? AsciiTerminal::Type::kVt52
                          : AsciiTerminal::Type::kTelevideo;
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

// The board. Time is the 68000's clock: Moira reports each step of a bus cycle and the rest is brought up to it, the
// timers and the serial lines 64,000 times a second. The class is in this file because Moira is built in a private
// namespace for this core.
class Machine final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("Sage II", kClockHz, kFrameCycles), rom_(system_rom(params)),
        ram_(static_cast<std::size_t>(std::stoi(std::string(params.sync_settings.get_string("ram")))) * kKilobyte),
        switches_(static_cast<std::uint8_t>(
            kBaud19200 | kDrives96Tpi | kNoService |
            (params.sync_settings.get_string("boot") == "debugger" ? kBootDebugger : kBootFloppy))),
        disks_(kDiskGeometry, {"img", "imd", "td0", "dsk"}, kClockHz), keyboard_(controller_),
        terminal_(terminal_type(params.sync_settings.get_string("terminal"))) {
    add_power_buttons();
    disks_.attach(bay_);
    drive_units_ = {disks_.controller().drives[0], disks_.controller().drives[1]};
    disks_.controller().ready_tied = true; // READY is the 8255's to give
    // Let go with READY up, the chip finds all four units changed and says so once: the ROM (&17C4) and the systems
    // take one Sense Interrupt Status and then wait for their RECALIBRATE's interrupt.
    disks_.controller().ready_changes_share_irq = true;

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(screen_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(light_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    sample_keyboard(input);
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    disks_.catch_up(clock_);
    const std::int64_t frame_start = clock_ - frame_cycle_;
    bell_.run_to(std::min(clock_, frame_start + kFrameCycles - 1), frame_start, synth_);
    constexpr std::uint64_t kBlink = 16; // half of the cursor's, in frames
    terminal_.draw(screen_.line(0), screen_.line(1) - screen_.line(0),
                   {screen_.ink(cpm::MonoScreen::kDark), screen_.ink(cpm::MonoScreen::kDim),
                    screen_.ink(cpm::MonoScreen::kBright)},
                   (static_cast<std::uint64_t>(counters().frame) & kBlink) == 0);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("sage2", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("rom_low", rom_low_);
      archive.sync("floppy_lines", floppy_lines_);
      archive.sync("printer_lines", printer_lines_);
      archive.sync("acknowledged", acknowledged_);
      archive.sync("interrupt_level", interrupt_level_);
      archive.sync("next_tick", next_tick_);
      archive.sync("baud_phase", baud_phase_);
      archive.sync_array("baud_clocks", std::span(baud_clocks_));
      archive.sync("next_key", next_key_);
      archive.section("baud_timers", 1, [&] { baud_timers_.sync_state(archive); });
      archive.section("interval_timers", 1, [&] { interval_timers_.sync_state(archive); });
      interrupts_.sync_state(archive);
      archive.section("terminal_port", 1, [&] { terminal_port_.sync_state(archive); });
      archive.section("modem_port", 1, [&] { modem_port_.sync_state(archive); });
      archive.section("floppy_port", 1, [&] { floppy_port_.sync_state(archive); });
      archive.section("printer_port", 1, [&] { printer_port_.sync_state(archive); });
      disks_.sync_state(archive);
      keyboard_.sync_state(archive);
      terminal_.sync_state(archive);
      bell_.sync_state(archive);
      printer_.sync_state(archive);
    });
    if (archive.is_reading()) {
      wire_drives(); // which drive the controller has isn't its own state
    }
  }

  // ---- the bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask;
    if (address >= kRomStart && address < kRomEnd) {
      rom_low_ = false; // the first read of the ROM at its own address puts the RAM where it belongs
      return rom_word(address);
    }
    if (address < kRamSpace) {
      if (rom_low_) {
        return rom_word(address);
      }
      if (address < ram_.size()) {
        debug_.ram_access(address, false);
        const std::uint8_t* memory = &ram_[address & ~1u];
        return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
      }
      return 0xFFFF;
    }
    if (address >= kDevices && address < kDevicesEnd && (lanes & 1) != 0) {
      return static_cast<std::uint16_t>(0xFF00 | read_device(address));
    }
    return 0xFFFF;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask;
    if (address < kRamSpace) {
      if (rom_low_ || address >= ram_.size()) {
        return;
      }
      debug_.ram_access(address, true);
      std::uint8_t* memory = &ram_[address & ~1u];
      if ((lanes & 2) != 0) {
        memory[0] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((lanes & 1) != 0) {
        memory[1] = static_cast<std::uint8_t>(value & 0xFF);
      }
      return;
    }
    if (address >= kDevices && address < kDevicesEnd && (lanes & 1) != 0) {
      write_device(address, static_cast<std::uint8_t>(value & 0xFF));
    }
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (address >= kRomStart && address < kRomEnd) {
      return rom_[address % rom_.size()];
    }
    if (address < kRamSpace) {
      if (rom_low_) {
        return rom_[address % rom_.size()];
      }
      return address < ram_.size() ? ram_[address] : std::uint8_t{0xFF};
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    while (clock_ >= next_tick_) {
      next_tick_ += kTickCycles;
      tick();
    }
    if (disks_.busy()) {
      // a byte every 256 cycles, which the program waits for by the controller's INT
      disks_.catch_up(clock_);
      update_interrupts();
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

  // What the terminal shows, a byte a character, for the tools and the tests.
  class TerminalScreen final : public MemoryDomain {
  public:
    explicit TerminalScreen(const AsciiTerminal& terminal) : terminal_(terminal) {}
    [[nodiscard]] std::string_view name() const override { return "Terminal"; }
    [[nodiscard]] std::uint64_t size() const override {
      return static_cast<std::uint64_t>(AsciiTerminal::kRows) * AsciiTerminal::kColumns;
    }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      const auto place = static_cast<int>(address % size());
      return static_cast<std::uint8_t>(
          terminal_.character(place / AsciiTerminal::kColumns, place % AsciiTerminal::kColumns));
    }
    void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

  private:
    const AsciiTerminal& terminal_;
  };

  // The first 8255: both sets of switches, and the drives' lines, which are followed after each write.
  struct SwitchWiring {
    Machine& machine_;
    void ppi_port_a_output(int /*value*/) {}
    [[nodiscard]] int ppi_port_a_input() const { return machine_.switches_; }
    [[nodiscard]] int ppi_port_b_input() const { return kBusAddress; }
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_c_pins() const { return 0xFF; }
  };

  // The second: the printer's data, and the status of the printer and the disk.
  struct PrinterWiring {
    Machine& machine_;
    void ppi_port_a_output(int value) { machine_.printer_.data(static_cast<std::uint8_t>(value)); }
    [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine_.read_status_port(); }
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_c_pins() const { return 0xFF; }
  };

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    terminal_.reset();
    keyboard_.reset();
    next_tick_ = clock_ + kTickCycles;
    baud_phase_ = 0;
    baud_clocks_ = {};
    next_key_ = 0;
    reset_line();
  }

  void reset_line() override {
    rom_low_ = true;
    baud_timers_.reset();
    interval_timers_.reset();
    for (int channel = 0; channel < kTimerChannels; ++channel) {
      baud_timers_.gate(channel, true); // the gates are all tied high
      interval_timers_.gate(channel, true);
    }
    interrupts_.reset();
    terminal_port_.reset();
    terminal_port_.set_data_set_ready(true);
    modem_port_.reset();
    floppy_port_.reset();
    printer_port_.reset();
    disks_.reset(clock_);
    floppy_lines_ = 0xFF; // an 8255's ports are inputs after a reset, and their pins are pulled up
    printer_lines_ = static_cast<std::uint8_t>(~kSoftwareInterrupt);
    acknowledged_ = false;
    wire_drives();
    refresh_requests();
    interrupt_level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- memory ----
  [[nodiscard]] std::uint16_t rom_word(std::uint32_t address) const {
    const std::size_t offset = (address & ~1u) % rom_.size();
    return static_cast<std::uint16_t>((rom_[offset] << 8) | rom_[offset + 1]);
  }

  // ---- the devices ----
  [[nodiscard]] std::uint8_t read_device(std::uint32_t address) {
    const std::uint32_t offset = address & 0xFF;
    const int reg = static_cast<int>(offset >> 1);
    std::uint8_t value = 0xFF;
    switch (offset < kIntervalTimers ? offset & 0xF0 : kIntervalTimers) {
    case kBaudTimers:
      value = baud_timers_.read(reg & 3);
      break;
    case kFloppyPort:
      value = static_cast<std::uint8_t>(floppy_port_.read(reg & 3));
      break;
    case kModemPort:
      value = (reg & 1) == 0 ? modem_port_.read_data() : modem_port_.status();
      break;
    case kInterrupts:
      value = interrupts_.read(reg & 1);
      break;
    case kFloppyController:
      disks_.catch_up(clock_);
      value = (reg & 1) == 0 ? disks_.controller().read_status() : disks_.controller().read_data();
      break;
    case kPrinterPort:
      value = static_cast<std::uint8_t>(printer_port_.read(reg & 3));
      break;
    case kTerminalPort:
      polled_ = true;
      value = (reg & 1) == 0 ? terminal_port_.read_data() : terminal_port_.status();
      break;
    case kIntervalTimers:
      value = interval_timers_.read(reg & 3);
      break;
    default: // the IEEE-488 controller's place
      break;
    }
    refresh_requests();
    return value;
  }

  void write_device(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t offset = address & 0xFF;
    const int reg = static_cast<int>(offset >> 1);
    switch (offset < kIntervalTimers ? offset & 0xF0 : kIntervalTimers) {
    case kBaudTimers:
      baud_timers_.write(reg & 3, value);
      break;
    case kFloppyPort:
      floppy_port_.write(reg & 3, value);
      set_floppy_lines(port_c_pins(floppy_port_));
      break;
    case kModemPort:
      write_serial(modem_port_, kModemSent, reg, value);
      break;
    case kInterrupts:
      interrupts_.write(reg & 1, value);
      break;
    case kFloppyController:
      if ((reg & 1) != 0) {
        disks_.catch_up(clock_);
        disks_.controller().write_data(value);
      }
      break;
    case kPrinterPort:
      printer_port_.write(reg & 3, value);
      // SI+ is taken to rest low while the port isn't an output yet, or the 8259 would see a request at power on
      set_printer_lines(printer_port_.dir_cl_input()
                            ? static_cast<std::uint8_t>(port_c_pins(printer_port_) & ~kSoftwareInterrupt)
                            : port_c_pins(printer_port_));
      break;
    case kTerminalPort:
      write_serial(terminal_port_, kTerminalSent, reg, value);
      break;
    case kIntervalTimers:
      interval_timers_.write(reg & 3, value);
      break;
    default:
      break;
    }
    refresh_requests();
  }

  // A character written takes TxRDY down until it has moved into the chip's shift register. That is at once when
  // nothing is being sent, and the 8259 must still see the edge: the systems send each character from the interrupt
  // of the one before (the p-System's BIOS, loaded at &7C330: its handler at &7D454).
  void write_serial(devices::I8251& port, int sent_request, int reg, std::uint8_t value) {
    if ((reg & 1) == 0) {
      port.write_data(value);
      interrupts_.set_request(sent_request, false);
    } else {
      port.write_control(value);
    }
  }

  // Port C's pins: the latch where it is an output, and pulled up where it is an input.
  template <class Port>
  [[nodiscard]] static std::uint8_t port_c_pins(const Port& port) {
    int pins = port.port_c_latch();
    if (port.dir_cl_input()) {
      pins |= 0x0F;
    }
    if (port.dir_cu_input()) {
      pins |= 0xF0;
    }
    return static_cast<std::uint8_t>(pins);
  }

  // ---- the disk drives ----
  [[nodiscard]] devices::FloppyDrive* selected_drive() const {
    if ((floppy_lines_ & kSelect1) == 0) {
      return drive_units_[1];
    }
    return (floppy_lines_ & kSelect0) == 0 ? drive_units_[0] : nullptr;
  }

  // The controller's own drive select outputs go nowhere: whichever unit a command names, it gets the drive that the
  // 8255 has selected, and the READY that the 8255 gives. Held in reset, it sees none.
  void wire_drives() {
    devices::Upd765& controller = disks_.controller();
    const bool ready = (floppy_lines_ & (kDrivesReady | kFloppyReset)) == kDrivesReady;
    controller.drives.fill(ready ? selected_drive() : nullptr);
    controller.ready_all_units = ready;
  }

  void set_floppy_lines(std::uint8_t lines) {
    if (lines == floppy_lines_) {
      return;
    }
    const auto changed = static_cast<std::uint8_t>(lines ^ floppy_lines_);
    const auto rose = static_cast<std::uint8_t>(lines & changed);
    disks_.catch_up(clock_);
    floppy_lines_ = lines;
    if ((changed & kFloppyReset) != 0) {
      disks_.controller().reset(); // as the line rises, and again as the chip is let go
    }
    wire_drives();
    disks_.set_motors((lines & kMotorsOff) == 0);
    if ((rose & kTerminalCount) != 0) {
      disks_.controller().terminal_count();
    }
  }

  // The second 8255's port B.
  [[nodiscard]] int read_status_port() {
    disks_.catch_up(clock_);
    // the printer is neither busy nor out of paper
    int value = kNoRing | kNoCarrier | kPrinterSelected | kPrinterNoFault;
    if (disks_.controller().int_line()) {
      value |= kFloppyRequest;
    }
    const devices::FloppyDrive* drive = selected_drive();
    if (drive == nullptr || drive->write_protected()) {
      value |= kWriteProtected;
    }
    return value;
  }

  // ---- the printer and the second 8255's lines ----
  void set_printer_lines(std::uint8_t lines) {
    const auto changed = static_cast<std::uint8_t>(lines ^ printer_lines_);
    printer_lines_ = lines;
    const bool strobe = (lines & kPrinterStrobe) == 0;
    printer_.strobe(strobe);
    if ((changed & kPrinterStrobe) != 0 && !strobe) {
      acknowledged_ = true; // the printer answers as the strobe ends
    }
    if ((lines & kKeepAcknowledge) == 0) {
      acknowledged_ = false;
    }
  }

  // ---- interrupts ----
  // The 8259's inputs as they stand, and then the 68000's.
  void refresh_requests() {
    interrupts_.set_request(kTimer2, interval_timers_.output(2));
    interrupts_.set_request(kModemReceived, modem_port_.receive_ready());
    interrupts_.set_request(kTerminalSent, terminal_port_.transmit_ready());
    interrupts_.set_request(kModemSent, modem_port_.transmit_ready());
    interrupts_.set_request(kPrinterAcknowledge, acknowledged_);
    interrupts_.set_request(kTimer0, interval_timers_.output(0));
    interrupts_.set_request(kSoftware, (printer_lines_ & kSoftwareInterrupt) != 0);
    update_interrupts();
  }

  void update_interrupts() {
    int level = 0;
    if ((floppy_lines_ & kFloppyInterrupt) != 0 && disks_.controller().int_line()) {
      level = kFloppyLevel;
    } else if (terminal_port_.receive_ready()) {
      level = kTerminalLevel;
    } else if (interrupts_.interrupt()) {
      level = kControllerLevel;
    }
    if (level != interrupt_level_) {
      interrupt_level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- 64,000 times a second ----
  void tick() {
    // U75's counter 0 divides the 64 kHz for U74's counter 0; U74's counter 1 divides it for its counter 2.
    const int carried = baud_timers_.clock(0, 1);
    if (carried != 0) {
      interval_timers_.clock(0, carried);
    }
    const int pulses = interval_timers_.clock(1, 1);
    if (pulses != 0) {
      interval_timers_.clock(2, pulses);
    }
    // U75's counters 1 and 2 make the serial chips' clocks, sixteen to a bit.
    baud_phase_ += kTickCycles;
    const int edges = baud_phase_ / kBaudCycles;
    baud_phase_ %= kBaudCycles;
    baud_clocks_[0] += baud_timers_.clock(1, edges);
    baud_clocks_[1] += baud_timers_.clock(2, edges);

    terminal_port_.run_to(baud_clocks_[0]);
    const int sent = terminal_port_.take_sent();
    if (sent >= 0) {
      terminal_.receive(static_cast<std::uint8_t>(sent));
      if (terminal_.take_bell()) {
        bell_.ring(clock_);
      }
    }
    modem_port_.run_to(baud_clocks_[1]);
    modem_port_.take_sent(); // nothing is on the second line
    // The terminal sends a character in ten bits' time, and waits for the last one to be taken: a person's typing
    // never overruns the chip.
    if (terminal_.has_output() && clock_ >= next_key_ && !terminal_port_.receive_ready()) {
      terminal_port_.receive(*terminal_.take());
      next_key_ = clock_ + kCharacterCycles;
    }
    disks_.catch_up(clock_);
    refresh_requests();
  }

  // ---- the terminal's keyboard ----
  void sample_keyboard(const InputFrame& input) {
    const auto key = keyboard_.sample(input);
    if (!key) {
      return;
    }
    switch (*key) {
    case TerminalKeyboard::kUp:
      terminal_.send_arrow(AsciiTerminal::Arrow::kUp);
      break;
    case TerminalKeyboard::kDown:
      terminal_.send_arrow(AsciiTerminal::Arrow::kDown);
      break;
    case TerminalKeyboard::kRight:
      terminal_.send_arrow(AsciiTerminal::Arrow::kRight);
      break;
    case TerminalKeyboard::kLeft:
      terminal_.send_arrow(AsciiTerminal::Arrow::kLeft);
      break;
    default:
      terminal_.send(*key);
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"terminal"}; }

  static constexpr int kTimerChannels = 3;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  const std::uint8_t switches_; // J7
  Processor cpu_{*this};
  devices::I8253 baud_timers_;     // U75
  devices::I8253 interval_timers_; // U74
  devices::I8259 interrupts_;
  devices::I8251 terminal_port_;
  devices::I8251 modem_port_;
  SwitchWiring switch_wiring_{*this};
  PrinterWiring printer_wiring_{*this};
  devices::Ppi8255<SwitchWiring> floppy_port_{switch_wiring_};
  devices::Ppi8255<PrinterWiring> printer_port_{printer_wiring_};
  Upd765Station disks_;
  DiskLight light_{disks_};
  std::array<devices::FloppyDrive*, 2> drive_units_{};
  TerminalKeyboard keyboard_;
  AsciiTerminal terminal_;
  devices::TerminalBell bell_{kClockHz};
  cpm::MonoScreen screen_{AsciiTerminal::kWidth, AsciiTerminal::kHeight, 24, 9};
  ParallelPrinter printer_;
  SlotBay bay_;

  bool rom_low_ = true;
  std::uint8_t floppy_lines_ = 0xFF;
  std::uint8_t printer_lines_ = 0xFF;
  bool acknowledged_ = false; // the printer's, latched until the program clears it
  int interrupt_level_ = 0;
  std::int64_t next_tick_ = 0;
  int baud_phase_ = 0;                          // cycles towards the next 615 kHz edge
  std::array<std::int64_t, 2> baud_clocks_{};   // each serial chip's clocks so far
  std::int64_t next_key_ = 0;                   // when the terminal may send again

  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  TerminalScreen screen_domain_{terminal_};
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

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#include "moira_hooks.h"

class Sage2Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sage2",
                                "",
                                "Sage II",
                                "Sage II",
                                "Vitrine contributors",
                                "Sage Technology's fast 68000 computer in a low box with two floppy drives: the UCSD "
                                "p-System and CP/M-68K, on a terminal.",
                                "Sage Technology",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"sage2", "Motorola 68000, 8 MHz", "a serial terminal, 80x24 characters", "the terminal's bell",
         "128K to 512K", "two 5.25\" floppy disks of 640K (uPD765)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine of this board.", "sage2", {{"sage2", "Sage II"}});
      schema.add_enum("ram", "Memory", "The RAM on the board.", "512",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}});
      schema.add_enum("boot", "Starts from", "Switches 5 and 6 of J7: what the ROM does after its test.", "floppy",
                      {{"floppy", "The disk in the left drive"}, {"debugger", "The ROM's debugger"}});
      schema.add_enum("terminal", "Terminal", "Whose codes the terminal takes.", "televideo",
                      {{"televideo", "TeleVideo 920"}, {"adm3a", "Lear Siegler ADM-3A"}, {"vt52", "DEC VT52"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      cpm::add_phosphor_setting(schema, "Green");
      schema.add_int("bell_volume", "Terminal's bell", "The volume of the terminal's bell.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRomEven,
         "Sage II ROM 1.2, even bytes (U17)",
         true,
         {{"041cd9d4617473d089f31f18cbb375046c3b61bb", kRomHalf, "sage2.u17"}}},
        {kRomOdd,
         "Sage II ROM 1.2, odd bytes (U18)",
         true,
         {{"99436a6d166aa5280c3b2d28355c4d20528fe48c", kRomHalf, "sage2.u18"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return TerminalKeyboard::bindings(); }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace sage2

const emu::CoreFactory& sage2_factory() {
  static const sage2::Sage2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
