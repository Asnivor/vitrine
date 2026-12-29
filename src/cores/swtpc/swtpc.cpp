// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:68bit
// Derived from: MAME @ db241df3f0
//               src/mame/swtpc/swtpc.cpp and src/devices/bus/ss50/dc5.cpp (where the cards are in the memory, and
// the disk card's control register) Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026
// Vitrine contributors

// Southwest Technical Products' 6800 Computer System of 1975: a 6800 at 0.92 MHz on a bus of fifty lines, with eight
// smaller places for cards of ports. It has no panel: a monitor in ROM talks to a terminal.
//
//   0000-7FFF  RAM, as much as is fitted
//   8000-801F  the eight port cards, four addresses each (again and again up to 8FFF, where A5 is low)
//              8004  MP-S: an ACIA, the terminal
//              8014  the disk card's drive register; 8018 its controller
//   A000-DFFF  RAM (the monitor's own is at A000)
//   E000-FFFF  the monitor's 1K, again and again
// See docs/swtpc.md.

#include "cores/swtpc/swtpc.h"

#include "cores/altair/acia_port.h"
#include "cores/shared/bit_serial_line.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/swtpc/disk_card.h"
#include "cores/swtpc/mp09.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/mc6821/pia6821.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// The machine's clock is the terminal's crystal, of which the processor's 921.6 kHz is 3 parts in 40.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 921'600; // half of the baud rate crystal's 1.8432 MHz
constexpr int kClockParts = 40;
constexpr int kCpuParts = 3;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kTerminalClocks = 96; // how often the terminal catches up
// The terminal is switched on first: it has to have cleared its screen before the computer writes to it.
constexpr int kTerminalFirstFrames = 40;

constexpr std::size_t kKilobyte = 1024;
constexpr std::uint16_t kPorts = 0x8000;
constexpr std::uint16_t kHighRam = 0xA000;
constexpr std::size_t kHighRamSize = 0x4000;
constexpr std::uint16_t kRom = 0xE000;
constexpr std::size_t kRomSize = 0x400;
constexpr std::size_t kSbugSize = 0x800; // the 6809's

// The places for port cards.
constexpr int kSerialCard = 1;
// The MP-C card, which MIKBUG wants in the serial card's place: a 6820 whose pins are the line itself, and a counter
// of the baud rate's clock that gives the program its bit times.
constexpr std::uint8_t kLineOut = 0x01;      // port A: to the terminal
constexpr std::uint8_t kLineIn = 0x80;       // port A: from it
constexpr std::uint8_t kCounterReset = 0x01; // port B, out
constexpr std::uint8_t kCounterSlow = 0x04;  // port B, out: the counter's next stage
constexpr std::uint8_t kCounterBit = 0x80;   // port B, in; bit 6 is the stop bits' jumper, at one
constexpr int kMikbugBaud = 300;
constexpr int kCounterHz = 16 * kMikbugBaud; // the MC14411's line for 300 baud
constexpr int kDriveRegister = 5;
constexpr int kDiskController = 6;

class Swtpc final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<Swtpc>;
  friend Cpu;

public:
  explicit Swtpc(const CoreCreateParams& params)
      : MachineBase("SWTPC 6800", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        mikbug_(params.sync_settings.get_string("model") == "mikbug"),
        rom_(required_firmware(params, mikbug_ ? "swtpc.mikbug" : "swtpc.swtbug", kRomSize)), cpu_(*this),
        console_(controller_, params), acia_(std::stoi(params.sync_settings.get_string("baud"))), disks_(kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * kKilobyte);
    disks_.station().attach(bay_);
    add_power_buttons();

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(high_ram_domain_);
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
      cpu_clock_ += start_wait_ > 0 || reset_held_ ? 1 : cpu_.step();
      advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
      if (clock_ >= next_terminal_) {
        run_devices();
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override { console_.put_settings(settings); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("swtpc", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("high_ram", std::span(high_ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      disks_.sync_register(archive);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      acia_.sync_state(archive);
      archive.section("mpc", 1, [&] {
        pia_.sync_state(archive);
        line_.sync_state(archive);
        archive.sync("counter_start", counter_start_);
      });
      disks_.station().sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    high_ram_.fill(0);
    console_.terminal().power_on();
    console_.keyboard().set_caps_lock(true); // SWTBUG and FLEX know only capitals
    acia_.power_on();
    line_.power_on();
    cpu_.power_on();
    start_wait_ = kTerminalFirstFrames;
    reset_line();
  }
  void reset_line() override {
    disks_.reset(clock_);
    pia_.reset();
    counter_start_ = clock_;
    set_line();
    cpu_.reset();
  }

  void run_devices() {
    next_terminal_ += kTerminalClocks;
    console_.run_to(clock_, synth_, sound_time());
    if (mikbug_) {
      line_.run_to(clock_, &console_.terminal());
    } else {
      acia_.run_to(clock_, &console_.terminal());
    }
  }

  // ---- the MP-C card ----
  // The pins after a write: the line out, and with CB2 low what arrives is passed back out with it (MIKBUG's echo).
  void set_line() {
    pia_.update_a();
    line_.set_output((pia_.a.out_sink & kLineOut) != 0, !pia_.cb2(), clock_, &console_.terminal());
  }
  // The counter's stage that the program watches counts the baud clock from when its reset was let go.
  [[nodiscard]] std::uint8_t read_mpc(int reg) {
    const std::uint8_t out_b = static_cast<std::uint8_t>(~(~pia_.b.output & pia_.b.direction));
    bool counted = false;
    if ((out_b & kCounterReset) == 0) {
      const std::int64_t count = clock_ * kCounterHz / kClockHz - counter_start_ * kCounterHz / kClockHz;
      counted = (count >> ((out_b & kCounterSlow) != 0 ? 4 : 3) & 1) != 0;
    }
    const auto pins_b = static_cast<std::uint8_t>(0x3F | (counted ? kCounterBit : 0));
    pia_.b.in_sink = pins_b;
    pia_.b.in_source = pins_b;
    pia_.a.in_sink = static_cast<std::uint8_t>(0x7F | (line_.input(clock_) ? kLineIn : 0));
    return pia_.read(reg, clock_);
  }
  void write_mpc(int reg, std::uint8_t value) {
    const std::uint8_t before = static_cast<std::uint8_t>(~(~pia_.b.output & pia_.b.direction));
    pia_.write(reg, value, clock_);
    const std::uint8_t after = static_cast<std::uint8_t>(~(~pia_.b.output & pia_.b.direction));
    if ((before & kCounterReset) != 0 && (after & kCounterReset) == 0) {
      counter_start_ = clock_;
    }
    set_line();
  }

  // ---- the processor's bus ----
  // Which card's place an address is in, or -1.
  [[nodiscard]] static int card(std::uint16_t address) {
    constexpr std::uint16_t kSecondBoard = 0x20;
    return (address & 0xF000) == kPorts && (address & kSecondBoard) == 0 ? address >> 2 & 7 : -1;
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    switch (card(address)) {
    case kSerialCard:
      return mikbug_ ? read_mpc(address & 3) : acia_.read(address & 1);
    case kDriveRegister:
      return disks_.lines(clock_);
    case kDiskController:
      return disks_.read(address & 3, clock_);
    default:
      break;
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    switch (card(address)) {
    case kSerialCard:
      debug_.port_write(address, value);
      if (mikbug_) {
        write_mpc(address & 3, value);
      } else {
        acia_.write(address & 1, value);
      }
      return;
    case kDriveRegister:
      debug_.port_write(address, value);
      disks_.select(value, clock_);
      return;
    case kDiskController:
      debug_.port_write(address, value);
      disks_.write(address & 3, value, clock_);
      return;
    default:
      break;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t) { debug_.interrupt(); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRom) {
      return rom_[(address - kRom) % kRomSize];
    }
    return address >= kHighRam ? high_ram_[address - kHighRam] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kHighRam && address < kRom) {
      high_ram_[address - kHighRam] = value;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  const bool mikbug_;
  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  H19Console console_;
  altair::AciaPort acia_;
  devices::Pia6821 pia_;
  BitSerialLine line_{kClockHz, kMikbugBaud};
  std::int64_t counter_start_ = 0;
  swtpc::DiskCard disks_;
  SlotBay bay_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kHighRamSize> high_ram_{};
  std::int64_t cpu_clock_ = 0;
  std::int64_t next_terminal_ = 0;
  int start_wait_ = 0;

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain high_ram_domain_{"RAM at A000", std::span<std::uint8_t>(high_ram_)};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

class SwtpcFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    std::vector<MachinePreset> presets = model_presets(sync_schema(), "model", "SWTPC 6800, ");
    presets.back().label = "SWTPC 6809";
    presets.back().description = "The SWTPC 6809.";
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"swtpc",
                                "",
                                "SWTPC 6800",
                                "SWTPC 6800",
                                "68bit, Vitrine contributors",
                                "Southwest Technical Products' 6800 kit of 1975, and its 6809 successor. They are used "
                                "through a terminal, have a monitor in ROM, and run FLEX from 5.25-inch disks.",
                                "Southwest Technical Products",
                                1975};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"swtbug", "Motorola 6800, 0.92 MHz", "a serial terminal (Heath H19), 80x24 characters",
         "the terminal's beeper", "16K to 32K, and 16K above", "5.25\" floppy disks (FLEX)"},
        {"mikbug", "Motorola 6800, 0.92 MHz", "a serial terminal (Heath H19) at 300 baud, 80x24 characters",
         "the terminal's beeper", "16K to 32K, and 16K above", "none that MIKBUG knows: programs are keyed in"},
        {"mp09", "Motorola 6809, 1 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper",
         "32K to 56K", "5.25\" floppy disks (FLEX 9)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The 6800 with SWTBUG and the MP-S serial card, or with Motorola's MIKBUG of the first kits and the "
          "MP-C card. Or the 6809 of 1979 with SBUG, which runs FLEX 9.",
          "swtbug", {{"swtbug", "SWTBUG"}, {"mikbug", "MIKBUG"}, {"mp09", "6809"}});
      schema
          .add_enum("ram", "Memory", "The RAM below the port cards. FLEX and the monitor have 16K more above them.",
                    "32", {{"16", "16K"}, {"24", "24K"}, {"32", "32K"}})
          .for_models({"swtbug", "mikbug"});
      schema
          .add_enum("ram09", "Memory", "The RAM. FLEX 9 and the monitor use the top 8K of it.", "56",
                    {{"32", "32K"}, {"48", "48K"}, {"56", "56K"}})
          .for_models({"mp09"});
      H19Console::add_sync_settings(schema);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      H19Console::add_settings(schema);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      H19Console::add_firmware(list);
      list.push_back({"swtpc.swtbug",
                      "SWTPC 6800: SWTBUG monitor",
                      true,
                      {{"089b2d2a56ce9526c3e78ce5d49ce368b9eabc0c", kRomSize, "SWTBUG 1.00"}}});
      list.push_back({"swtpc.mikbug",
                      "SWTPC 6800: MIKBUG monitor",
                      false,
                      {{"5ad585218f9c9c70f38b3c74e3ed5dfe0357621c", kRomSize, "MIKBUG 1.0"}}});
      list.push_back({"swtpc.sbug",
                      "SWTPC 6809: SBUG monitor",
                      false,
                      {{"de547b77653951c7424a069520d52c5b0432e98d", kSbugSize, "SBUG 1.8"},
                       {"da52ce76ac8b848d6c9580bd5ada4864eeb21e58", kSbugSize, "SBUG 1.9"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == "mp09") {
      return swtpc::create_mp09(params);
    }
    return std::make_unique<Swtpc>(params);
  }
};

} // namespace

const emu::CoreFactory& swtpc_factory() {
  static const SwtpcFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
