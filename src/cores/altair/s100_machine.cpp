// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The first computers sold as kits for the home, MITS' Altair 8800 of 1975 and IMSAI's 8080 of 1976: an 8080 at 2 MHz,
// a front panel, and a bus of a hundred lines with whatever boards their owner put on it. Here those are the memory, a
// serial board with a terminal on it, and a disk controller.
//
//   Altair 8800                               IMSAI 8080
//   &FD00  the turnkey board's monitor        &D800  the monitor, which a reset also puts at &0000
//   &FF00  the disk's boot loader
//   ports  &08-&0A  88-DCDD disks             ports  &02-&05  SIO-2 serial board
//          &10-&13  88-2SIO serial board             &F3      which of its places the monitor is at
//          &FF      the address switches              &FD      FIF disks
//                   above A7                          &FF      the same switches; the lamps
//
// Everything else is RAM, as much as is fitted. See docs/altair.md for where each part is described.

#include "cores/altair/s100_machine.h"

#include "cores/altair/acia_port.h"
#include "cores/altair/disk_drives.h"
#include "cores/altair/front_panel.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/usart_port.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/storage/program/intel_hex/intel_hex.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::altair {
namespace {

using namespace vitrine::emu;

// The machine's clock is the terminal's crystal, of which the 8080's 2 MHz is 125 parts in 768.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 2'000'000;
constexpr int kClockParts = 768;
constexpr int kCpuParts = 125;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kIdleStates = 4;
constexpr int kTerminalClocks = 96; // how often the terminal catches up

// The terminal is switched on first: it has to have cleared its screen before the computer writes to it.
constexpr int kTerminalFirstFrames = 40;

constexpr std::size_t kAddressSpace = 0x10000;
constexpr std::size_t kKilobyte = 1024;
constexpr std::uint16_t kTurnkeyBase = 0xFD00;
constexpr std::uint16_t kLoaderBase = 0xFF00;
constexpr std::size_t kMitsRomSize = 256;
constexpr std::uint16_t kMonitorBase = 0xD800;
constexpr std::size_t kMonitorSize = 1920;

constexpr int kPictureHeight = H19Console::kHeight + FrontPanel::kHeight;

class S100Machine;

struct Link {
  S100Machine* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_stack(std::uint16_t address);
  void write_stack(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class S100Machine final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit S100Machine(const CoreCreateParams& params)
      : MachineBase("Altair", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        model_(params.sync_settings.get_string("model") == "imsai8080" ? Model::Imsai8080 : Model::Altair8800),
        link_{this}, cpu_(link_),
        panel_(controller_, model_, required_firmware(params, "heathkit.h19_font", devices::H19Terminal::kFontSize)),
        console_(controller_, params), acia_(baud(params)), usart_(baud(params)), spare_acia_(baud(params)), old_serial_(baud(params)),
        spare_usart_(baud(params)),
        disks_(model_, {[this](std::uint16_t address) { return peek(address); },
                        [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }}),
        program_slot_(
            {"program", "Program (straight into memory)", {"hex"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_program(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    ram_size_ = static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * kKilobyte;
    starts_itself_ = sync.get_string("start") == "itself";
    sense_ = static_cast<std::uint8_t>(sync.get_int("sense"));
    if (model_ == Model::Altair8800) {
      turnkey_ = required_firmware(params, "altair.turnmon", kMitsRomSize);
      loader_ = required_firmware(params, "altair.dbl", kMitsRomSize);
    } else {
      monitor_ = required_firmware(params, "altair.imsai_monitor", kMonitorSize);
    }
    disks_.attach(bay_);
    bay_.attach(program_slot_);
    add_power_buttons();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer_debugger(debug_);
    framebuffer_.assign(static_cast<std::size_t>(H19Console::kWidth) * kPictureHeight, 0xFF000000u);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    console_.sample(input);
    panel_.begin_frame();
    work_panel(panel_.sample(input));
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not
    if (start_wait_ > 0 && --start_wait_ == 0) {
      start();
    }

    while (frame_cycle_ < frame_cycles_) {
      int states = kIdleStates;
      if (running_ && !reset_held_) {
        states = static_cast<int>(cpu_.step());
        if (cpu_.Halted) {
          panel_.cycle(cpu_.PC, 0xFF, kHaltStatus);
        }
      }
      cpu_clock_ += states;
      advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
      if (clock_ >= next_terminal_) {
        run_devices();
      }
    }
    if (!running_) {
      // stopped before an instruction, whose address and first byte are on the bus
      panel_.cycle(cpu_.PC, peek(cpu_.PC), kFetchStatus);
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int height = show_panel_ ? kPictureHeight : H19Console::kHeight;
    return {framebuffer_.data(),
            H19Console::kWidth,
            height,
            H19Console::kWidth,
            H19Console::kVirtualWidth,
            H19Console::kVirtualHeight * height / H19Console::kHeight,
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    console_.put_settings(settings);
    show_panel_ = settings.get_bool("panel");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("s100", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      archive.sync("running", running_);
      archive.sync("rom_control", rom_control_);
      archive.sync("lamps", lamps_);
      cpu_.sync_state(archive);
      panel_.sync_state(archive);
      console_.sync_state(archive);
      if (model_ == Model::Altair8800) {
        acia_.sync_state(archive);
        spare_acia_.sync_state(archive);
        archive.section("old_serial", 1, [&] {
          old_serial_.sync_state(archive);
          archive.sync("on_old_serial", on_old_serial_);
        });
      } else {
        usart_.sync_state(archive);
        spare_usart_.sync_state(archive);
      }
      disks_.sync_state(archive);
      program_slot_.sync_state(archive);
    });
  }

private:
  static constexpr std::uint8_t kFetchStatus =
      FrontPanel::kMemoryRead | FrontPanel::kInstruction | FrontPanel::kNotWriting;
  static constexpr std::uint8_t kReadStatus = FrontPanel::kMemoryRead | FrontPanel::kNotWriting;
  static constexpr std::uint8_t kHaltStatus =
      FrontPanel::kMemoryRead | FrontPanel::kHaltAcknowledge | FrontPanel::kNotWriting;
  // The IMSAI's port &F3: the monitor is not at &D800, and not at &0000.
  static constexpr int kNotAtItsPlace = 0x80;
  static constexpr int kNotAtZero = 0x40;

  static int baud(const CoreCreateParams& params) { return std::stoi(params.sync_settings.get_string("baud")); }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    console_.terminal().power_on();
    acia_.power_on();
    spare_acia_.power_on();
    // the 88-SIO has nothing to set: it is always ready for eight bits
    old_serial_.power_on();
    old_serial_.write(0, 0x03);
    old_serial_.write(0, 0x15);
    on_old_serial_ = false;
    usart_.reset();
    spare_usart_.reset();
    panel_.power_on(static_cast<std::uint16_t>(sense_ << 8));
    lamps_ = 0;
    reset_line();
    running_ = false;
    start_wait_ = kTerminalFirstFrames;
  }

  void reset_line() override {
    cpu_.reset();
    disks_.reset();
    // The monitor starts at &0000, unless somebody means to work there from the panel.
    rom_control_ = starts_itself_ ? 0 : kNotAtZero;
    if (start_wait_ == 0) {
      start();
    }
  }

  // What the owner of a machine that starts itself has wired it to do.
  void start() {
    if (program_) {
      load_program();
    } else if (starts_itself_) {
      if (model_ == Model::Altair8800) {
        cpu_.PC = disks_.has_disk(0) ? kLoaderBase : kTurnkeyBase;
      }
      running_ = true;
    }
  }

  // ---- memory ----
  // A ROM's byte at an address, or -1.
  [[nodiscard]] int rom_byte(std::uint16_t address) const {
    if (model_ == Model::Altair8800) {
      if (address >= kLoaderBase) {
        return loader_[address - kLoaderBase];
      }
      return address >= kTurnkeyBase && address < kTurnkeyBase + kMitsRomSize ? turnkey_[address - kTurnkeyBase] : -1;
    }
    if ((rom_control_ & kNotAtItsPlace) == 0 && address >= kMonitorBase && address < kMonitorBase + kMonitorSize) {
      return monitor_[address - kMonitorBase];
    }
    return (rom_control_ & kNotAtZero) == 0 && address < kMonitorSize ? monitor_[address] : -1;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const int rom = rom_byte(address);
    if (rom >= 0) {
      return static_cast<std::uint8_t>(rom);
    }
    return address < ram_size_ ? ram_[address] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_size_ && rom_byte(address) < 0) {
      ram_[address] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address, std::uint8_t status) {
    const std::uint8_t value = peek(address);
    panel_.cycle(address, value, status);
    return value;
  }
  void write_memory(std::uint16_t address, std::uint8_t value, std::uint8_t status) {
    poke(address, value);
    panel_.cycle(address, value, status);
  }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kSenseSwitches = 0xFF;
    if (port == kSenseSwitches) {
      return static_cast<std::uint8_t>(panel_.switches() >> 8);
    }
    return model_ == Model::Altair8800 ? read_altair_port(port) : read_imsai_port(port);
  }
  static constexpr std::uint8_t kOldSerial = 0x00;
  [[nodiscard]] std::uint8_t read_altair_port(std::uint8_t port) {
    switch (port) {
    case 0x08:
      return disks_.mits().read_status(cpu_clock_);
    case 0x09:
      return disks_.mits().read_sector(cpu_clock_);
    case 0x0A:
      return disks_.mits().read_data(cpu_clock_);
    case kOldSerial: // both its flags are 0 when it is ready
      return static_cast<std::uint8_t>(((old_serial_.read(0) & 0x01) != 0 ? 0 : 0x01) |
                                       ((old_serial_.read(0) & 0x02) != 0 ? 0 : 0x80));
    case kOldSerial + 1:
      return old_serial_.read(1);
    case 0x10:
    case 0x11:
      return acia_.read(port & 1);
    case 0x12:
    case 0x13:
      return spare_acia_.read(port & 1);
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint8_t read_imsai_port(std::uint8_t port) {
    switch (port) {
    case 0x02:
    case 0x03:
      return usart_.read(port & 1);
    case 0x04:
    case 0x05:
      return spare_usart_.read(port & 1);
    case 0x14:
    case 0x15:
      return 0; // the parallel port of IMSAI's own keyboard, which the monitor asks: nothing has been typed
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    if (model_ == Model::Altair8800) {
      write_altair_port(port, value);
    } else {
      write_imsai_port(port, value);
    }
  }
  void write_altair_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x08:
      disks_.mits().select(value);
      break;
    case 0x09:
      disks_.mits().write_control(value, cpu_clock_);
      break;
    case 0x0A:
      disks_.mits().write_data(value, cpu_clock_);
      break;
    case kOldSerial + 1:
      on_old_serial_ = true;
      old_serial_.write(1, value);
      break;
    case 0x10:
    case 0x11:
      on_old_serial_ = false;
      acia_.write(port & 1, value);
      break;
    case 0x12:
    case 0x13:
      spare_acia_.write(port & 1, value);
      break;
    default:
      break;
    }
  }
  void write_imsai_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x02:
    case 0x03:
      usart_.write(port & 1, value);
      break;
    case 0x04:
    case 0x05:
      spare_usart_.write(port & 1, value);
      break;
    case 0xF3:
      rom_control_ = value;
      break;
    case 0xFD:
      disks_.imsai().write(value, cpu_clock_);
      break;
    case 0xFF:
      lamps_ = static_cast<std::uint8_t>(~value); // they light for a 0
      break;
    default:
      break;
    }
  }

  // ---- everything that goes on beside the processor ----
  void run_devices() {
    next_terminal_ += kTerminalClocks;
    console_.run_to(clock_, synth_, sound_time());
    if (model_ == Model::Altair8800) {
      acia_.run_to(clock_, on_old_serial_ ? nullptr : &console_.terminal());
      old_serial_.run_to(clock_, on_old_serial_ ? &console_.terminal() : nullptr);
      spare_acia_.run_to(clock_, nullptr);
    } else {
      usart_.run_to(clock_, &console_.terminal());
      spare_usart_.run_to(clock_, nullptr);
      disks_.imsai().run_to(cpu_clock_);
    }
  }

  // ---- the front panel ----
  void work_panel(const FrontPanel::Actions& actions) {
    if (actions.stop) {
      running_ = false;
    }
    if (actions.reset) {
      cpu_.reset();
    }
    if (!running_ && start_wait_ == 0) {
      work_stopped(actions);
    }
    if (actions.run && start_wait_ == 0) {
      running_ = true;
    }
  }
  // The switches that only work while the processor is stopped.
  void work_stopped(const FrontPanel::Actions& actions) {
    const std::uint16_t switches = panel_.switches();
    if (actions.examine) {
      cpu_.PC = switches; // the panel puts a jump on the bus
    }
    if (actions.examine_next || actions.deposit_next) {
      cpu_.PC = static_cast<std::uint16_t>(cpu_.PC + 1);
    }
    if (actions.deposit || actions.deposit_next) {
      poke(cpu_.PC, static_cast<std::uint8_t>(switches & 0xFF));
    }
    if (actions.step) {
      cpu_clock_ += cpu_.step();
    }
  }

  // ---- a program put straight into memory ----
  static devices::IntelHex read_program(std::span<const std::uint8_t> image) {
    auto hex = devices::read_intel_hex(image);
    if (!hex) {
      throw std::runtime_error("Not a program in Intel's hexadecimal format, or a damaged one");
    }
    return std::move(*hex);
  }
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      return;
    }
    program_ = read_program(image);
    if (!restored && start_wait_ == 0) {
      load_program();
    }
  }
  void load_program() {
    cpu_.reset();
    rom_control_ = kNotAtItsPlace | kNotAtZero;
    for (const devices::IntelHex::Part& part : program_->parts) {
      for (std::size_t index = 0; index < part.bytes.size(); ++index) {
        poke(static_cast<std::uint16_t>(part.address + index), part.bytes[index]);
      }
    }
    cpu_.PC = program_->start != 0 ? program_->start : program_->lowest();
    running_ = true;
  }

  // ---- the picture ----
  void draw() {
    console_.draw();
    const VideoView terminal = console_.video();
    const std::size_t size = static_cast<std::size_t>(H19Console::kWidth) * H19Console::kHeight;
    std::copy_n(terminal.pixels, size, framebuffer_.begin());
    if (show_panel_) {
      panel_.draw({cpu_.inte(), running_, lamps_}, std::span(framebuffer_).subspan(size));
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows = panel_.layout();
    const std::vector<KeyboardRow> keys = console_.keyboard().layout();
    rows.insert(rows.end(), keys.begin(), keys.end());
    return rows;
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> controls = panel_.lit();
    const std::vector<std::string> keys = console_.keyboard().lit();
    controls.insert(controls.end(), keys.begin(), keys.end());
    return controls;
  }

  const Model model_;
  Link link_;
  Cpu cpu_;
  FrontPanel panel_;
  H19Console console_;
  AciaPort acia_;
  UsartPort usart_;
  AciaPort spare_acia_; // the boards' second lines, with nothing on them
  // The 88-SIO, the first serial board, for the programs that know only that one (4K BASIC 3.2). Whichever board a program
  // sends to has the terminal.
  AciaPort old_serial_;
  bool on_old_serial_ = false;
  UsartPort spare_usart_;
  DiskDrives disks_;
  ImageSlot program_slot_;
  SlotBay bay_;

  std::array<std::uint8_t, kAddressSpace> ram_{};
  std::vector<std::uint8_t> turnkey_;
  std::vector<std::uint8_t> loader_;
  std::vector<std::uint8_t> monitor_;
  std::size_t ram_size_ = 0;
  bool starts_itself_ = true;
  std::uint8_t sense_ = 0;
  bool show_panel_ = true;

  std::int64_t cpu_clock_ = 0; // in the processor's states
  std::int64_t next_terminal_ = kTerminalClocks;
  int start_wait_ = 0;
  bool running_ = false;
  int rom_control_ = 0;
  std::uint8_t lamps_ = 0;
  std::optional<devices::IntelHex> program_;
  std::vector<std::uint32_t> framebuffer_;

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address, S100Machine::kFetchStatus); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address, S100Machine::kReadStatus);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value, 0);
}
std::uint8_t Link::read_stack(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address, S100Machine::kReadStatus | FrontPanel::kStack);
}
void Link::write_stack(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value, FrontPanel::kStack);
}
// The port's number is on both halves of the address lines.
std::uint8_t Link::input(std::uint8_t port) {
  const std::uint8_t value = machine_->read_port(port);
  machine_->panel_.cycle(static_cast<std::uint16_t>(port * 0x101), value, FrontPanel::kInput | FrontPanel::kNotWriting);
  return value;
}
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
  machine_->panel_.cycle(static_cast<std::uint16_t>(port * 0x101), value, FrontPanel::kOutput);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

} // namespace

std::unique_ptr<emu::Core> create_s100_machine(const emu::CoreCreateParams& params) {
  return std::make_unique<S100Machine>(params);
}

} // namespace vitrine::cores::altair
