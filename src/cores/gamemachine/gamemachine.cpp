// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// VTech's Game Machine of 1978, sold by Waddingtons as "2001: The Game Machine", a console with a display of its own
// and four games and a calculator in its chip; and the hand-held 4 in 1 that followed. Each is a Mostek MK3870: an F8
// with 2K of ROM, 64 bytes of memory, a timer and four ports.
//
//   port 0  digits 5 to 12
//   port 1  bits 4-7 digits 1 to 4; bits 2 and 3 the keys, which are wired to the digits' lines
//   port 4  the sound (voice.h); on the hand-held one bit 0 is the loudspeaker, and bits 4-7 the lamps
//   port 5  the segments, a at the top
//   ports 6 and 7  the chip's timer
//
// Follows MAME's driver (src/mame/vtech/gm.cpp, BSD-3-Clause, hap; thanks to Sean Riddle). See docs/gamemachine.md.

#include "cores/gamemachine/gamemachine.h"

#include "cores/gamemachine/games.h"
#include "cores/gamemachine/voice.h"
#include "cores/handhelds/handheld.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/f8_debug.h"
#include "devices/cpu/f8/f8.h"
#include "devices/io/mk3870_timer/mk3870_timer.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using gamemachine::Machine;
using gamemachine::Voice;

constexpr std::size_t kRomSize = 0x800;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const Machine* machine : gamemachine::machines()) {
    all.push_back(&machine->game);
  }
  return all;
}
[[nodiscard]] std::string firmware_name(const Machine& machine) {
  return "gamemachine." + std::string(machine.game.id);
}

[[nodiscard]] constexpr std::uint8_t reversed(std::uint8_t value) {
  int out = 0;
  for (int bit = 0; bit < 8; ++bit) {
    out |= ((value >> bit) & 1) << (7 - bit);
  }
  return static_cast<std::uint8_t>(out);
}

class GameMachine;
struct Link {
  GameMachine* machine_;
  std::uint8_t read(std::uint16_t address);
  // The chip has no memory that a program can write to but its registers.
  void write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  std::uint16_t interrupt_vector();
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::F8<Link>;

class GameMachine final : public handhelds::HandheldMachine {
  friend struct Link;

public:
  GameMachine(const Machine& machine, const CoreCreateParams& params)
      : HandheldMachine(machine.game, params.message), machine_(machine), link_{this}, cpu_(link_),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, clock_),
        bus_([this](std::uint16_t address) { return peek(address); }, [](std::uint16_t, std::uint8_t) {}) {
    const auto rom = params.firmware ? params.firmware(firmware_name(machine)) : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error(std::string(machine.game.name) + " needs its firmware: the chip's program (" +
                               machine.label + ")");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    add_domain(scratchpad_domain_);
    add_domain(bus_);
    add_domain(display_domain());
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    while (frame_cycle_ < frame_cycles_) {
      const int clocks = reset_held_ ? Voice::kStepClocks : cpu_.step();
      pass(clocks);
      timer_.run_to(clock_ + spare_);
      cpu_.set_interrupt(timer_.interrupt());
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    archive.section("gamemachine", 1, [&] {
      archive.sync_array("ports", std::span(ports_));
      archive.sync("speaker", speaker_on_);
      archive.sync("spare", spare_);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      voice_.sync_state(archive);
    });
  }

private:
  // Lets an instruction's clocks go by, and with them the timer of the sound.
  void pass(int clocks) {
    if (!machine_.table_top) {
      advance_clock(clocks);
      return;
    }
    spare_ += clocks;
    for (; spare_ >= Voice::kStepClocks; spare_ -= Voice::kStepClocks) {
      const bool on = voice_.step();
      if (on != speaker_on_) {
        speaker_on_ = on;
        show();
      }
      advance_clock(Voice::kStepClocks);
    }
  }

  void show() {
    handhelds::Game::Outputs outputs;
    const std::uint32_t digits = (std::uint32_t{ports_[0]} << 4) | (ports_[1] >> 4);
    outputs.grids = digits;
    if (!machine_.table_top) {
      const auto lamp = [this](int bit) { return (std::uint32_t{ports_[2]} >> bit) & 1; };
      outputs.grids |= (lamp(5) | (lamp(4) << 1) | (lamp(6) << 2) | (lamp(7) << 3)) << gamemachine::kDigits;
    }
    outputs.segments = reversed(ports_[3]) | (1u << gamemachine::kLampSegment);
    outputs.asked = digits;
    outputs.speaker = speaker_on_ ? handhelds::Game::kSpeakerFull : 0;
    put(outputs);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return rom_[address % rom_.size()]; }

  [[nodiscard]] std::int64_t access_time() const { return clock_ + spare_ + cpu_.elapsed(); }
  std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0:
      return ports_[0];
    case 1:
      return static_cast<std::uint8_t>(ports_[1] | (answer() << 2));
    case 4:
      return ports_[2];
    case 5:
      return ports_[3];
    case 6:
      return devices::Mk3870Timer::read_control();
    case 7:
      return timer_.read_timer(access_time());
    default:
      return 0;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port) {
    case 0:
    case 1:
      ports_[port] = value;
      show();
      break;
    case 4:
      ports_[2] = value;
      if (machine_.table_top) {
        voice_.set_port(value);
      } else {
        speaker_on_ = (value & 1) != 0;
        show();
      }
      break;
    case 5:
      ports_[3] = value;
      show();
      break;
    case 6:
      timer_.write_control(value, access_time());
      break;
    case 7:
      timer_.write_timer(value, access_time());
      break;
    default:
      break;
    }
  }

  void power_on() override {
    cpu_.scratchpad.fill(0);
    reset_line();
  }
  void reset_line() override {
    ports_ = {};
    speaker_on_ = false;
    voice_.set_port(0);
    timer_.reset();
    restart_handheld();
    cpu_.reset();
  }

  const Machine& machine_;
  Link link_;
  Cpu cpu_;
  devices::Mk3870Timer timer_;
  Voice voice_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 4> ports_{}; // what was written to ports 0, 1, 4 and 5
  bool speaker_on_ = false;
  int spare_ = 0; // clocks that the sound hasn't had yet

  F8Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain scratchpad_domain_{"Scratchpad", std::span(cpu_.scratchpad)};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint16_t Link::interrupt_vector() { return machine_->timer_.acknowledge(); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class GameMachineFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"gamemachine",
                                "",
                                "The Game Machine",
                                "VTech Game Machine",
                                "Vitrine contributors",
                                "Four games and a calculator with a display of their own: the table-top console that "
                                "Waddingtons sold as 2001, and the hand-held 4 in 1.",
                                "VTech",
                                1978};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"gamemach", "Mostek MK3870 (F8), 2.1 MHz", "12 fluorescent digits", "555 timer, one voice", "64 bytes",
         "built in"},
        {"v4in1eg", "Mostek MK3870 (F8), 2.2 MHz", "12 LED digits and 4 LEDs", "1-bit", "64 bytes", "built in"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "gamemach");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Machine* machine : gamemachine::machines()) {
        FirmwareRequirement needed;
        needed.id = firmware_name(*machine);
        needed.description = std::string(machine->game.name) + ": program";
        needed.required = machine->table_top; // the one that the start screen offers first
        needed.known_dumps.push_back({machine->sha1, kRomSize, machine->label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return handhelds::handheld_bindings(tables());
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    for (const Machine* machine : gamemachine::machines()) {
      if (machine->game.id == model) {
        return std::make_unique<GameMachine>(*machine, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& gamemachine_factory() {
  static const GameMachineFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
