// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Heath's H8 of 1977: an 8080 on a bus of its own, with a front panel of octal digits and keys that a monitor ROM
// works. Beside the processor's and the panel's boards it has here 16K to 64K of memory, the H8-5's cassette interface,
// the H-17's disk controller, a serial board with an H19 on it, and the HA-8-8 that can put RAM in the ROMs' place.
//
//   &0000  the monitor ROM: PAM-8's 1K, or XCON-8's first 2K
//   &1400  1K of RAM for the disk's ROM, which can be written while the controller says so
//   &1800  the disk controller's ROM, 2K
//   &2000  RAM
//
// The memory's and the ports' maps and the interrupts are described by MAME's drivers (src/mame/heathzenith/h8.cpp,
// src/devices/bus/heathzenith/h8/, BSD-3-Clause, Mark Garlanger). See docs/heathkit.md.

#include "cores/heathkit/h8.h"

#include "cores/heathkit/cassette_card.h"
#include "cores/heathkit/h17_drives.h"
#include "cores/heathkit/h8_panel.h"
#include "cores/heathkit/serial_console.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/panel_strip.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/usart_port.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::heathkit {
namespace {

using namespace vitrine::emu;

// The terminal's crystal: the processor's 18.432 MHz one, divided by nine, gives a sixth of it.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuClocks = 6;
constexpr int kDiskClocks = kClockHz / devices::H17Controller::kClockHz;
constexpr int kDeviceClocks = 16 * kCpuClocks; // how often the terminal and the rest catch up
constexpr int kIdleStates = 4;

constexpr std::uint16_t kFloppyRam = 0x1400;
constexpr std::uint16_t kFloppyRom = 0x1800;
constexpr std::uint16_t kMainRam = 0x2000;
constexpr std::size_t kAddressSpace = 0x10000;
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kFloppyRomSize = 2 * kKilobyte;

constexpr int kPictureHeight = H19Console::kHeight + PanelStrip::kHeight;

class H8;

struct Link {
  H8* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class H8 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit H8(const CoreCreateParams& params)
      : MachineBase("Heathkit", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        has_8250_(params.sync_settings.get_string("console") != "h8-5"), link_{this}, cpu_(link_),
        panel_(controller_, kClockHz, required_firmware(params, "heathkit.h19_font", devices::H19Terminal::kFontSize)),
        console_(controller_, params), usart_(std::stoi(params.sync_settings.get_string("baud"))),
        cassette_(clock_, kClockHz), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const std::string memory = sync.get_string("ram");
    ram_size_ = memory == "model" ? kAddressSpace : static_cast<std::size_t>(std::stoi(memory)) * kKilobyte;
    if (sync.get_string("h8_monitor") == "pam8") {
      monitor_ = required_firmware(params, "heathkit.pam8", kKilobyte);
      floppy_rom_ = required_firmware(params, "heathkit.h17", kFloppyRomSize);
    } else {
      // the disk's ROM is this one's upper half, which XCON-8 copies from there into the RAM
      monitor_ = required_firmware(params, "heathkit.xcon8", 2 * kFloppyRomSize);
      floppy_rom_.assign(monitor_.begin() + kFloppyRomSize, monitor_.end());
    }
    disks_.attach(bay_);
    cassette_.attach(controller_, bay_);
    cassette_.set_accelerated(sync.get_bool("accelerate"));
    add_power_buttons();

    constexpr int kNoMemoryTest = 0x20;
    constexpr int kAutoBoot = 0x80;
    switches_ = static_cast<std::uint8_t>((sync.get_bool("memory_test") ? 0 : kNoMemoryTest) |
                                          (sync.get_bool("auto_boot") ? kAutoBoot : 0));

    monitor_domain_.rebind(std::span(monitor_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(monitor_domain_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer<TapeDeckStatus>(cassette_.player());
    offer_debugger(debug_);
    framebuffer_.assign(static_cast<std::size_t>(H19Console::kWidth) * kPictureHeight, 0xFF000000u);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    console_.sample(input);
    panel_.sample(input);
    cassette_.sample(input);
    if (panel_.reset_pressed() && !panel_reset_held_) {
      reset_line();
    }
    panel_reset_held_ = panel_.reset_pressed();
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not

    const bool held = reset_held_ || panel_reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      int states = kIdleStates;
      if (!held) {
        set_interrupt();
        states = static_cast<int>(cpu_.step());
      }
      advance_clock(states * kCpuClocks);
      panel_.run_to(clock_);
      if (clock_ >= next_devices_) {
        run_devices();
      }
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
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    panel_sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    show_panel_ = settings.get_bool("panel");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("h8", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("floppy_ram", std::span(floppy_ram_));
      archive.sync("port", port_);
      archive.sync("panel_reset_held", panel_reset_held_);
      archive.sync("next_devices", next_devices_);
      cpu_.sync_state(archive);
      panel_.sync_state(archive);
      console_.sync_state(archive);
      if (has_8250_) {
        serial_.sync_state(archive);
      } else {
        usart_.sync_state(archive);
      }
      disks_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_sound_.sync_state(archive);
      panel_sound_.sync_state(archive);
    });
  }

private:
  // The HA-8-8's port.
  static constexpr int kRamAtZero = 0x20;
  static constexpr int kSecondSide = 0x40;

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    floppy_ram_.fill(0);
    console_.terminal().power_on();
    reset_line();
  }

  void reset_line() override {
    cpu_.reset();
    panel_.reset();
    serial_.reset();
    usart_.reset();
    disks_.controller().reset();
    cassette_.reset();
    write_configuration(0);
  }

  // ---- memory ----
  // RAM is there from &2000 up, and with all 64K under the ROMs too.
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    return ram_size_ == kAddressSpace || (address >= kMainRam && address < kMainRam + ram_size_);
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kMainRam && (port_ & kRamAtZero) == 0) {
      if (address >= kFloppyRom) {
        return floppy_rom_[address - kFloppyRom];
      }
      if (address >= kFloppyRam) {
        return floppy_ram_[address - kFloppyRam];
      }
      return address < monitor_.size() ? monitor_[address] : std::uint8_t{0xFF};
    }
    return is_ram(address) ? ram_[address] : std::uint8_t{0xFF};
  }
  // XCON-8 copies itself into the RAM beneath by writing where it reads.
  void poke(std::uint16_t address, std::uint8_t value) {
    if ((port_ & kRamAtZero) == 0 && address >= kFloppyRam && address < kFloppyRom &&
        disks_.controller().ram_writable()) {
      floppy_ram_[address - kFloppyRam] = value;
    }
    if (is_ram(address)) {
      ram_[address] = value;
    }
  }

  // ---- interrupts ----
  // The board puts a call to the lowest level's routine on the bus.
  void set_interrupt() {
    constexpr int kPanelLevel = 1;
    constexpr int kStepLevel = 2;
    constexpr int kConsoleLevel = 3;
    constexpr int kRestart = 0xC7;
    const bool console = has_8250_ ? serial_.interrupt() : usart_.received();
    const unsigned levels = (panel_.clock_interrupt() ? 1u << kPanelLevel : 0u) |
                            (panel_.step_interrupt() ? 1u << kStepLevel : 0u) | (console ? 1u << kConsoleLevel : 0u);
    const int lowest = levels != 0 ? std::countr_zero(levels) : 0;
    cpu_.set_interrupt(levels != 0, static_cast<std::uint8_t>(kRestart | lowest << 3));
  }

  // ---- the ports ----
  enum Port : std::uint8_t {
    kDisk = 0x7C,
    kSerial = 0xE8,
    kPanelControl = 0xF0,
    kPanelSegments = 0xF1,
    kConfiguration = 0xF2,
    kCassetteData = 0xF8,
    kCassetteControl = 0xF9,
    kUsart = 0xFA
  };
  static constexpr int kDiskPorts = 4;
  static constexpr int kSerialPorts = 8;
  static constexpr int kUsartPorts = 2;

  [[nodiscard]] static bool is_disk(std::uint8_t port) { return port / kDiskPorts == kDisk / kDiskPorts; }
  [[nodiscard]] bool is_serial(std::uint8_t port) const {
    return has_8250_ && port / kSerialPorts == kSerial / kSerialPorts;
  }
  [[nodiscard]] bool is_usart(std::uint8_t port) const {
    return !has_8250_ && port / kUsartPorts == kUsart / kUsartPorts;
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (is_disk(port)) {
      disks_.controller().run_to(clock_ / kDiskClocks);
      return disks_.controller().read(port - kDisk);
    }
    if (is_serial(port)) {
      return serial_.read(port - kSerial, clock_);
    }
    if (is_usart(port)) {
      return usart_.read(port);
    }
    switch (port) {
    case kPanelControl:
      return panel_.read_keys();
    case kConfiguration:
      return switches_;
    case kCassetteData:
      return cassette_.read_data();
    case kCassetteControl:
      return cassette_.read_status();
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    if (is_disk(port)) {
      disks_.controller().run_to(clock_ / kDiskClocks);
      disks_.controller().write(port - kDisk, value);
      return;
    }
    if (is_serial(port)) {
      serial_.write(port - kSerial, value, clock_);
      return;
    }
    if (is_usart(port)) {
      usart_.write(port, value);
      return;
    }
    switch (port) {
    case kPanelControl:
      panel_.write_control(value, clock_);
      break;
    case kPanelSegments:
      panel_.write_segments(value, clock_);
      break;
    case kConfiguration:
      write_configuration(value);
      break;
    case kCassetteData:
      cassette_.write_data(value);
      break;
    case kCassetteControl:
      cassette_.write_control(value);
      break;
    default:
      break;
    }
  }

  void write_configuration(std::uint8_t value) {
    port_ = value;
    disks_.controller().run_to(clock_ / kDiskClocks);
    disks_.controller().set_side((value & kSecondSide) != 0 ? 1 : 0);
  }

  // ---- everything that goes on beside the processor ----
  void run_devices() {
    next_devices_ += kDeviceClocks;
    console_.run_to(clock_, synth_, sound_time());
    if (has_8250_) {
      serial_.run_to(clock_);
    } else {
      usart_.run_to(clock_, &console_.terminal());
    }
    cassette_.catch_up();
    tape_sound_.set_level(synth_, sound_time(), cassette_.sound());
    panel_sound_.set_level(synth_, sound_time(), panel_.speaker(clock_));
  }

  // ---- the picture ----
  void draw() {
    console_.draw();
    const std::size_t size = static_cast<std::size_t>(H19Console::kWidth) * H19Console::kHeight;
    std::copy_n(console_.video().pixels, size, framebuffer_.begin());
    panel_.draw(clock_, cpu_.inte(), std::span(framebuffer_).subspan(size));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return panel_.layout_beside(console_.keyboard().layout());
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"heathkit-h8"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  const bool has_8250_; // the H8-4 serial board; otherwise the H8-5's half
  Link link_;
  Cpu cpu_;
  H8Panel panel_;
  H19Console console_;
  SerialConsole serial_{console_.terminal()};
  UsartPort usart_;
  CassetteCard cassette_;
  H17Drives disks_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape"};
  devices::OneBitBeeper panel_sound_{"panel"};

  std::array<std::uint8_t, kAddressSpace> ram_{};
  std::array<std::uint8_t, kKilobyte> floppy_ram_{};
  std::vector<std::uint8_t> monitor_;
  std::vector<std::uint8_t> floppy_rom_;
  std::size_t ram_size_ = 0;
  std::uint8_t switches_ = 0; // the HA-8-8's
  bool show_panel_ = true;

  std::uint8_t port_ = 0;
  bool panel_reset_held_ = false;
  std::int64_t next_devices_ = kDeviceClocks;
  std::vector<std::uint32_t> framebuffer_;

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain monitor_domain_{"Monitor ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  machine_->panel_.instruction(machine_->cpu_.inte());
  machine_->debug_.instruction(pc, interrupt);
}

} // namespace

std::unique_ptr<emu::Core> create_h8(const emu::CoreCreateParams& params) { return std::make_unique<H8>(params); }

} // namespace vitrine::cores::heathkit
