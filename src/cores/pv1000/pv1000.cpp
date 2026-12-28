// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/casio/pv1000.cpp (the map, the ports, the sticks' lines), copyright-holders
// Wilbert Pol

// Casio's PV-1000 of 1983: a Z80, 2K of RAM and one big chip, gate_array.h.
//
//   0000h  the cartridge, 8K, 16K or 32K; there is no ROM in the console
//   B800h  the picture's characters, 32 a row
//   BC00h  32 characters that the program draws
//
// The chip is at the ports F8h to FFh. While it draws a line it has the bus and the Z80 stands still, so the program
// runs in the last seventh of each line and between the pictures. See docs/pv1000.md.

#include "cores/pv1000/pv1000.h"

#include "cores/pv1000/gate_array.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using pv1000::GateArray;

constexpr int kClockHz = GateArray::kCrystalHz / GateArray::kTicksPerCycle;
constexpr int kFrameCycles = GateArray::kFrameTicks / GateArray::kTicksPerCycle + 1; // or one fewer
constexpr std::size_t kLargestCartridge = 0x8000;
constexpr std::uint16_t kRamBase = 0xB800;
constexpr std::size_t kRamSize = 0x800;
constexpr std::uint8_t kFloating = 0xFF;

// A line of the sticks reads two of each player's contacts: the first player's in bits 0 and 1, the second's in 2
// and 3.
constexpr int kLines = 4;
constexpr std::array<std::array<const char*, 2>, kLines> kContacts = {
    {{"Select", "Start"}, {"Down", "Right"}, {"Left", "Up"}, {"B1", "B2"}}};

class Console;

struct Link {
  Console* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Console final : public MachineBase {
  friend struct Link;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("PV-1000", kClockHz, kFrameCycles), cpu_(Link{this}), chip_(ram_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kLargestCartridge) {
                throw std::runtime_error("a PV-1000 cartridge has at most 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              cartridge_domain_.rebind(std::span(cartridge_));
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) {
               if (is_ram(address)) {
                 ram_[address % kRamSize] = value;
               }
             }) {
    chip_.read_pattern = [this](std::size_t address) { return cartridge_byte(address); };
    for (std::size_t line = 0; line < kContacts.size(); ++line) {
      for (std::size_t contact = 0; contact < 4; ++contact) {
        const std::string player = contact < 2 ? "P1 " : "P2 ";
        contacts_[line][contact] = controller_.add_button(player + kContacts[line][contact % 2], "Controllers");
      }
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override { return {GateArray::kCrystalHz, GateArray::kFrameTicks}; }

  // The crystal's ticks in a frame aren't a whole number of the Z80's cycles: what is over goes to the next.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (tick_ < GateArray::kFrameTicks) {
      if (!chip_.holds_bus(tick_)) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
      tick_ += GateArray::kTicksPerCycle;
      chip_.run_to(tick_);
      cpu_.FlagI = chip_.interrupt();
      sound_ticks_ -= GateArray::kTicksPerCycle;
      if (sound_ticks_ <= 0) {
        sound_ticks_ += GateArray::kSoundTicks;
        chip_.sound_tick(synth_, sound_time());
      }
    }
    tick_ -= GateArray::kFrameTicks;
    chip_.next_frame();
    return end_frame(flags, frame_cycle_);
  }

  // A dot is 48/35 as wide as it is high.
  [[nodiscard]] VideoView video() const override {
    return {chip_.pixels(),    GateArray::kWidth,           GateArray::kHeight,
            GateArray::kWidth, GateArray::kWidth * 96 / 35, GateArray::kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    chip_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pv1000", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("lines", std::span(lines_));
      archive.sync("chosen", chosen_);
      archive.sync("tick", tick_);
      archive.sync("sound_ticks", sound_ticks_);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    reset_line();
  }
  void reset_line() override {
    chip_.reset();
    chosen_ = 0;
    cpu_.ResetLine();
  }

  void sample(const InputFrame& input) {
    for (std::size_t line = 0; line < contacts_.size(); ++line) {
      unsigned held = 0;
      for (std::size_t contact = 0; contact < contacts_[line].size(); ++contact) {
        held |= input.pressed(contacts_[line][contact]) ? 1U << contact : 0U;
      }
      lines_[line] = static_cast<std::uint8_t>(held);
    }
  }

  // ---- memory ----
  [[nodiscard]] static bool is_ram(std::uint16_t address) {
    return address >= kRamBase && address < kRamBase + kRamSize;
  }
  [[nodiscard]] std::uint8_t cartridge_byte(std::size_t address) const {
    return cartridge_.empty() ? kFloating : cartridge_[address % cartridge_.size()];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kLargestCartridge) {
      return cartridge_byte(address);
    }
    return is_ram(address) ? ram_[address % kRamSize] : kFloating;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
      ram_[address % kRamSize] = value;
    }
  }

  // ---- ports ----
  // Only two can be read, with the top bit high.
  std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kTopBit = 0x80;
    constexpr std::uint8_t kSecondPlayer = 0x0C;
    if (port != 0xFC && port != 0xFD) {
      return kFloating;
    }
    polled_ = true;
    unsigned contacts = 0;
    for (std::size_t line = 0; line < lines_.size(); ++line) {
      contacts |= ((chosen_ >> line) & 1U) != 0 ? lines_[line] : 0U;
    }
    if (port == 0xFC) {
      return static_cast<std::uint8_t>(kTopBit | (contacts & kSecondPlayer) | chip_.requests());
    }
    chip_.take_scan_request();
    return static_cast<std::uint8_t>(kTopBit | contacts);
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port < 0xF8) {
      return;
    }
    if (port == 0xFD) {
      chosen_ = value;
    }
    chip_.write(port & 7, value);
  }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> cartridge_; // empty without one
  Cpu cpu_;
  GateArray chip_;
  std::array<std::array<std::size_t, 4>, kLines> contacts_{};
  std::array<std::uint8_t, kLines> lines_{};
  std::uint8_t chosen_ = 0; // the lines that are read
  int tick_ = 0;            // the crystal's, since the frame began
  int sound_ticks_ = GateArray::kSoundTicks;
  ImageSlot cartridge_slot_;
  SlotBay bay_;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (Console::is_ram(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class Pv1000Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "pv1000",
        "",
        "PV-1000",
        "Casio PV-1000",
        "Vitrine contributors",
        "Casio's console of 1983, sold in Japan for a few weeks, with games by Konami and Namco.",
        "Casio",
        1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "NEC D65010G031", "NEC D65010G031, three square waves", "2K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const int player : {1, 2}) {
      const std::string name = "P" + std::to_string(player) + " ";
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (const std::string way : {"Up", "Down", "Left", "Right"}) {
        bindings[name + way] = pad + way + ", " + pad + "LStick" + way;
      }
      bindings[name + "B1"] = pad + "A, " + pad + "X";
      bindings[name + "B2"] = pad + "B, " + pad + "Y";
      bindings[name + "Start"] = pad + "Start";
      bindings[name + "Select"] = pad + "Back";
    }
    for (const auto& [control, key] :
         {std::pair{"P1 Up", "Up"}, std::pair{"P1 Down", "Down"}, std::pair{"P1 Left", "Left"},
          std::pair{"P1 Right", "Right"}, std::pair{"P1 B1", "Z"}, std::pair{"P1 B2", "X"},
          std::pair{"P1 Start", "Return"}, std::pair{"P1 Select", "Backspace"}}) {
      bindings[control] = std::string(key) + ", " + bindings[control];
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& pv1000_factory() {
  static const Pv1000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
