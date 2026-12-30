// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The IQ 151, the school computer that ZPA Nový Bor made in Czechoslovakia from 1984: an 8080 with a monitor, a
// keyboard, a tape interface and five slots, into which everything else goes: the picture (VIDEO 32 or VIDEO 64, and
// GRAFIK over it), a language (BASIC 6, BASIC G or AMOS) and the disk controller (DISC 2).
//
//   &0000  RAM, 32K or 64K          &C800  BASIC, 8K (BASIC G has 4K at &B000 too)
//   &8000  AMOS, one of three 16K   &E000  DISC 2's ROM, while it is switched on
//   &E800  VIDEO 64's 2K            &EC00  VIDEO 32's 1K
//   &F000  the monitor
//
// The wiring follows ZPA's schematics (3-151-00088-4) and its papers on the modules; what they leave open is documented
// by MAME's IQ 151 driver (src/mame/zpa/iq151.cpp and src/devices/bus/iq151/, BSD-3-Clause, Sandro Ronco) and by the
// jIQ151 emulator (GPL-3.0). See docs/iq151.md.

#include "cores/iq151/iq151.h"

#include "cores/iq151/keyboard.h"
#include "cores/iq151/timing.h"
#include "cores/iq151/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using iq151::kActiveClocks;
using iq151::kActiveLines;
using iq151::kClockHz;
using iq151::kCpuDivider;
using iq151::kFrameClocks;
using iq151::kLineClocks;
using iq151::kLines;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kSmallRam = 0x8000;
constexpr std::uint16_t kStartEnd = 0x0800; // the ROM's second half is here too after a reset
constexpr std::uint16_t kStartRom = 0x0800; // that half, in the ROM
constexpr std::uint16_t kAmosBase = 0x8000;
constexpr std::uint16_t kAmosEnd = 0xC000;
constexpr std::uint16_t kBasicGraphics = 0xB000; // BASIC G's first 4K
constexpr std::uint16_t kBasicBase = 0xC800;
constexpr std::uint16_t kDiskRom = 0xE000;
constexpr std::uint16_t kBasicEnd = 0xE800;
constexpr std::uint16_t kWideText = 0xE800;
constexpr std::uint16_t kNarrowText = 0xEC00;
constexpr std::uint16_t kMonitorBase = 0xF000;

// The PPI's port C.
constexpr std::uint8_t kTapeData = 0x01;
constexpr std::uint8_t kTapeMotors = 0x06; // either on also puts the tape on the inputs in place of the keyboard
constexpr std::uint8_t kSpeaker = 0x08;
constexpr std::uint8_t kTapeClock = 0x20;
constexpr std::uint8_t kTapeInput = 0x80;
constexpr std::uint8_t kSecondTapeInput = 0x40;

// The interrupt controller's inputs.
constexpr int kBreakInterrupt = 5;
constexpr int kFrameInterrupt = 6;
constexpr int kLineInterrupt = 7;

// The tape's 1 kHz clock is the line frequency through a counter.
constexpr int kTapeClockHalf = 8; // lines
// The dynamic RAM is refreshed by stopping the CPU: every ten lines HOLD lasts for 128 rows of two states each.
constexpr int kRefreshLines = 10;
constexpr int kRefreshStates = 256;

constexpr int kHeldStates = 16; // one step while Reset is down
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr const char* kDefaultModel = "iq151";
constexpr const char* kDiskModel = "iq151-disk";

struct RomFile {
  const char* id; // its firmware's, and a setting's value where there is a choice
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<RomFile, 6> kMonitors = {{
    {"standard", "Standard", 0x1000, "4d75c73f155ed4dc2ac51a9c22232f869cca95e2"},
    {"disassembler", "With a disassembler", 0x1000, "703e3271a124c3ef9330ae399308afd903316ab9"},
    {"cpm", "CP/M, 25 September 1987", 0x1000, "4df396edc375dd2dd3c82c4d2affb4f5451066f1"},
    {"cpm-1988", "CP/M, 3 January 1988 (Komenium)", 0x1000, "ae4f3b1ba2511a1f91c4e8afdfc0e5aeb0fb3a42"},
    {"cpm-1988b", "CP/M, 22 October 1988", 0x1000, "aeede77f42999df112f06b63841304c40a1ca278"},
    {"cpm-variel", "CP/M, Variel", 0x1000, "1c4d260b50969bdad7ea9f660129e895900e32b3"},
}};
constexpr RomFile kNarrowFont = {"video32", "VIDEO 32 characters", 0x400, "18800543daf4daed3f048193c6ae923b4b0e87db"};
constexpr RomFile kWideFont = {"video64", "VIDEO 64 characters", 0x800, "4b2c1d41838d569228f61568c1a16a8d68b3dadf"};
constexpr RomFile kBasic6 = {"basic6", "BASIC 6", 0x2000, "2fa3b142938ed5e8ec7c62a0a14a55cbde231a2e"};
constexpr RomFile kBasicG = {"basicg", "BASIC G", 0x2000, "062a6812b167a8a94ee391a3e73a024b3fab3506"};
constexpr RomFile kBasicGDots = {"basicg-graphics", "BASIC G, the graphics", 0x1000,
                                 "0b04458518b3bc23d6af52a373f9f88aa5eb28a6"};
// In the order of the numbers that choose them.
constexpr std::array<RomFile, 3> kAmos = {{
    {"amos-pascal", "AMOS, the system and Pascal", 0x4000, "1da85d3382e3313a79b3e1384d60db48ea350d52"},
    {"amos-pascal1", "AMOS, Pascal's compiler", 0x4000, "333340f3e5c20eecd9eb5dcea03b02372e61eeec"},
    {"amos-assembler", "AMOS, the assembler", 0x4000, "c531d3d857eea7384ef69c24ce91f576feafa8b0"},
}};
constexpr int kAmosRam = 3; // the number that switches them all off
constexpr int kAmosStart = 2;
constexpr RomFile kDisk = {"disc2", "DISC 2", 0x800, "3e2ca80934177e7a32d0905f5a0ad14072f9dabf"};

std::string firmware_id(const RomFile& rom) { return "iq151." + std::string(rom.id); }

// The disk unit's: one side of 77 tracks in single density. The gaps make a turn of 5208 bytes of 32 us; IBM's gap 3 is
// 27 bytes, with the rest in one gap before the index hole.
constexpr devices::DiskGeometry kDiskGeometry = {77, 1, 26, 128, 1, 38, 34, true};
// The 5.25-inch drives of 500 kbit/s were made to stand in for the 8-inch ones: 360 turns a minute, 3 ms a step. The
// drives are the controller's 1 and 2: every CP/M monitor adds one to the drive's number (&FD8D in the one of
// 25-9-1987).
constexpr DiskMechanism kDiskMechanism = {devices::FloppyDriveProfile::kFloppy2Hd, "5.25inch", false, 1};

class Iq151;

struct Link {
  Iq151* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
  std::uint8_t interrupt_acknowledge();
};
using Cpu = devices::I8080<Link>;

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomFile& rom) {
  const std::string id = firmware_id(rom);
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error("The IQ 151 needs its firmware (" + id + ", " + rom.label +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

const RomFile& monitor_rom(std::string_view id) {
  for (const RomFile& rom : kMonitors) {
    if (rom.id == id) {
      return rom;
    }
  }
  throw std::runtime_error("IQ 151: no such monitor: " + std::string(id));
}

class Iq151 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Iq151(const CoreCreateParams& params)
      : MachineBase("IQ 151", kClockHz, kFrameClocks), link_{this}, cpu_(link_), ppi_(lines_),
        graphics_ppi_(graphics_lines_), keyboard_(controller_),
        monitor_(load_rom(params, monitor_rom(params.sync_settings.get_string("monitor")))),
        video_(params.sync_settings.get_string("video") == "64", params.sync_settings.get_bool("graphics"),
               load_rom(params, params.sync_settings.get_string("video") == "64" ? kWideFont : kNarrowFont)),
        cassette_({"hex", "bas", "txt", "mon"}, devices::read_iq151_text, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    ram_end_ = sync.get_string("ram") == "64" ? kRamSize : kSmallRam;
    accelerate_ = sync.get_bool("accelerate");
    load_module(params, sync.get_string("module"));

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (sync.get_bool("disk")) {
      disk_rom_ = load_rom(params, kDisk);
      disks_ = std::make_unique<Upd765Station>(kDiskGeometry,
                                               std::vector<std::string>{"iqd", "imd", "td0", "hfe", "scp", "mfi"},
                                               kClockHz / kCpuDivider, kDiskMechanism);
      disks_->controller().clock_8mhz = true;
      disks_->attach(bay_);
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    text_domain_.rebind(video_.text());
    add_domain(text_domain_);
    if (video_.graphics()) {
      dots_domain_.rebind(video_.dots());
      add_domain(dots_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (disks_) {
      offer<DriveActivity>(*disks_);
      offer<DiskInfo>(*disks_);
      light_ = std::make_unique<TapeAndDiskLight>(cassette_, *disks_);
      offer<DriveLight>(*light_);
    } else {
      offer<DriveLight>(cassette_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    interrupts_.set_request(kBreakInterrupt, keyboard_.break_down());
    video_.begin_frame();
    next_event_ = 0;
    pass_events();
    while (frame_cycle_ < kFrameClocks) {
      if (refresh_due_) {
        refresh_due_ = false;
        advance_clock(kRefreshStates * kCpuDivider);
        refresh_clocks_ += kRefreshStates * kCpuDivider;
      } else {
        state_ = 0;
        waits_ = 0;
        const int states = reset_held_ ? kHeldStates : static_cast<int>(cpu_.step());
        advance_clock((states + waits_) * kCpuDivider);
      }
      pass_events();
    }
    video_.draw_until(kFrameClocks);
    if (disks_) {
      disks_->catch_up(disk_time(clock_));
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("iq151", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("starting", starting_);
      archive.sync("amos_bank", amos_bank_);
      archive.sync("disk_rom_on", disk_rom_on_);
      archive.sync("tape_bit", tape_bit_);
      archive.sync("refresh_due", refresh_due_);
      archive.sync("refresh_clocks", refresh_clocks_);
      cpu_.sync_state(archive);
      ppi_.sync_state(archive);
      graphics_ppi_.sync_state(archive);
      interrupts_.sync_state(archive);
      video_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      if (disks_) {
        disks_->sync_state(archive);
      }
    });
  }

private:
  struct Lines {
    Iq151& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_b_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() {
      machine.polled_ = true;
      return machine.keyboard_.port_a(machine.port_b_output());
    }
    [[nodiscard]] int ppi_port_b_input() {
      machine.polled_ = true;
      return machine.keyboard_.port_b(static_cast<std::uint8_t>(machine.ppi_.port_a_bus()));
    }
    [[nodiscard]] int ppi_port_c_pins() { return machine.port_c_pins(); }
  };
  // GRAFIK's PPI: outputs only.
  struct GraphicsLines {
    Iq151& machine;
    void ppi_port_a_output(int value) { machine.video_.set_column(value); }
    void ppi_port_b_output(int value) { machine.video_.set_row(value); }
    void ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
      machine.video_.set_control(static_cast<std::uint8_t>(latch & ((lower_out ? 0x0F : 0) | (upper_out ? 0xF0 : 0))));
    }
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  void load_module(const CoreCreateParams& params, const std::string& name) {
    if (name == "basic6") {
      basic_ = load_rom(params, kBasic6);
    } else if (name == "basicg") {
      basic_ = load_rom(params, kBasicG);
      basic_dots_ = load_rom(params, kBasicGDots);
    } else if (name == "amos") {
      for (std::size_t index = 0; index < kAmos.size(); ++index) {
        amos_[index] = load_rom(params, kAmos[index]);
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0xFF); // the monitor takes &FF where BASIC would be to mean that it isn't there
    video_.power_on();
    reset_line();
  }
  void reset_line() override {
    starting_ = true;
    amos_bank_ = kAmosStart;
    disk_rom_on_ = false;
    tape_bit_ = false;
    refresh_due_ = false;
    ppi_.reset();
    graphics_ppi_.reset();
    interrupts_.reset();
    video_.reset();
    cpu_.reset();
    if (disks_) {
      disks_->reset(disk_time(clock_));
      disks_->set_motors(true); // an 8-inch drive's motor always turns
    }
    port_c_changed();
    update_interrupt();
  }

  // ---- time ----
  // Where the CPU is in the frame, within its instruction.
  // The disks stand still during a refresh: the program that takes their bytes would else come too late for some.
  [[nodiscard]] std::int64_t disk_time(std::int64_t clock) const { return (clock - refresh_clocks_) / kCpuDivider; }
  [[nodiscard]] int now() const { return frame_cycle_ + (state_ + waits_) * kCpuDivider; }

  // Each line has two events: its start, and the end of its picture.
  void pass_events() {
    constexpr int kEvents = kLines * 2;
    while (next_event_ < kEvents) {
      const int line = next_event_ / 2;
      const bool start = next_event_ % 2 == 0;
      if (line * kLineClocks + (start ? 0 : kActiveClocks) > frame_cycle_) {
        return;
      }
      ++next_event_;
      if (start) {
        begin_line(line);
      } else {
        interrupts_.set_request(kLineInterrupt, true);
      }
      update_interrupt();
    }
  }
  void begin_line(int line) {
    interrupts_.set_request(kLineInterrupt, false);
    if (line == 0) {
      interrupts_.set_request(kFrameInterrupt, false);
    } else if (line == kActiveLines) {
      interrupts_.set_request(kFrameInterrupt, true);
    }
    if (line % kRefreshLines == 0) {
      refresh_due_ = true;
    }
    if (line % kTapeClockHalf == 0) {
      tape_edge(line);
    }
  }
  [[nodiscard]] static bool tape_clock(int line) { return (line / kTapeClockHalf) % 2 != 0; }
  // The modulator: a flip-flop takes the data bit as the clock rises, and a gate joins it with the clock.
  void tape_edge(int line) {
    const bool clock = tape_clock(line);
    if (clock) {
      tape_bit_ = (port_c_output() & kTapeData) != 0;
    }
    const bool output = tape_bit_ != clock;
    cassette_.output(output);
    tape_sound_.set_level(synth_, sound_time(), output);
  }

  void update_interrupt() { cpu_.set_interrupt(interrupts_.interrupt()); }

  // The picture has the video memories to itself while it is drawn: the CPU waits for the line's end.
  void wait_for_picture() {
    const int at = now();
    const int line = at / kLineClocks;
    const int column = at % kLineClocks;
    if (line % kLines < kActiveLines && column < kActiveClocks) {
      waits_ += (kActiveClocks - column + kCpuDivider - 1) / kCpuDivider;
    }
  }

  // ---- memory ----
  [[nodiscard]] bool is_text(std::uint16_t address) const {
    return address >= (video_.wide() ? kWideText : kNarrowText) && address < kMonitorBase;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (address < kAmosBase) {
      return starting_ && address < kStartEnd ? monitor_[kStartRom + address] : ram_[address];
    }
    if (address >= kMonitorBase) {
      return monitor_[address - kMonitorBase];
    }
    if (is_text(address)) {
      return video_.text()[address % video_.text().size()];
    }
    if (disk_rom_on_ && address >= kDiskRom && address < kBasicEnd) {
      return disk_rom_[address - kDiskRom];
    }
    if (!basic_.empty() && address >= kBasicBase && address < kBasicEnd) {
      return basic_[address - kBasicBase];
    }
    if (!basic_dots_.empty() && address >= kBasicGraphics && address < kAmosEnd) {
      return basic_dots_[address - kBasicGraphics];
    }
    if (amos_bank_ < kAmosRam && address < kAmosEnd && !amos_[0].empty()) {
      return amos_[static_cast<std::size_t>(amos_bank_)][address - kAmosBase];
    }
    return address < ram_end_ ? ram_[address] : 0xFF;
  }
  // Writes reach the RAM behind a ROM.
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_text(address)) {
      video_.text()[address % video_.text().size()] = value;
    } else if (address < ram_end_ && address < kMonitorBase) {
      ram_[address] = value;
    }
  }

  // Each access of an instruction, in order: the opcode's takes four states and the others three.
  void access(std::uint16_t address) {
    // GRAFIK sees only the address when it makes the CPU wait, so it also delays the memory whose address ends as its
    // port's does (4-151-00342-4, page 5)
    constexpr std::uint8_t kDotsPort = 0xD4;
    if (is_text(address) ||
        ((address & 0xFF) == kDotsPort && video_.graphics() && video_.selected() && video_.picture_first())) {
      wait_for_picture();
    }
    state_ += state_ == 0 ? 4 : 3;
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    access(address);
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (is_text(address)) {
      video_.draw_until(now());
    }
    access(address);
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0x84:
    case 0x85:
    case 0x86:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 0x88:
    case 0x89: {
      const std::uint8_t value = interrupts_.read(port & 1);
      update_interrupt();
      return value;
    }
    case 0xAA:
    case 0xAB:
      if (disks_) {
        disks_->catch_up(disk_time(clock_ + now() - frame_cycle_));
        return port == 0xAA ? disks_->controller().read_status() : disks_->controller().read_data();
      }
      return 0xFF;
    case 0xAC:
      return disks_ && !disk_rom_on_ ? 0xFE : 0xFF;
    case 0xD4:
      if (video_.graphics() && video_.selected()) {
        if (video_.picture_first()) {
          wait_for_picture();
        }
        return video_.read_dots();
      }
      return 0xFF;
    case 0xFC:
    case 0xFD:
    case 0xFE:
    case 0xFF:
      return video_.wide() ? 0xFE : 0xFF; // how programs tell which of the two is there
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port) {
    case 0x80:
      starting_ = (value & 1) == 0;
      break;
    case 0x84:
    case 0x85:
    case 0x86:
    case 0x87:
      ppi_.write(port & 3, value);
      port_c_changed();
      break;
    case 0x88:
    case 0x89:
      interrupts_.write(port & 1, value);
      update_interrupt();
      break;
    case 0xAB:
      if (disks_) {
        disks_->catch_up(disk_time(clock_ + now() - frame_cycle_));
        disks_->controller().write_data(value);
      }
      break;
    case 0xAC:
      disk_rom_on_ = disks_ && (value & 1) != 0;
      break;
    case 0xD0:
    case 0xD1:
    case 0xD2:
    case 0xD3:
      if (video_.graphics()) {
        video_.draw_until(now());
        graphics_ppi_.write(port & 3, value);
      }
      break;
    case 0xD4:
      if (video_.graphics() && video_.selected()) {
        video_.draw_until(now());
        if (video_.picture_first()) {
          wait_for_picture();
        }
        video_.write_dots(value);
      }
      break;
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      amos_bank_ = value & 3;
      break;
    case 0xFC:
    case 0xFD:
    case 0xFE:
    case 0xFF:
      video_.draw_until(now());
      video_.allow_double_width((value & 1) != 0);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t port_b_output() const {
    return static_cast<std::uint8_t>(ppi_.dir_b_input() ? 0xFF : ppi_.port_b_latch());
  }
  // Port C's lower half, as an input low: the machine is silent and its motors stand until the monitor sets the PPI up.
  [[nodiscard]] std::uint8_t port_c_output() const {
    return static_cast<std::uint8_t>(ppi_.dir_cl_input() ? 0 : ppi_.port_c_latch() & 0x0F);
  }
  void port_c_changed() {
    const std::uint8_t output = port_c_output();
    beeper_.set_level(synth_, sound_time(), (output & kSpeaker) != 0);
    cassette_.motor((output & kTapeMotors) != 0);
  }

  [[nodiscard]] int port_c_pins() {
    const std::uint8_t output = port_c_output();
    if ((output & kTapeMotors) == 0) {
      polled_ = true;
      return keyboard_.modifiers() | output;
    }
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    const bool clock = tape_clock(now() / kLineClocks % kLines);
    return output | (tape ? kTapeInput | kSecondTapeInput : 0) | (clock ? kTapeClock : 0);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"iq151"}; }

  Link link_;
  Cpu cpu_;
  Lines lines_{*this};
  GraphicsLines graphics_lines_{*this};
  devices::Ppi8255<Lines> ppi_;
  devices::Ppi8255<GraphicsLines> graphics_ppi_;
  devices::I8259 interrupts_;
  iq151::Keyboard keyboard_;
  std::vector<std::uint8_t> monitor_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> basic_dots_; // BASIC G's other ROM
  std::array<std::vector<std::uint8_t>, kAmos.size()> amos_;
  std::vector<std::uint8_t> disk_rom_;
  iq151::Video video_;
  Cassette cassette_;
  std::unique_ptr<Upd765Station> disks_; // none without DISC 2
  std::unique_ptr<TapeAndDiskLight> light_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kRamSize> ram_{};
  std::size_t ram_end_ = kSmallRam;
  bool accelerate_ = true;
  bool starting_ = true; // the monitor's second half answers at &0000 too
  int amos_bank_ = kAmosStart;
  bool disk_rom_on_ = false;
  bool tape_bit_ = false;
  bool refresh_due_ = false;
  std::int64_t refresh_clocks_ = 0; // all of them since the start
  int next_event_ = 0;
  int state_ = 0; // T-states into the instruction, without the waits
  int waits_ = 0; // and the wait states so far

  I8080TapeSkip tape_skip_{kLoaderWindow, kCpuDivider};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain text_domain_{"Video RAM", std::span(ram_)}; // (bound to the video's own in the constructor)
  ByteSpanDomain dots_domain_{"Graphics RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"Monitor ROM", std::span(monitor_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}
std::uint8_t Link::interrupt_acknowledge() {
  const std::uint8_t value = machine_->interrupts_.inta();
  machine_->update_interrupt();
  return value;
}

class Iq151Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    auto small = model_sync_defaults(kDiskModel);
    small["model"] = std::string(kDiskModel);
    small["ram"] = std::string("32");
    presets.push_back({"iq151-disk-32k", "IQ 151 with the disk unit (32K)",
                       "For the disks whose CP/M was made for 32K: each system lies where the memory ends.",
                       std::move(small)});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"iq151",
                                "",
                                "IQ 151",
                                "IQ 151",
                                "Vitrine contributors",
                                "ZPA's IQ 151, the school computer of Czechoslovakia: an 8080 with its picture, its "
                                "languages and its disks in plug-in modules.",
                                "Czechoslovakia",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {kDefaultModel, "Tesla MHB8080A (an Intel 8080A), 2.048 MHz",
         "VIDEO 32 or VIDEO 64 module, text in 32 or 64 columns; GRAFIK module, 512x256", "beeper", "32K", "cassette"},
        {kDiskModel, "Tesla MHB8080A (an Intel 8080A), 2.048 MHz",
         "VIDEO 64 module, text in 64 columns; GRAFIK module, 512x256", "beeper", "64K",
         "cassette; two 8-inch disk drives (uPD765)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "With BASIC and a cassette recorder, or with the disk unit for CP/M.",
                      kDefaultModel, {{kDefaultModel, "IQ 151"}, {kDiskModel, "IQ 151 with disk unit"}});
      schema.add_enum("module", "Language module", "What is in the slot for a language.", "basic6",
                      {{"none", "None: the monitor"},
                       {"basic6", "BASIC 6"},
                       {"basicg", "BASIC G, with graphics"},
                       {"amos", "AMOS: Pascal and the assembler"}});
      schema.add_enum("video", "Text module", "VIDEO 32 has 32 characters to a line, VIDEO 64 has 64.", "32",
                      {{"32", "VIDEO 32"}, {"64", "VIDEO 64"}});
      schema.add_bool("graphics", "GRAFIK module", "512 x 256 dots over the text.", true);
      schema.add_enum("ram", "Memory", "", "32", {{"32", "32K"}, {"64", "64K"}});
      std::vector<SettingOption> monitors;
      for (const RomFile& rom : kMonitors) {
        monitors.push_back({rom.id, rom.label});
      }
      schema.add_enum("monitor", "Monitor ROM", "CP/M's disks need one of those made for it.", "standard",
                      std::move(monitors));
      schema.add_bool("disk", "DISC 2 module", "The controller of the disk unit, with two 8-inch drives.", false);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const RomFile& rom, const std::string& before, bool required) {
        const std::string label = before + rom.label;
        list.push_back({firmware_id(rom), label, required, {{rom.sha1, rom.size, label}}});
      };
      for (const RomFile& rom : kMonitors) {
        add(rom, "IQ 151 monitor: ", list.empty());
      }
      add(kNarrowFont, "IQ 151 ", true);
      add(kWideFont, "IQ 151 ", false);
      add(kBasic6, "IQ 151 ", true);
      add(kBasicG, "IQ 151 ", false);
      add(kBasicGDots, "IQ 151 ", false);
      for (const RomFile& rom : kAmos) {
        add(rom, "IQ 151 ", false);
      }
      add(kDisk, "IQ 151 ", false);
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override {
    return {"module", "video", "ram", "monitor", "disk"};
  }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const bool disk = model == kDiskModel;
    return {{"module", std::string(disk ? "none" : "basic6")},
            {"video", std::string(disk ? "64" : "32")},
            {"ram", std::string(disk ? "64" : "32")},
            {"monitor", std::string(disk ? "cpm" : "standard")},
            {"disk", disk}};
  }

  std::map<std::string, std::string> default_bindings() const override { return iq151::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Iq151>(params);
  }
};

} // namespace

const emu::CoreFactory& iq151_factory() {
  static const Iq151Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
