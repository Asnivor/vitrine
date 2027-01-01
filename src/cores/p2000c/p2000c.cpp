// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Philips P2000C of 1983, a portable computer for CP/M. docs/p2000c.md has the details.
//
// Two boards, each with a Z80. This is the main one: 64K, the disks and the ports. The other is a terminal
// (terminal.h), and a serial line joins them. Written from Philips's System Reference and Service Manual.

#include "cores/p2000c/p2000c.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/mono_screen.h"
#include "cores/p2000c/keyboard.h"
#include "cores/p2000c/terminal.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8257/i8257.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using p2000c::Terminal;

constexpr std::int64_t kCpuHz = 4'000'000;
// The terminal's picture: 98 characters of 2 cycles on each of 311 lines.
constexpr int kFrameTerminalCycles = 98 * 2 * 311;
constexpr std::int64_t kFrameCycles = kCpuHz * kFrameTerminalCycles / Terminal::kHertz;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::string_view kDiskMachine = "p2000c"; // in the table of CP/M disks

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_bool("printer", "Printer", "A printer on the printer port. What it prints is kept in a file.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Green");
    s.add_int("bell_volume", "Bell", "The volume of the bell.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The P2000C needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class P2000c final : public cpm::CpmMachine<P2000c>, private devices::I8257Host {
  using Base = cpm::CpmMachine<P2000c>;

public:
  explicit P2000c(const CoreCreateParams& params)
      : Base("P2000C Controller", static_cast<double>(kCpuHz), devices::FloppyDriveProfile{80, 2, 300, 400, 4, 15, 0}),
        rom_(required_rom(params, "p2000c.rom", kRomSize)),
        terminal_(controller_def_, required_rom(params, "p2000c.terminal", Terminal::kRomSize),
                  required_rom(params, "p2000c.font", Terminal::kFontSize)),
        dma_(static_cast<devices::I8257Host&>(*this)) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "bin", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = params.sync_settings.get_bool("printer");
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    fdc_.ready_all_units = true; // the ROM waits for the interrupt that this gives after a reset
    fdc_.configure_timing(kCpuHz);
    serial_.set_auto_enables(true);
    serial_.set_receive_fifo(true);
    serial_.set_transmit_listener(&P2000c::serial_sent, this);
    port_timers_.set_zero_count_listener(&P2000c::port_timer_ended, this);
    system_timers_.set_zero_count_listener(&P2000c::system_timer_ended, this);
    for (int channel = 0; channel < 3; ++channel) {
      port_timers_.set_trigger_clock(channel, kPortClockCycles, 0);
    }
    system_timers_.set_trigger_clock(kPrescaler, kPortClockCycles, 0);
    terminal_.set_speaker(&P2000c::speaker_changed, this);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return terminal_.view(); }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{Terminal::kHertz, kFrameTerminalCycles}; }
  void put_settings(const SettingsValues& settings) override {
    terminal_.set_phosphor(settings.get_string("phosphor"));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("p2000c", 1, [&] {
      sync_common(ar);
      ar.section("machine", 2, [&] {
        ar.sync("memory_mode", memory_mode_);
        ar.sync("disk_control", disk_control_);
        ar.sync("reti_watch", reti_.last());
        ar.sync("frame_end", frame_end_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("dma_time", dma_time_);
        ar.sync("printer_clock", printer_clock_);
        ar.sync("bus_held", bus_held_);
        ar.sync_array("ram", std::span(ram_));
        if (ar.section_version() >= 2) {
          ar.sync("half_clock", half_clock_);
        }
      });
      terminal_.sync_state(ar);
      port_timers_.sync_state(ar);
      system_timers_.sync_state(ar);
      serial_.sync_state(ar);
      printer_.sync_state(ar);
      dma_.sync_state(ar);
      bell_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      cpm::daisy_reti(port_timers_, system_timers_, serial_);
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) {
    if ((memory_mode_ & kMemory) != kExternalMemory) {
      ram_[address] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    switch (memory_mode_ & kMemory) {
    case kRomMemory:
      return address < kRomSize ? rom_[address] : ram_[address];
    case kExternalMemory: // on a card, of which there is none
      return 0xFF;
    default:
      return ram_[address];
    }
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    switch (port >> 1 & 0x1F) {
    case 0x00 >> 1:
    case 0x02 >> 1:
    case 0x04 >> 1:
    case 0x06 >> 1:
    case 0x08 >> 1:
      return dma_.read(port & 15);
    case 0x14 >> 1:
      return (port & 1) != 0 ? printer_.status() : printer_.read_data();
    case 0x18 >> 1:
      return kNoHardDisk;
    case 0x1A >> 1:
      return (port & 1) != 0 ? fdc_.read_data() : fdc_.read_status();
    case 0x20 >> 1:
    case 0x22 >> 1:
      return port_timers_.read(port & 3, time);
    case 0x24 >> 1:
    case 0x26 >> 1:
      return system_timers_.read(port & 3, time);
    case 0x28 >> 1:
    case 0x2A >> 1:
      return serial_.read(port >> 1 & 1, (port & 1) != 0);
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    switch (port >> 1 & 0x1F) {
    case 0x00 >> 1:
    case 0x02 >> 1:
    case 0x04 >> 1:
    case 0x06 >> 1:
    case 0x08 >> 1:
      dma_.write(port & 15, value);
      break;
    case 0x14 >> 1:
      if ((port & 1) != 0) {
        printer_.write_control(value);
      } else {
        printer_.write_data(value);
      }
      break;
    case 0x1A >> 1:
      if ((port & 1) != 0) {
        fdc_.write_data(value);
      }
      break;
    case 0x1E >> 1:
      if ((port & 1) != 0) {
        write_disk_control(value);
      } else {
        memory_mode_ = value;
      }
      break;
    case 0x20 >> 1:
    case 0x22 >> 1:
      port_timers_.write(port & 3, value, time);
      break;
    case 0x24 >> 1:
    case 0x26 >> 1:
      system_timers_.write(port & 3, value, time);
      break;
    case 0x28 >> 1:
    case 0x2A >> 1:
      serial_.write(port >> 1 & 1, (port & 1) != 0, value);
      terminal_.set_clear_to_send((serial_.wr(kTerminalLine, 5) & 0x80) != 0);
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(port_timers_, system_timers_, serial_).value_or(0xFF);
  }

  // The CPU's clock halves while the memory's port has the ROM in (its bit 1 clear), whose chips are slow: the service
  // manual's 2.4 and "Clock Generator".
  [[nodiscard]] bool bus_taken() {
    half_clock_ = !half_clock_ && (memory_mode_ & kRamClock) == 0;
    return bus_held_ || half_clock_;
  }
  void catch_up_disks() { run_dma(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    if (terminal_.take_picture_end() || time >= frame_end_) { // or its 6845 isn't set up yet
      frame_end_ = time + kFrameCycles * 3 / 2;
      frame_done_ = true;
      polled_ = polled_ || terminal_.listens();
    }
    cpu_.FlagI = cpm::daisy_request(port_timers_, system_timers_, serial_);
    constexpr std::int64_t kSliceCycles = 32;
    next_sync_ = dma_.active() ? time + 1 : time + kSliceCycles;
  }

private:
  // the DMA controller's channels
  static constexpr int kDiskChannel = 0;
  static constexpr int kTerminalChannel = 3;

  // the serial chip's
  static constexpr int kTerminalLine = 1;

  // the timers
  static constexpr int kTerminalBaud = 0;
  static constexpr int kLineBaud = 1;
  static constexpr int kPrinterBaud = 2;
  static constexpr int kTransferEnd = 3;
  static constexpr int kSystemTimer = 0; // the second chip's
  static constexpr int kPrescaler = 1;
  static constexpr int kDiskInterrupt = 3;
  // They count 615.4 kHz, which is 6.5 cycles. The terminal's and the printer's clocks are then halved: here every one
  // is halved before it, and what isn't on the machine is sent on twice.
  static constexpr int kPortClockCycles = 13;

  // the memory's port
  static constexpr std::uint8_t kMemory = 0x03;
  static constexpr std::uint8_t kRomMemory = 0x00;
  static constexpr std::uint8_t kRamClock = 0x02;
  static constexpr std::uint8_t kExternalMemory = 0x03;

  // the disks' port
  static constexpr std::uint8_t kControllerRuns = 0x10;
  static constexpr std::uint8_t kMotors = 0x20;
  static constexpr std::uint8_t kHardDisk = 0x80; // has the DMA channel and the interrupt

  static constexpr std::uint8_t kNoHardDisk = 0x92; // the bus's lines at rest, some of them the other way up

  // ---- time ----
  [[nodiscard]] static std::int64_t terminal_time(std::int64_t time) { return time * 96 / 125; }

  void catch_up(std::int64_t time) {
    port_timers_.run_to(time);
    system_timers_.run_to(time);
    run_terminal(time);
    run_dma(time);
    printer_.run_to(printer_clock_);
    if (const int character = printer_.take_sent(); character >= 0 && has_printer_) {
      print(static_cast<std::uint8_t>(character));
    }
  }
  static void port_timer_ended(void* context, int channel, std::int64_t /*cycle*/) {
    auto& machine = *static_cast<P2000c*>(context);
    if (channel == kTerminalBaud) {
      if (machine.serial_.tx_busy(kTerminalLine)) {
        machine.serial_.clock(kTerminalLine);
      }
    } else if (channel == kLineBaud) {
      for (int pulse = 0; pulse < 2 && machine.serial_.tx_busy(0); ++pulse) {
        machine.serial_.clock(0);
      }
    } else if (channel == kPrinterBaud) {
      ++machine.printer_clock_;
    }
  }
  static void system_timer_ended(void* context, int channel, std::int64_t cycle) {
    if (channel == kPrescaler) {
      auto& timers = static_cast<P2000c*>(context)->system_timers_;
      timers.pulse_trigger(kSystemTimer, cycle);
      timers.pulse_trigger(kSystemTimer, cycle);
    }
  }

  // ---- the terminal ----
  void run_terminal(std::int64_t time) {
    terminal_.run_to(terminal_time(time));
    serial_.set_cts(kTerminalLine, terminal_.request_to_send());
    if (const int character = terminal_.take_sent(); character >= 0) {
      serial_.receive(kTerminalLine, static_cast<std::uint8_t>(character));
    }
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    if (channel == kTerminalLine) {
      static_cast<P2000c*>(context)->terminal_.receive(character);
    }
  }
  static void speaker_changed(void* context, std::int64_t time, bool level) {
    auto& machine = *static_cast<P2000c*>(context);
    const auto at = time * 125 / 96 - machine.frame_base_;
    machine.bell_.set_level(machine.synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(at, 0)), level);
  }

  // ---- the DMA controller and the disks (devices/io/i8257/i8257.h) ----
  [[nodiscard]] bool hard_disk() const { return (disk_control_ & kHardDisk) != 0; }
  void request_dma() {
    dma_.set_dreq(kDiskChannel, !hard_disk() && fdc_.data_request());
    dma_.set_dreq(kTerminalChannel, serial_.ready(kTerminalLine));
  }
  void run_dma(std::int64_t time) {
    if (floppy_time_ < time) {
      if ((disk_control_ & kControllerRuns) != 0) {
        fdc_.clock(static_cast<int>(time - floppy_time_));
      }
      floppy_time_ = time;
    }
    request_dma();
    while (dma_time_ < time && dma_.active()) {
      dma_.set_hlda(dma_.hrq());
      dma_.clock();
      ++dma_time_;
    }
    dma_time_ = dma_.active() ? dma_time_ : time;
    bus_held_ = dma_.active() && dma_.hrq();
    system_timers_.set_trigger(kDiskInterrupt, hard_disk() || !fdc_.int_pending(), time);
  }
  std::uint8_t dma_memory_read(std::uint16_t address) override { return ram_[address]; }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) override { ram_[address] = value; }
  std::uint8_t dma_io_read(int channel, std::uint16_t /*address*/) override {
    if (channel != kDiskChannel) {
      return 0xFF;
    }
    const auto value = fdc_.dma_read();
    request_dma();
    return value;
  }
  void dma_io_write(int channel, std::uint16_t /*address*/, std::uint8_t value) override {
    if (channel == kDiskChannel) {
      fdc_.dma_write(value);
    } else if (channel == kTerminalChannel) {
      serial_.write(kTerminalLine, false, value);
    }
    request_dma();
  }
  void dma_verify(int channel, std::uint16_t address) override { static_cast<void>(dma_io_read(channel, address)); }
  void dma_hrq(bool /*asserted*/) override {}
  void dma_tc(bool asserted) override {
    if (asserted && dma_.current_channel() == kDiskChannel) {
      fdc_.terminal_count();
      request_dma();
    }
    port_timers_.set_trigger(kTransferEnd, asserted, now());
  }
  void dma_dack(int /*channel*/, bool /*selected*/) override {}

  void write_disk_control(std::uint8_t value) {
    const auto changed = static_cast<std::uint8_t>(disk_control_ ^ value);
    disk_control_ = value;
    if ((changed & kControllerRuns) != 0) {
      fdc_.reset();
    }
    for (auto& drive : drives_) {
      drive.motor_on = (value & kMotors) != 0;
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    terminal_.power_on();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      catch_up(now());
      terminal_.reset();
      reset_machine();
    }
  }
  void reset_machine() {
    const auto time = now();
    catch_up(time);
    memory_mode_ = 0;
    write_disk_control(0);
    fdc_.reset();
    port_timers_.reset();
    system_timers_.reset();
    serial_.reset();
    serial_.set_dcd(0, false);
    serial_.set_cts(0, false);
    printer_.reset();
    printer_.set_data_set_ready(has_printer_);
    dma_.reset();
    bus_held_ = false;
    half_clock_ = false;
    terminal_.set_clear_to_send(false);
    frame_end_ = time + kFrameCycles * 3 / 2;
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override { terminal_.sample(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, kDiskMachine, kDiskMachine);
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, kDiskMachine, "bin img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"Terminal PC", terminal_.program_counter(), 16});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &rom_domain_});
    terminal_.list_domains(out);
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return terminal_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"p2000c"}; }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x10000> ram_{};
  Terminal terminal_;
  devices::Z80Ctc port_timers_;
  devices::Z80Ctc system_timers_;
  devices::Z80Dart serial_; // an SIO, of which nothing here uses the synchronous modes
  devices::I8251 printer_;
  devices::I8257 dma_;
  devices::Upd765 fdc_;
  devices::OneBitBeeper bell_{"bell"};
  cpm::RetiWatch reti_;

  std::uint8_t memory_mode_ = 0;
  std::uint8_t disk_control_ = 0;
  std::int64_t frame_end_ = 0; // for a terminal that shows no picture
  std::int64_t floppy_time_ = 0;
  std::int64_t dma_time_ = 0;
  std::int64_t printer_clock_ = 0;
  bool bus_held_ = false;
  bool half_clock_ = false; // the clock that the slowed CPU goes without

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

class P2000cFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"p2000c",
                                "Philips P2000C",
                                "P2000C",
                                "Philips P2000C",
                                "Vitrine contributors",
                                "Philips's portable computer for CP/M, with a terminal of its own inside.",
                                "Philips",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz; another for the terminal, 3.07 MHz",
         "80 columns by 24, 512 by 252 dots or 256 by 252 in three shades (Motorola 6845)", "Bell",
         "64K; 32K in the terminal", "Two 5.25-inch disk drives, 640K (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"p2000c.rom",
         "P2000C start-up ROM (IPL 1.1)",
         true,
         {{"49c0535ff1521a6f4008be8663833dd762047bda", 4096, "P2000CMainROM.BIN", S::Ideal}}},
        {"p2000c.terminal",
         "P2000C terminal ROM",
         true,
         {{"18599642410408291d74d5de83d2a2e762a85039", 8192, "P2000CTermROM.BIN", S::Ideal}}},
        {"p2000c.font",
         "P2000C character ROM",
         true,
         {{"77890f5a80c3fcc8b4268bdc56dc0e47efaf1f97", 4096, "P2000CTermCharROM.BIN", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<P2000c>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(p2000c::keyboard_rows());
  }
};

} // namespace

const CoreFactory& p2000c_factory() {
  static const P2000cFactory factory;
  return factory;
}

} // namespace vitrine::cores
