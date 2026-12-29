// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robert Justice,68bit
// Derived from: MAME @ db241df3f0
//               src/mame/swtpc/swtpc09.cpp and swtpc09_m.cpp (where the cards are in the memory, and the address
// translation), commit d066f16134121f02a2fd9716582a17f8ee66f6d5. Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Southwest Technical Products' 6809 computer of 1979: the 6800's cabinet and cards with the MP-09 processor board, a
// 6809 at 1 MHz. A small RAM on the board turns the address's top four bits into the bus's, so that the monitor can put
// what memory there is where FLEX wants it.
//
//   0000-DFFF  RAM, as much as is fitted
//   E000-E07F  the eight port cards, sixteen addresses each
//              E004  MP-S2: an ACIA, the terminal
//              E014  the disk card's drive register; E018 its controller
//   F800-FFFF  the monitor's 2K
//   FFF0-FFFF  written: the translation, a byte for each 4K; the bus's address bits 12 to 15 the other way up
// These are the bus's addresses; the last 256 aren't translated. See docs/swtpc.md.

#include "cores/swtpc/mp09.h"

#include "cores/altair/acia_port.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/swtpc/disk_card.h"
#include "devices/cpu/m6809/m6809.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::swtpc {
namespace {

using namespace vitrine::emu;

// The machine's clock is the terminal's crystal, of which the processor's 1 MHz is 125 parts in 1536.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 1'000'000; // a quarter of the board's 4 MHz crystal
constexpr int kClockParts = 1536;
constexpr int kCpuParts = 125;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kTerminalClocks = 96; // how often the terminal catches up
// The terminal is switched on first: it has to have cleared its screen before the computer writes to it.
constexpr int kTerminalFirstFrames = 40;

constexpr std::size_t kKilobyte = 1024;
constexpr std::uint16_t kPorts = 0xE000;
constexpr std::uint16_t kPortsEnd = 0xE080;
constexpr std::uint16_t kRom = 0xF800;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kFixed = 0xFF00; // from here on the address isn't translated
constexpr std::uint16_t kTranslation = 0xFFF0;

// The ports that have something.
constexpr std::uint16_t kSerial = 0xE004;
constexpr std::uint16_t kDriveRegister = 0xE014;
constexpr std::uint16_t kDiskController = 0xE018;

class Mp09;

struct Link {
  Mp09* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<Link>;

class Mp09 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Mp09(const CoreCreateParams& params)
      : MachineBase("SWTPC 6809", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        rom_(required_firmware(params, "swtpc.sbug", kRomSize)), link_{this}, cpu_(link_), console_(controller_, params),
        acia_(std::stoi(params.sync_settings.get_string("baud"))), disks_(kClockHz, true),
        debug_(cpu_, cpu_clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram09"))) * kKilobyte);
    disks_.station().attach(bay_);
    add_power_buttons();

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(translation_domain_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_.station());
    offer<DiskInfo>(disks_.station());
    offer<DriveLight>(disks_.station());
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    console_.sample(input);
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not
    if (start_wait_ > 0) {
      --start_wait_;
    }
    while (frame_cycle_ < frame_cycles_) {
      if (start_wait_ > 0 || reset_held_) {
        run_cycle();
      } else {
        cpu_.step();
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override { console_.put_settings(settings); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mp09", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("translation", std::span(translation_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      disks_.sync_register(archive);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      acia_.sync_state(archive);
      disks_.station().sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    translation_.fill(0);
    console_.terminal().power_on();
    console_.keyboard().set_caps_lock(true); // SBUG and FLEX know only capitals
    acia_.power_on();
    start_wait_ = kTerminalFirstFrames;
    reset_line();
  }
  void reset_line() override {
    disks_.reset(clock_);
    cpu_.reset();
  }

  // One cycle of the processor.
  void run_cycle() {
    ++cpu_clock_;
    advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
    if (clock_ >= next_terminal_) {
      next_terminal_ += kTerminalClocks;
      console_.run_to(clock_, synth_, sound_time());
      acia_.run_to(clock_, &console_.terminal());
    }
  }

  // ---- the bus ----
  // The address on the bus. The translation's upper four bits are address bits 16 to 19, which no card here looks at.
  [[nodiscard]] std::uint16_t translated(std::uint16_t address) const {
    if (address >= kFixed) {
      return address;
    }
    const int page = ~translation_[address >> 12] & 0x0F;
    return static_cast<std::uint16_t>(page << 12 | (address & 0x0FFF));
  }
  [[nodiscard]] static bool is_port(std::uint16_t place) { return place >= kPorts && place < kPortsEnd; }

  [[nodiscard]] std::uint8_t read_bus(std::uint16_t address) {
    const std::uint16_t place = translated(address);
    if (is_port(place)) {
      if ((place & ~1) == kSerial) {
        return acia_.read(place & 1);
      }
      if (place == kDriveRegister) {
        return disks_.lines(clock_);
      }
      if ((place & ~3) == kDiskController) {
        return disks_.read(place & 3, clock_);
      }
      return 0xFF;
    }
    if (cpu_.data_cycle()) {
      debug_.ram_access(address, false);
    }
    return peek_place(place);
  }
  void write_bus(std::uint16_t address, std::uint8_t value) {
    const std::uint16_t place = translated(address);
    if (is_port(place)) {
      debug_.port_write(address, value);
      if ((place & ~1) == kSerial) {
        acia_.write(place & 1, value);
      } else if (place == kDriveRegister) {
        disks_.select(value, clock_);
      } else if ((place & ~3) == kDiskController) {
        disks_.write(place & 3, value, clock_);
      }
      return;
    }
    debug_.ram_access(address, true);
    if (place >= kTranslation) {
      translation_[place & 0x0F] = value;
    } else if (place < ram_.size()) {
      ram_[place] = value;
    }
  }

  [[nodiscard]] std::uint8_t peek_place(std::uint16_t place) const {
    if (place >= kRom) {
      return rom_[place - kRom];
    }
    return place < ram_.size() ? ram_[place] : std::uint8_t{0xFF};
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return peek_place(translated(address)); }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::uint16_t place = translated(address);
    if (place < ram_.size()) {
      ram_[place] = value;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  std::vector<std::uint8_t> rom_;
  Link link_;
  Cpu cpu_;
  H19Console console_;
  altair::AciaPort acia_;
  DiskCard disks_;
  SlotBay bay_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 16> translation_{};
  std::int64_t cpu_clock_ = 0;
  std::int64_t next_terminal_ = 0;
  int start_wait_ = 0;
  bool interrupt_entered_ = false;

  M6809Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain translation_domain_{"Address translation", std::span<std::uint8_t>(translation_)};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

std::uint8_t Link::read(std::uint16_t address) {
  machine_->run_cycle();
  return machine_->read_bus(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->run_cycle();
  machine_->write_bus(address, value);
}
void Link::instruction_start(std::uint16_t pc) {
  machine_->debug_.instruction(pc, std::exchange(machine_->interrupt_entered_, false));
}
void Link::interrupt_taken(std::uint16_t /*vector*/) { machine_->interrupt_entered_ = true; }

} // namespace

std::unique_ptr<emu::Core> create_mp09(const emu::CoreCreateParams& params) { return std::make_unique<Mp09>(params); }

} // namespace vitrine::cores::swtpc
