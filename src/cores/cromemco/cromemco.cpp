// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/cromemco/mcb216.cpp (BSD-3-Clause, Robbbert), for the memory maps and the ports
// Modifications: written anew as a machine of Vitrine's

// Cromemco's Single Card Computers: the CB-308 (1977) and the MCB-216 (1979), S-100 cards that are whole computers by
// themselves: a Z80 at 4 MHz, sockets for ROMs, a kilobyte of RAM, and a TMS5501 for the serial line, the timers and
// the parallel port. Their ROMs are a monitor and Cromemco's Control BASIC; they talk to a terminal.
//
//   MCB-216:  0000-0FFF the ROMs (Control BASIC and the monitor), 2000 upwards RAM
//   CB-308:   E000-EFFF the ROMs (the monitor, with the BASIC from E400), 0000-1FFF RAM; a reset starts at E000
//
//   00  read: the status (bit 7 and 4: ready to send; bit 6 and 3: a character has come); written: the baud rate
//   01  the serial line's data
//   02-09  the TMS5501's command, interrupt mask, parallel port and timers: not there
//
// See docs/cromemco.md.

#include "cores/cromemco/cromemco.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

class Cromemco;

namespace {

using namespace vitrine::emu;

// The machine's clock is the terminal's crystal, of which the processor's 4 MHz is 125 parts in 384.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 4'000'000;
constexpr int kClockParts = 384;
constexpr int kCpuParts = 125;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kTerminalClocks = 96;      // how often the terminal catches up
constexpr int kTerminalFirstFrames = 40; // it is switched on first, and has cleared its screen by then

constexpr std::size_t kRomSpace = 0x1000;
constexpr std::uint16_t kOldRom = 0xE000; // the CB-308's
constexpr std::uint8_t kSendReady = 0x90, kReceived = 0x48;
constexpr std::int64_t kCharacterClocks = kClockHz / 960; // 9600 baud

struct Link {
  Cromemco* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

[[nodiscard]] bool is_old(const SettingsValues& sync) { return sync.get_string("model") == "cb308"; }

// The ROMs in their sockets, one after another.
std::vector<std::uint8_t> load_roms(const CoreCreateParams& params) {
  const bool old = is_old(params.sync_settings);
  std::vector<std::uint8_t> roms;
  if (old) {
    for (const char* id : {"cromemco.cb308r0", "cromemco.cb308r1", "cromemco.cb308r2", "cromemco.cb308r3"}) {
      const auto rom = required_firmware(params, id, 0x400);
      roms.insert(roms.end(), rom.begin(), rom.end());
    }
  } else {
    for (const char* id : {"cromemco.mcb216r0", "cromemco.mcb216r1"}) {
      const auto rom = required_firmware(params, id, 0x800);
      roms.insert(roms.end(), rom.begin(), rom.end());
    }
  }
  return roms;
}

} // namespace

class Cromemco final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::Z80<Link>;
  friend Link;

public:
  explicit Cromemco(const CoreCreateParams& params)
      : MachineBase(is_old(params.sync_settings) ? "CB-308" : "MCB-216", kClockHz,
                    H19Console::frame_clocks(params.sync_settings)),
        old_(is_old(params.sync_settings)), roms_(load_roms(params)), link_{this}, cpu_(link_),
        console_(controller_, params), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    add_power_buttons();
    add_domain(ram_domain_);
    add_domain(bus_);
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
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not
    if (start_wait_ > 0) {
      --start_wait_;
    }
    while (frame_cycle_ < frame_cycles_) {
      if (start_wait_ == 0 && !reset_held_) {
        cpu_.ExecuteOne();
      }
      ++cpu_clock_;
      advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
      if (clock_ >= next_terminal_) {
        next_terminal_ += kTerminalClocks;
        console_.run_to(clock_, synth_, sound_time());
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override { console_.put_settings(settings); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cromemco", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      archive.sync("starting", starting_);
      archive.sync("received", received_);
      archive.sync("have_received", have_received_);
      archive.sync("next_received", next_received_);
      archive.sync("next_sent", next_sent_);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    console_.terminal().power_on();
    console_.keyboard().set_caps_lock(true); // the monitor and Control BASIC know only capitals
    cpu_.Reset();
    start_wait_ = kTerminalFirstFrames;
    reset_line();
  }
  void reset_line() override {
    have_received_ = false;
    starting_ = old_;
    cpu_.ResetLine();
  }

  // ---- memory ----
  [[nodiscard]] bool in_rom(std::uint16_t address) const {
    return old_ ? address >= kOldRom && address < kOldRom + kRomSpace : address < kRomSpace;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return in_rom(address) ? roms_[address % kRomSpace] : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!in_rom(address)) {
      ram_[address] = value;
    }
  }
  // The CB-308's card starts its ROMs wherever they are put: after a reset the processor is given a jump to them.
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    constexpr std::array<std::uint8_t, 3> kJump = {0xC3, static_cast<std::uint8_t>(kOldRom & 0xFF),
                                                   static_cast<std::uint8_t>(kOldRom >> 8)};
    if (starting_) {
      if (address < kJump.size()) {
        return kJump[address];
      }
      starting_ = false;
    }
    return peek(address);
  }

  // ---- the TMS5501, as far as the terminal needs it ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    switch (port & 0xFF) {
    case 0x00: {
      std::uint8_t value = 0;
      if (!have_received_ && clock_ >= next_received_ && console_.terminal().take_sent(value)) {
        received_ = value;
        have_received_ = true;
        next_received_ = clock_ + kCharacterClocks;
      }
      return static_cast<std::uint8_t>((clock_ >= next_sent_ ? kSendReady : 0) | (have_received_ ? kReceived : 0));
    }
    case 0x01:
      have_received_ = false;
      return received_;
    default:
      return 0;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if ((port & 0xFF) == 0x01) {
      console_.terminal().receive(static_cast<std::uint8_t>(value & 0x7F));
      next_sent_ = clock_ + kCharacterClocks;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  const bool old_;
  std::vector<std::uint8_t> roms_;
  std::array<std::uint8_t, 0x10000> ram_{};
  Link link_;
  Cpu cpu_;
  H19Console console_;
  SlotBay bay_;

  std::int64_t cpu_clock_ = 0;
  std::int64_t next_terminal_ = 0;
  int start_wait_ = 0;
  bool starting_ = false;
  std::uint8_t received_ = 0;
  bool have_received_ = false;
  std::int64_t next_received_ = 0;
  std::int64_t next_sent_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

namespace {

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }

class CromemcoFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Cromemco ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cromemco",
                                "",
                                "Cromemco Single Card Computer",
                                "Cromemco SCC",
                                "Robbbert, Vitrine contributors",
                                "Cromemco's computers on one S-100 card: a Z80, a monitor and Control BASIC in ROM, "
                                "on a terminal.",
                                "Cromemco",
                                1979};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"mcb216", "Zilog Z80, 4 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper",
         "RAM from 2000 upwards", "none: Control BASIC and the monitor in ROM"},
        {"cb308", "Zilog Z80, 4 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper",
         "RAM below the ROMs at E000", "none: the monitor and Control BASIC in ROM"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "mcb216", {{"mcb216", "MCB-216"}, {"cb308", "CB-308"}});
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
      const auto rom = [&list](const char* id, const char* what, bool needed, const char* sha, std::size_t size) {
        list.push_back({id, what, needed, {{sha, size, what}}});
      };
      rom("cromemco.mcb216r0", "MCB-216: first ROM", true, "9fb8fdbcb8d31bd3304a0b3339c7f423188e9d37", 0x800);
      rom("cromemco.mcb216r1", "MCB-216: second ROM", true, "3eadd4a5d65726f767742deb4b51a97df813f37d", 0x800);
      rom("cromemco.cb308r0", "CB-308: first ROM", false, "3071e2ab7fc6b2ca889e4fb5cf7cc9ee8fbe53d3", 0x400);
      rom("cromemco.cb308r1", "CB-308: second ROM", false, "84665dfc797c9f51bb659291b18399986ed846fb", 0x400);
      rom("cromemco.cb308r2", "CB-308: third ROM", false, "efe36a712e2a038ee804e556c5ebe05443cf798e", 0x400);
      rom("cromemco.cb308r3", "CB-308: fourth ROM", false, "a7c14458f8636d860ae25b10387fa6f7f2ef6ef9", 0x400);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Cromemco>(params);
  }
};

} // namespace

const emu::CoreFactory& cromemco_factory() {
  static const CromemcoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
