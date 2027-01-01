// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
// Derived from: MAME @ db241df3f0 src/mame/heathzenith/z100.cpp (the memory, the ports and the wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Zenith Z-100 of 1982, also sold as a kit, the Heathkit H-100: an 8085 for CP/M and an 8088 for Z-DOS, its MS-DOS,
// on one S-100 bus, of which one runs at a time. The ports, for both:
//
//   B0  FD1797: floppy disk              F0  8259: the bus's interrupts, behind the other's input 3
//   B4  its control, B5 its status       F2  8259: interrupts
//   D8  6821 of the video board          F4  8041A: keyboard
//   DC  6845                             FB  the timers' interrupts
//   E0  6821: printer, vertical sync     FC  how the memory is laid out, and its parity
//   E4  8253: timers                     FD  the address bits a processor doesn't have
//   E8  2661: serial port; EC  another   FE  which processor runs; FF  switches
//
// See docs/z100.md.

#include "cores/z100/z100.h"

#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/serial_file_slot.h"
#include "cores/shared/slot_bay.h"
#include "cores/z100/keyboard.h"
#include "cores/z100/video.h"
#include "devices/cpu/i8080/i8085.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/scn2661/scn2661.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <array>
#include <bit>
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

constexpr int kClockHz = 5'000'000; // both processors'
// A frame as the ROM sets the 6845: 258 lines of 114 cells of 8 dots at 14.112 MHz, or 315 of 112.
constexpr int kFrameClocks60 = 83'367;
constexpr int kFrameClocks50 = 100'000;
constexpr std::size_t kKilobyte = 1024;

struct Firmware {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t bytes;
};
constexpr Firmware kMonitor = {"z100.monitor", "Zenith Z-100: monitor ROM", "69e492891cceb143a685315efe0752981a2d8143",
                               0x4000};
constexpr Firmware kKeyboardProgram = {"z100.keyboard", "Zenith Z-100: the keyboard's 8041A (444-109)",
                                       "0e89649364d25cf2d8669d2a293ee162e274cb64", 0x400};
constexpr Firmware kMemoryDecoder = {"z100.memory", "Zenith Z-100: memory decoder PROM (444-104)",
                                     "5d4bafeaa4593e419bf94dba9e44c8b2be58727b", 0x100};
constexpr Firmware kVideoMapping = {"z100.video", "Zenith Z-100: video RAM mapping PROM (444-127)",
                                    "217673d679d5b12ab9e8b5fd302585b58a44aca1", 0x100};
constexpr std::array<const Firmware*, 4> kFirmwareFiles = {&kMonitor, &kKeyboardProgram, &kMemoryDecoder,
                                                           &kVideoMapping};

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const Firmware& wanted) {
  auto data = params.firmware ? params.firmware(wanted.id) : std::nullopt;
  if (!data || data->size() != wanted.bytes) {
    throw std::runtime_error(std::string("The Z-100 needs its firmware (") + wanted.id +
                             "): see the firmware manager.");
  }
  return *std::move(data);
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (const std::size_t size : {std::size_t{128}, std::size_t{192}, std::size_t{512}, std::size_t{768}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 256 * kKilobyte;
}

bool european(const CoreCreateParams& params) { return params.sync_settings.get_string("refresh") == "50"; }

class Z100 final : public MachineBase,
                   public emu::Debuggable,
                   public emu::Disassembler,
                   public emu::Tracer,
                   public emu::ExecHooks,
                   private OnScreenKeyboard,
                   private Printer {
public:
  explicit Z100(const CoreCreateParams& params)
      : MachineBase("Zenith Z-100 Controller", kClockHz, european(params) ? kFrameClocks50 : kFrameClocks60),
        ram_(ram_bytes(params)), bad_parity_(kDecodedBytes / 8), rom_(load_firmware(params, kMonitor)),
        keyboard_program_(load_firmware(params, kKeyboardProgram)),
        memory_decoder_(load_firmware(params, kMemoryDecoder)), video_mapping_(load_firmware(params, kVideoMapping)),
        switches_(switches(params)), video_(params.sync_settings.get_string("video_memory") != "32", video_mapping_),
        keyboard_(controller_, keyboard_program_),
        slots_{drive_slot("drive_a", "Drive A"), drive_slot("drive_b", "Drive B")}, second_link_{this},
        second_(second_link_),
        second_debug_(second_, [this](std::uint16_t address) { return look_at_bus(second_address(address)); }),
        unit_(*this) {
    add_power_buttons();
    for (std::size_t index = 0; index < slots_.size(); ++index) {
      floppy_.drives[index] = &slots_[index].drive();
      reports_.attach(slots_[index]);
      media_.attach(slots_[index]);
    }
    media_.attach(serial_slot_);
    absent_.configure_timing(kClockHz);
    floppy_.drives[2] = &absent_;
    floppy_.drives[3] = &absent_;
    floppy_.ready_tied = true; // only 8" drives have the line
    floppy_.paced_reads = true;
    floppy_.unread_address_ends = true;
    floppy_.configure_timing(kClockHz);
    for (devices::Pia6821* pia : {&video_port_, &main_port_}) {
      pia->irq_delay = kClockHz / 1'000'000;
      pia->read_strobe_delay = 3;
      pia->read_restore_delay = 8;
      pia->write_strobe_delay = 5;
      pia->write_restore_delay = 13;
    }

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.planes());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer_debugger(*this);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    printed_.reserve(kPrintedRoom);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    if (keyboard_.sample(input)) {
      reset_line();
    }
    run_processors(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    polled_ = keyboard_.take_scanned();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 480;
    return {video_.picture().data(), z100::Video::kWidth, z100::Video::kHeight, z100::Video::kWidth, kVirtualWidth,
            kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    set_monitor(settings.get_string("monitor"));
  }

  // ---- the debugger follows whichever processor has the bus ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    return i8088_runs_ ? unit_.registers() : second_debug_.registers();
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    return i8088_runs_ ? unit_.set_register(name, value) : second_debug_.set_register(name, value);
  }

  [[nodiscard]] std::uint64_t total_cycles() const override {
    return i8088_runs_ ? unit_.total_cycles() : second_debug_.total_cycles();
  }

  [[nodiscard]] std::string cpu_name() const override { return i8088_runs_ ? "8088" : "8085"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    return i8088_runs_ ? unit_.disassemble(address) : second_debug_.disassemble(address);
  }

  [[nodiscard]] std::string trace_header() const override {
    return i8088_runs_ ? unit_.trace_header() : second_debug_.trace_header();
  }

  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    unit_.set_trace_sink(sink);
    second_debug_.set_trace_sink(std::move(sink));
  }

  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    unit_.set_exec_hook(hook);
    second_debug_.set_exec_hook(std::move(hook));
  }

  bool set_step_hook(std::function<void(const Step&)> hook) override {
    const bool unit = unit_.set_step_hook(hook);
    const bool second = second_debug_.set_step_hook(std::move(hook));
    return unit && second;
  }

  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    const bool unit = unit_.set_port_write_hook(hook);
    const bool second = second_debug_.set_port_write_hook(std::move(hook));
    return unit && second;
  }

  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    const bool unit = unit_.set_ram_access_hook(hook);
    const bool second = second_debug_.set_ram_access_hook(std::move(hook));
    return unit && second;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("z100", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("bad_parity", std::span(bad_parity_));
      archive.sync("memory_control", memory_control_);
      archive.sync("high_address", high_address_);
      archive.sync("parity_error", parity_error_);
      archive.sync("i8088_runs", i8088_runs_);
      archive.sync("interrupts_wake_i8088", interrupts_wake_i8088_);
      archive.sync("swap_interrupt", swap_interrupt_);
      archive.sync("timer_status", timer_status_);
      archive.sync("timer_clocks", timer_clocks_);
      archive.sync("serial_clocks", serial_clocks_);
      archive.sync("floppy_control", floppy_control_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("side", side_);
      archive.sync("motors_until", motors_until_);
      archive.sync("waits_for_disk", waits_for_disk_);
      archive.sync("wait_until", wait_until_);
      archive.sync("vertical_sync", vertical_sync_);
      archive.sync("vertical_interrupt", vertical_interrupt_);
      archive.sync("fill_line", fill_line_);
      archive.sync("strobe", strobe_);
      archive.sync("printer_done_at", printer_done_at_);
      archive.sync("sound_level", sound_level_);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      interrupts_.sync_state(archive);
      bus_interrupts_.sync_state(archive);
      timers_.sync_state(archive);
      video_port_.sync_state(archive);
      main_port_.sync_state(archive);
      for (devices::Scn2661& serial : serial_) {
        serial.sync_state(archive);
      }
      for (PcDriveSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      absent_.sync_state(archive);
      floppy_.sync_state(archive);
      second_.sync_state(archive);
      unit_.sync_state(archive);
      if (archive.section_version() >= 2) {
        serial_slot_.file().sync_state(archive);
      } else {
        serial_slot_.file().rewind();
      }
    });
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool) { return read_bus(bus_address(address)); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool) {
    write_bus(bus_address(address), static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return look_at_bus(bus_address(address)); }
  void poke(std::uint32_t address, std::uint8_t value) { write_bus(bus_address(address), value); }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  int io_wait(std::uint16_t port) {
    // The control port's wait bit stretches a use of the 1797's data register until it has or wants a byte.
    constexpr std::int64_t kLongest = std::int64_t{kClockHz} * 3 / 2; // the chip has given up on any command by then
    waits_for_disk_ = (port & 0xFF) == kFloppyData && (floppy_control_ & kFloppyWaits) != 0;
    wait_until_ = unit_.now() + kLongest;
    return 0;
  }
  bool bus_ready() {
    if (waits_for_disk_ && !floppy_.data_request() && !floppy_.int_request() && unit_.now() < wait_until_) {
      return false;
    }
    waits_for_disk_ = false;
    return true;
  }
  std::uint16_t read_io(std::uint16_t port, bool) {
    const std::uint8_t value = read_port(port & 0xFF);
    update_lines();
    return value;
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool) {
    write_port(port & 0xFF, static_cast<std::uint8_t>(value & 0xFF));
    update_lines();
  }
  std::uint8_t acknowledge_interrupt() {
    constexpr int kBusInput = 3;
    std::uint8_t value = interrupts_.inta();
    if (interrupts_.cascade() == kBusInput) {
      value = bus_interrupts_.inta();
    }
    update_lines();
    return value;
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    follow_vertical_sync();
    video_port_.run_events(now);
    main_port_.run_events(now);
    run_timers(now);
    run_serial(now);
    run_drives(now);
    keyboard_.run_to(now);
    if (printer_done_at_ != 0 && now >= printer_done_at_) {
      finish_printing();
    }
    run_sound(now);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 6.4 us
    return clock_ + kSlice;
  }

private:
  static constexpr std::size_t kBank = 0x10000;
  static constexpr std::size_t kDecodedBytes = 4 * kBank; // what the decoder PROM arranges
  static constexpr std::uint32_t kVideoStart = 0xC0000;
  static constexpr std::uint32_t kVideoEnd = 0xF0000;

  static constexpr int kFloppyData = 0xB3;
  static constexpr int kFloppyWaits = 0x40; // of its control port
  static constexpr int kVerticalSyncLine = 0x10; // of the main 6821's port A
  static constexpr std::size_t kPrintedRoom = 32768;

  // The 8085's pins.
  struct SecondLink {
    Z100* machine;
    std::uint8_t fetch(std::uint16_t address) { return read(address); }
    std::uint8_t read(std::uint16_t address) {
      machine->second_ram_access(address, false);
      return machine->read_bus(machine->second_address(address));
    }
    void write(std::uint16_t address, std::uint8_t value) {
      machine->write_bus(machine->second_address(address), value);
      machine->second_ram_access(address, true);
    }
    std::uint8_t input(std::uint8_t port) {
      machine->wait_for_port(port);
      return static_cast<std::uint8_t>(machine->read_io(port, false));
    }
    void output(std::uint8_t port, std::uint8_t value) {
      machine->wait_for_port(port);
      machine->write_io(port, value, false);
      machine->second_port_write(port, value);
    }
    void instruction_start(std::uint16_t pc, bool interrupt) { machine->second_instruction(pc, interrupt); }
    [[nodiscard]] static bool serial_in() { return false; }
    static void serial_out(bool) {}
  };

  [[nodiscard]] static PcDriveSlot drive_slot(const char* id, const char* name) {
    return {{id, name, PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy525Pc360, "5.25inch", kClockHz};
  }

  // What to start from is left at the 5.25" drives.
  [[nodiscard]] static std::uint8_t switches(const CoreCreateParams& params) {
    constexpr int kStartsAlone = 0x08;
    constexpr int kFiftyHertz = 0x80;
    return static_cast<std::uint8_t>((params.sync_settings.get_string("start") != "monitor" ? kStartsAlone : 0) |
                                     (european(params) ? kFiftyHertz : 0));
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(bad_parity_, std::uint8_t{0});
    video_.power_on();
    reset_line();
  }

  void reset_line() override {
    memory_control_ = 0;
    high_address_ = 0;
    parity_error_ = false;
    i8088_runs_ = false;
    interrupts_wake_i8088_ = false;
    swap_interrupt_ = false;
    timer_status_ = 0;
    floppy_control_ = 0;
    side_ = 0;
    motors_until_ = 0;
    waits_for_disk_ = false;
    vertical_interrupt_ = false;
    fill_line_ = true;
    strobe_ = true;
    printer_done_at_ = 0;
    video_.reset();
    keyboard_.reset();
    interrupts_.reset();
    bus_interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    video_port_.reset();
    main_port_.reset();
    main_port_.a.in_sink = static_cast<std::uint8_t>(vertical_sync_ ? 0xFF : 0xFF & ~kVerticalSyncLine);
    set_vertical_interrupt(false);
    set_printer_busy(false);
    for (devices::Scn2661& serial : serial_) {
      serial.reset();
    }
    serial_slot_.file().rewind();
    floppy_.reset();
    write_floppy_control(0);
    second_.reset_line();
    update_lines();
    unit_.reset();
  }

  // ---- the processors ----
  void run_processors(std::int64_t until) {
    unit_.settle();
    while (unit_.now() < until) {
      if (i8088_runs_) {
        unit_.cpu().step();
      } else {
        step_second();
      }
    }
  }

  void step_second() {
    std::uint32_t states = 0;
    if (interrupts_.interrupt() && !interrupts_wake_i8088_ && second_.accepts_interrupt()) {
      static_cast<void>(acknowledge_interrupt()); // the CALL itself
      const std::uint8_t low = acknowledge_interrupt();
      const std::uint8_t high = acknowledge_interrupt();
      states = second_.call_interrupt(static_cast<std::uint16_t>(high << 8 | low));
    } else {
      states = second_.step();
    }
    for (; states > 0; --states) {
      unit_.tick();
    }
  }

  void second_instruction(std::uint16_t pc, bool interrupt) { second_debug_.instruction(pc, interrupt); }
  void second_port_write(std::uint8_t port, std::uint8_t value) { second_debug_.port_write(port, value); }
  void second_ram_access(std::uint16_t address, bool write) {
    if (second_is_ram(address)) {
      second_debug_.ram_access(address, write);
    }
  }

  void wait_for_port(std::uint8_t port) {
    static_cast<void>(io_wait(port));
    while (!bus_ready()) {
      unit_.tick();
    }
    run_to(unit_.now());
  }

  // ---- memory ----
  // The bus has 24 address lines.
  [[nodiscard]] std::uint32_t bus_address(std::uint32_t address) const {
    return static_cast<std::uint32_t>(high_address_ & 0xF0) << 16 | address;
  }
  [[nodiscard]] std::uint32_t second_address(std::uint16_t address) const {
    return static_cast<std::uint32_t>(high_address_) << 16 | address;
  }

  [[nodiscard]] bool second_is_ram(std::uint16_t address) const {
    const std::uint32_t at = second_address(address);
    if (shows_rom(at) || (at >= kVideoStart && at < kVideoEnd)) {
      return false;
    }
    const std::size_t decoded_at = at < kDecodedBytes ? decoded(at) : at;
    return decoded_at < ram_.size();
  }

  [[nodiscard]] bool shows_rom(std::uint32_t address) const {
    constexpr std::uint32_t kHalfBank = 0x8000;
    switch (memory_control_ >> 2 & 3) {
    case 0: return true;
    case 1: return (address & kHalfBank) != 0;
    case 2: return (address & 0xFF8000) == 0x0F8000;
    default: return false;
    }
  }

  // The PROM has a select, low when active, for each of the main board's three banks. An expansion card has the fourth.
  [[nodiscard]] std::size_t decoded(std::uint32_t address) const {
    const auto entry = static_cast<std::size_t>((memory_control_ & 3) << 6) | (address >> 12 & 0x3F);
    const auto selects = static_cast<std::uint8_t>(memory_decoder_[entry] & 7);
    return static_cast<std::size_t>(std::countr_one(selects)) * kBank | (address & 0xFFFF);
  }

  [[nodiscard]] std::uint8_t look_at_bus(std::uint32_t address) const {
    if (shows_rom(address)) {
      return rom_[address % rom_.size()];
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      return video_.read(address - kVideoStart);
    }
    const std::size_t at = address < kDecodedBytes ? decoded(address) : address;
    return at < ram_.size() ? ram_[at] : std::uint8_t{0xFF};
  }

  std::uint8_t read_bus(std::uint32_t address) {
    constexpr int kParityChecked = 0x20;
    if ((memory_control_ & kParityChecked) != 0 && address < kDecodedBytes && !shows_rom(address)) {
      const std::size_t at = decoded(address);
      if ((bad_parity_[at / 8] >> (at % 8) & 1) != 0) {
        parity_error_ = true;
        update_lines();
      }
    }
    return look_at_bus(address);
  }

  void write_bus(std::uint32_t address, std::uint8_t value) {
    if (address >= kVideoStart && address < kVideoEnd) {
      video_.write(address - kVideoStart, value);
      return;
    }
    if (address >= kDecodedBytes) {
      if (address < ram_.size()) {
        ram_[address] = value;
      }
      return;
    }
    constexpr int kParityWritten = 0x10; // else each parity bit is 0, for a test of the checking
    const std::size_t at = decoded(address);
    const bool bad = (memory_control_ & kParityWritten) == 0 && (std::popcount(value) & 1) != 0;
    const int bit = 1 << (at % 8);
    bad_parity_[at / 8] = static_cast<std::uint8_t>(bad ? bad_parity_[at / 8] | bit : bad_parity_[at / 8] & ~bit);
    if (at < ram_.size()) {
      ram_[at] = value;
    }
  }

  void write_memory_control(std::uint8_t value) {
    constexpr int kKept = 0x3F;
    constexpr int kParityChecked = 0x20;
    memory_control_ = value & kKept;
    if ((value & kParityChecked) == 0) {
      parity_error_ = false;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    switch (port) {
    case 0xB0: return floppy_.read_status();
    case 0xB1: return floppy_.read_track();
    case 0xB2: return floppy_.read_sector();
    case kFloppyData: return floppy_.read_data();
    case 0xB5: return floppy_status();
    case 0xF0:
    case 0xF1: return bus_interrupts_.read(port & 1);
    case 0xF2:
    case 0xF3: return interrupts_.read(port & 1);
    case 0xF4:
    case 0xF5: return keyboard_.read((port & 1) != 0);
    case 0xFB: return timer_status_;
    case 0xFF: return switches_;
    default: break;
    }
    switch (port & 0xFC) {
    case 0xD8: return video_port_.read(port & 3, clock_);
    case 0xE0: return main_port_.read(port & 3, clock_);
    case 0xE4: return timers_.read(port & 3);
    case 0xE8: return serial_[0].read(port & 3);
    case 0xEC: return serial_[1].read(port & 3);
    default: return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    switch (port) {
    case 0xB0: write_floppy_command(value); return;
    case 0xB1: floppy_.write_track(value); return;
    case 0xB2: floppy_.write_sector(value); return;
    case kFloppyData: floppy_.write_data(value); return;
    case 0xB4: write_floppy_control(value); return;
    case 0xDC: video_.write_index(value); return;
    case 0xDD: video_.write_data(value); return;
    case 0xF0:
    case 0xF1: bus_interrupts_.write(port & 1, value); return;
    case 0xF2:
    case 0xF3: interrupts_.write(port & 1, value); return;
    case 0xF4:
    case 0xF5: keyboard_.write((port & 1) != 0, value); return;
    case 0xFB: timer_status_ &= value; return;
    case 0xFC: write_memory_control(value); return;
    case 0xFD: high_address_ = value; return;
    case 0xFE:
      i8088_runs_ = (value & 0x80) != 0;
      swap_interrupt_ = (value & 0x02) != 0;
      interrupts_wake_i8088_ = (value & 0x01) != 0;
      return;
    default: break;
    }
    switch (port & 0xFC) {
    case 0xD8:
      video_port_.write(port & 3, value, clock_);
      follow_video_port();
      break;
    case 0xE0:
      main_port_.write(port & 3, value, clock_);
      follow_main_port();
      break;
    case 0xE4: timers_.write(port & 3, value); break;
    case 0xE8: serial_[0].write(port & 3, value); break;
    case 0xEC: serial_[1].write(port & 3, value); break;
    default: break;
    }
  }

  void update_lines() {
    interrupts_.set_request(0, parity_error_);
    interrupts_.set_request(1, swap_interrupt_);
    interrupts_.set_request(2, timer_status_ != 0);
    interrupts_.set_request(3, bus_interrupts_.interrupt());
    interrupts_.set_request(4, serial_[0].transmitter_ready() || serial_[0].receiver_ready());
    interrupts_.set_request(5, serial_[1].transmitter_ready() || serial_[1].receiver_ready());
    interrupts_.set_request(6, keyboard_.interrupt() || main_port_.irqa());
    interrupts_.set_request(7, main_port_.irqb());
    const bool interrupt = interrupts_.interrupt();
    if (interrupt && interrupts_wake_i8088_) {
      i8088_runs_ = true;
    }
    unit_.cpu().set_intr(interrupt && i8088_runs_);
  }

  // ---- the video board's 6821 ----
  void follow_video_port() {
    video_.set_control(video_port_.value_a());
    video_.set_first_line(video_port_.value_b());
    const bool line = video_port_.ca2();
    if (line != fill_line_) {
      fill_line_ = line;
      video_.fill(video_port_.cb2() ? 0x00 : 0xFF);
    }
  }

  // ---- the main 6821: the vertical sync, and the printer ----
  void follow_vertical_sync() {
    const bool sync = video_.vertical_sync();
    if (sync == vertical_sync_) {
      return;
    }
    vertical_sync_ = sync;
    main_port_.a.in_sink = static_cast<std::uint8_t>(sync ? 0xFF : 0xFF & ~kVerticalSyncLine);
    if (sync && vertical_interrupt_allowed()) {
      set_vertical_interrupt(true);
    }
  }
  [[nodiscard]] bool vertical_interrupt_allowed() const { return (main_port_.value_a() & 0x20) != 0; }
  void set_vertical_interrupt(bool active) {
    vertical_interrupt_ = active;
    main_port_.a.cx2_in_sink = active;
    main_port_.update_ca2(clock_);
  }

  void follow_main_port() {
    if (!vertical_interrupt_allowed() && vertical_interrupt_) {
      set_vertical_interrupt(false);
    }
    constexpr int kStrobe = 0x04;
    constexpr int kPrinterClocks = kClockHz / 10'000; // 0.1 ms
    const int port_a = main_port_.value_a();
    const bool strobe = (port_a & kStrobe) != 0;
    if (strobe_ && !strobe) {
      if (printed_.size() < kPrintedRoom) {
        printed_.push_back(static_cast<std::uint8_t>((main_port_.value_b() & 0xFC) | (port_a & 3)));
      }
      printer_done_at_ = clock_ + kPrinterClocks;
      set_printer_busy(true);
    }
    strobe_ = strobe;
  }
  void set_printer_busy(bool busy) {
    main_port_.b.in_source = busy ? 1 : 0;
    main_port_.b.in_sink = static_cast<std::uint8_t>(0xFC | (busy ? 1 : 0)); // bit 1: it has paper
    main_port_.b.cx2_in_source = busy;
    main_port_.b.cx2_in_sink = busy;
    main_port_.update_cb2(clock_);
  }
  void finish_printing() {
    printer_done_at_ = 0;
    set_printer_busy(false);
    main_port_.set_cx1(main_port_.b, true, clock_);
    main_port_.set_cx1(main_port_.b, false, clock_);
  }

  // ---- floppy disks ----
  void write_floppy_command(std::uint8_t value) {
    if (value >= 0x80 && (value & 0xF0) != 0xD0) {
      side_ = value >> 1 & 1; // the 1797 gives the side from its command
      select_drive();
    }
    floppy_.write_command(value);
  }

  [[nodiscard]] bool drive_selected() const { return (floppy_control_ >> 2 & 3) == 2; } // enabled, and 5.25"

  void write_floppy_control(std::uint8_t value) {
    constexpr int kFastOrEightInch = 0x24;
    constexpr std::int64_t kMotorSeconds = 18;
    const bool was_selected = drive_selected();
    floppy_control_ = value;
    if (was_selected && !drive_selected()) {
      motors_until_ = clock_ + kMotorSeconds * kClockHz;
    }
    floppy_.set_rates((value & kFastOrEightInch) != 0, false);
    select_drive();
  }

  void select_drive() {
    constexpr int kSingleDensity = 0x80;
    constexpr int kNoDrive = 3;
    const int drive = drive_selected() ? floppy_control_ & 3 : kNoDrive;
    floppy_.set_system(drive, side_, (floppy_control_ & kSingleDensity) == 0);
    run_motors();
  }

  void run_motors() {
    const bool on = drive_selected() || clock_ < motors_until_;
    for (PcDriveSlot& slot : slots_) {
      slot.drive().motor_on = on;
    }
    absent_.motor_on = false;
  }

  [[nodiscard]] std::uint8_t floppy_status() const {
    return static_cast<std::uint8_t>((floppy_.data_request() ? 0x80 : 0) | (clock_ < motors_until_ ? 0x02 : 0) |
                                     (floppy_.int_request() ? 0x01 : 0));
  }

  void run_drives(std::int64_t now) {
    for (PcDriveSlot& slot : slots_) {
      slot.run_to(now);
    }
    run_motors();
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
  }

  // ---- clocks ----
  // The first and the last count 250 kHz; the first's output is the second's clock.
  void run_timers(std::int64_t now) {
    constexpr int kClocks = kClockHz / 250'000;
    constexpr int kFirstDone = 0x01;
    constexpr int kLastDone = 0x02;
    for (const std::int64_t end = now / kClocks; timer_clocks_ < end; ++timer_clocks_) {
      const bool first = timers_.output(0);
      const bool last = timers_.output(2);
      if (timers_.clock(0) != 0) {
        static_cast<void>(timers_.clock(1));
      }
      static_cast<void>(timers_.clock(2));
      const int done = (!first && timers_.output(0) ? kFirstDone : 0) | (!last && timers_.output(2) ? kLastDone : 0);
      timer_status_ = static_cast<std::uint8_t>(timer_status_ | done);
    }
  }

  // The first, at E8, is J1, for a printer, where CP/M-85 lists; the second is J2, for a modem, where another
  // computer may be (CP/M-85's UR1: and UC1:).
  void run_serial(std::int64_t now) {
    const std::int64_t before = serial_clocks_;
    serial_clocks_ = now * 3072 / 3125; // 4.9152 MHz
    for (std::size_t index = 0; index < serial_.size(); ++index) {
      devices::Scn2661& serial = serial_[index];
      serial.clock(static_cast<int>(serial_clocks_ - before));
      const std::optional<std::uint8_t> byte = serial.take_sent();
      if (byte.has_value()) {
        if (index == 0 && printed_.size() < kPrintedRoom) {
          printed_.push_back(*byte);
        } else if (index == 1) {
          serial_slot_.file().heard(*byte);
        }
      }
      if (index == 1) {
        const std::int64_t byte_time =
            static_cast<std::int64_t>(serial.character_clocks()) * kClockHz / devices::Scn2661::kClockHz;
        if (const auto received =
                serial_slot_.file().next(now, byte_time, kClockHz, serial.receiver_on(), !serial.receiver_ready())) {
          serial.receive(*received);
        }
      }
    }
  }

  // A 555, which the keyboard's 8041A lets sound.
  void run_sound(std::int64_t now) {
    constexpr int kHalfPeriod = 2444; // 1023 Hz
    constexpr int kLoudness = 6000;
    const bool high = keyboard_.beeping() && (now / kHalfPeriod & 1) != 0;
    const int level = high ? kLoudness * volume_ / 100 : 0;
    if (level != sound_level_) {
      synth_.add_delta(sound_time(), level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  // ---- the display ----
  // On a monitor of one colour the three planes are eight shades of it.
  void set_monitor(const std::string& monitor) {
    std::array<std::uint32_t, 8> colours{};
    std::array<int, 3> phosphor{255, 255, 255};
    if (monitor == "green") {
      phosphor = {86, 255, 118};
    } else if (monitor == "amber") {
      phosphor = {255, 184, 64};
    }
    for (std::size_t dot = 0; dot < colours.size(); ++dot) {
      std::uint32_t colour = 0xFF;
      for (std::size_t part = 0; part < phosphor.size(); ++part) {
        constexpr std::array<int, 3> kPartBit = {1, 2, 0}; // red, green, blue
        const auto number = static_cast<int>(dot);
        const int level = monitor == "colour" ? (number >> kPartBit[part] & 1) * 255 : phosphor[part] * number / 7;
        colour = colour << 8 | static_cast<std::uint32_t>(level);
      }
      colours[dot] = colour;
    }
    video_.set_colours(colours);
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"z100"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> bad_parity_; // a bit for each byte
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> keyboard_program_;
  std::vector<std::uint8_t> memory_decoder_;
  std::vector<std::uint8_t> video_mapping_;
  std::uint8_t switches_;

  z100::Video video_;
  z100::Keyboard keyboard_;
  devices::I8259 interrupts_;
  devices::I8259 bus_interrupts_{false};
  devices::I8253 timers_;
  devices::Pia6821 video_port_;
  devices::Pia6821 main_port_;
  std::array<devices::Scn2661, 2> serial_;

  SlotBay media_;
  SerialFileSlot serial_slot_;
  std::array<PcDriveSlot, 2> slots_;
  devices::FloppyDrive absent_{devices::FloppyDriveProfile::kFloppy525Pc360};
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  std::uint8_t floppy_control_ = 0;
  int side_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t motors_until_ = 0;
  bool waits_for_disk_ = false;
  std::int64_t wait_until_ = 0;

  std::uint8_t memory_control_ = 0;
  std::uint8_t high_address_ = 0;
  bool parity_error_ = false;
  bool i8088_runs_ = false;
  bool interrupts_wake_i8088_ = false;
  bool swap_interrupt_ = false;
  std::uint8_t timer_status_ = 0;
  std::int64_t timer_clocks_ = 0;
  std::int64_t serial_clocks_ = 0;

  bool vertical_sync_ = false;
  bool vertical_interrupt_ = false;
  bool fill_line_ = true;
  bool strobe_ = true;
  std::int64_t printer_done_at_ = 0; // 0: it isn't busy
  std::vector<std::uint8_t> printed_;

  int sound_level_ = 0;
  int volume_ = 100;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  SecondLink second_link_;
  devices::I8085<SecondLink> second_;
  I8080Debug<devices::I8085<SecondLink>> second_debug_;
  I8086Unit<Z100, false> unit_;
};

class Z100Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "z100",
        "",
        "Zenith Z-100 (Heathkit H-100)",
        "Zenith Z-100",
        "Angelo Salese, AJR, Vitrine contributors",
        "Zenith's machine of two processors, which Heathkit also sold as a kit: an 8085 for CP/M and an 8088 for "
        "Z-DOS, on an S-100 bus, with 640 by 225 dots in eight colours. It runs MS-DOS without being an IBM PC.",
        "Zenith",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"z100", "Intel 8088 and 8085A, 5 MHz", "MC68A45, 640x225 in 8 colours", "Beeper (555)",
         "128K to 768K, 96K or 192K video", "5.25\" floppy disk (320K, 360K)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Z-100, as a kit the Heathkit H-100.", "z100",
                      {{"z100", "Zenith Z-100"}});
      schema.add_enum("memory", "RAM", "Up to 192K is on the main board; the rest is on S-100 cards.", "256",
                      {{"128", "128K"}, {"192", "192K"}, {"256", "256K"}, {"512", "512K"}, {"768", "768K"}});
      schema.add_enum("video_memory", "Video RAM", "Of each of the three planes. A screen needs 32K.", "64",
                      {{"32", "32K"}, {"64", "64K"}});
      schema.add_enum("start", "At power on", "What the switches on the main board say.", "disk",
                      {{"disk", "Start the disk in drive A"}, {"monitor", "Wait in the monitor"}});
      schema.add_enum("refresh", "Picture rate", "A switch on the main board.", "60",
                      {{"60", "60 Hz"}, {"50", "50 Hz"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The beeper.", 75, 0, 100);
      schema.add_enum("monitor", "Monitor", "A colour one, or one that shows the colours as shades.", "colour",
                      {{"colour", "Colour"}, {"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Firmware* file : kFirmwareFiles) {
        list.push_back({file->id, file->description, true, {{file->sha1, file->bytes, file->description}}});
      }
      // The older dump is wrong at three bytes, which only place memory that is off the picture.
      list.back().known_dumps.push_back({"2b62b939d704d90edf59923a8a1a51ef1902f4d7", kVideoMapping.bytes,
                                         "Zenith Z-100: video RAM mapping PROM (444-127), an older dump",
                                         KnownDump::Status::Acceptable});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return z100::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Z100>(params);
  }
};

} // namespace

const emu::CoreFactory& z100_factory() {
  static const Z100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
