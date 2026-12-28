// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:David Viens
// Derived from: MAME @ db241df3f0 src/mame/unisonic/unichamp.cpp (the memory map, the buttons and the clocks)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Unisonic's Champion 2711 of 1978, a console for card games: the only one built from General Instrument's Gimini 8950
// set. A CP1610, whose next console was the Intellivision, and the AY-3-8800 for the picture, the tone and the clocks.
//
//   0000h  RAM, 256 bytes, which the AY-3-8800 reads as the picture
//   0800h  the console's program, 2K words
//   1000h  cartridge, 2K words
//
// The players have a Yes and a No button each, which the CPU asks for with BEXT, and a third that resets the console.
// See docs/champion2711.md.

#include "cores/champion2711/champion2711.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cp1610_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/cp1610/cp1610.h"
#include "devices/video/ay38800/ay38800.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::Ay38800;

constexpr int kClockHz = 3'579'545;
constexpr int kCpuTicks = 4; // to a cycle

constexpr std::uint16_t kAddressMask = 0x1FFF; // the upper three lines go nowhere
constexpr std::uint16_t kProgram = 0x0800;
constexpr std::uint16_t kCartridge = 0x1000;
constexpr std::size_t kRomWords = 0x800;
constexpr std::size_t kRomSize = 2 * kRomWords;

constexpr std::string_view kProgramRom = "champion2711.exec";
constexpr std::string_view kCharacterRom = "champion2711.charset";

// The width of 190 dots of 3.58 MHz on a set, in lines.
constexpr int kVirtualWidth = 326;

constexpr std::size_t kButtons = 4;
// In the order of the CPU's four lines, EBCA0 to EBCA3.
constexpr std::array<const char*, kButtons> kButtonNames = {"P1 Yes", "P1 No", "P2 Yes", "P2 No"};

using Rom = std::array<std::uint16_t, kRomWords>;

// The ROMs' words, upper byte first.
void load_words(std::span<const std::uint8_t> bytes, Rom& rom) {
  rom.fill(0xFFFF);
  for (std::size_t word = 0; word < bytes.size() / 2; ++word) {
    rom[word] = static_cast<std::uint16_t>((bytes[2 * word] << 8) | bytes[2 * word + 1]);
  }
}

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kRomSize || image.size() % 2 != 0) {
    throw std::runtime_error("This isn't a cartridge for the Champion 2711: they hold 4K bytes at most.");
  }
}

class Champion2711;
struct Link {
  Champion2711* machine_;
  void instruction_start(std::uint16_t pc, bool interrupt);
  std::uint16_t fetch(std::uint16_t address);
  std::uint16_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint16_t value);
  bool external_branch(int lines);
  [[nodiscard]] std::uint16_t start_address() const { return kProgram; }
  [[nodiscard]] bool interrupt_request() const { return false; }
  [[nodiscard]] std::uint16_t interrupt_address() const { return kProgram; }
  void terminate_interrupt() {}
};
using Cpu = devices::Cp1610<Link>;

class Champion2711 final : public MachineBase {
  friend struct Link;

public:
  explicit Champion2711(const CoreCreateParams& params)
      : MachineBase("Champion 2711", kClockHz, Ay38800::kFrameClocks), link_{this}, cpu_(link_), chip_(characters_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              load_words(image, cartridge_);
              if (!restored) {
                power_on();
              }
            }),
        debug_(cpu_, cpu_cycles_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint16_t value) { poke(address, value); }) {
    std::array<std::uint8_t, kRomSize> program{};
    load_firmware(params, kProgramRom, program);
    load_words(program, program_);
    load_firmware(params, kCharacterRom, characters_);
    cartridge_.fill(0xFFFF);
    for (std::size_t button = 0; button < kButtons; ++button) {
      buttons_[button] = controller_.add_button(kButtonNames[button], button < kButtons / 2 ? "Player 1" : "Player 2");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  // The processor's 68 lines come first, and then the picture that they made.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    for (std::size_t button = 0; button < kButtons; ++button) {
      held_[button] = input.pressed(buttons_[button]);
    }
    chip_.begin_field();
    // It gives the RAM back where an instruction lets it
    while (frame_cycle_ < Ay38800::kProcessorClocks ||
           (frame_cycle_ < frame_cycles_ && !cpu_.interruptible() && !cpu_.Halted && !reset_held_)) {
      const int cycles = reset_held_ ? 1 : cpu_.step();
      cpu_cycles_ += cycles;
      run_sound_to(frame_cycle_ + cycles * kCpuTicks);
      advance_clock(cycles * kCpuTicks);
    }
    chip_.draw(ram_);
    run_sound_to(frame_cycles_);
    advance_clock(frame_cycles_ - frame_cycle_);
    next_sound_ -= frame_cycles_;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {chip_.pixels(), Ay38800::kWidth, Ay38800::kHeight, Ay38800::kWidth, kVirtualWidth, Ay38800::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kPerPercent = 100;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kPerPercent;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("champion2711", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_cycles", cpu_cycles_);
      archive.sync("next_sound", next_sound_);
      archive.sync("level", level_);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
    });
  }

private:
  static void load_firmware(const CoreCreateParams& params, std::string_view id, std::span<std::uint8_t> into) {
    const auto data = params.firmware ? params.firmware(std::string(id)) : std::nullopt;
    if (!data || data->size() != into.size()) {
      throw std::runtime_error("The Champion 2711 needs its firmware (" + std::string(id) +
                               "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), into.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cpu_.power_on();
  }
  void reset_line() override { cpu_.reset(); }

  // ---- memory ----
  [[nodiscard]] std::uint16_t peek(std::uint16_t address) const {
    const auto at = static_cast<std::uint16_t>(address & kAddressMask);
    if (at < ram_.size()) {
      return ram_[at];
    }
    if (at >= kProgram && at < kProgram + kRomWords) {
      return program_[at - kProgram];
    }
    if (at >= kCartridge && at < kCartridge + kRomWords) {
      return cartridge_[at - kCartridge];
    }
    return at < kProgram ? 0 : 0xFFFF;
  }
  void poke(std::uint16_t address, std::uint16_t value) {
    const auto at = static_cast<std::uint16_t>(address & kAddressMask);
    if (at < ram_.size()) {
      ram_[at] = static_cast<std::uint8_t>(value & 0xFF);
    }
  }

  // ---- the buttons ----
  [[nodiscard]] bool asked_for(int lines) {
    polled_ = true;
    for (std::size_t button = 0; button < kButtons; ++button) {
      if (held_[button] && ((lines >> button) & 1) != 0) {
        return true;
      }
    }
    return false;
  }

  // ---- sound ----
  void run_sound_to(int frame_cycle) {
    while (next_sound_ < frame_cycle) {
      const int level = chip_.step_sound(ram_) ? amplitude_ : 0;
      if (level != level_) {
        synth_.add_delta(static_cast<std::uint32_t>(next_sound_), level - level_, level - level_);
        level_ = level;
      }
      next_sound_ += Ay38800::kSoundClocks;
    }
  }

  std::array<std::uint8_t, Ay38800::kRamSize> ram_{};
  std::array<std::uint8_t, Ay38800::kCharactersSize> characters_{};
  Rom program_{};
  Rom cartridge_{};
  std::int64_t cpu_cycles_ = 0;
  int next_sound_ = 0; // in the frame's clocks
  int level_ = 0;      // of the sound, as it is in the synthesizer
  int amplitude_ = 0;  // a setting (not state)
  std::array<std::size_t, kButtons> buttons_{};
  std::array<bool, kButtons> held_{}; // this frame's input (not state)

  Link link_;
  Cpu cpu_;
  Ay38800 chip_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  Cp1610Debug<Cpu> debug_;
  WordBusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
};

void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }
std::uint16_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint16_t Link::read(std::uint16_t address) {
  if ((address & kAddressMask) < Ay38800::kRamSize) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint16_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
bool Link::external_branch(int lines) { return machine_->asked_for(lines); }

class Champion2711Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"champion2711",
                                "",
                                "Champion 2711",
                                "Unisonic Champion 2711",
                                "Vitrine contributors",
                                "A console for card games, with the Intellivision's processor in it a year before the "
                                "Intellivision: blackjack, and poker and family games on four cartridges.",
                                "Unisonic",
                                1978};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "CP1610, 895 kHz", "AY-3-8800-1", "AY-3-8800-1, a tone", "256 bytes, 4K ROM", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8800's tone.", 60, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {std::string(kProgramRom),
         "Champion 2711 program (9501-01009)",
         true,
         {{"f4d126d3462ad351da4b75d76c75942d5a6f27ef", kRomSize, "9501-01009"}}},
        {std::string(kCharacterRom),
         "AY-3-8800-1 character set",
         true,
         {{"60ef45d51d102cd3af78787008d9aed848137bee", Ay38800::kCharactersSize, "AY-3-8800-1, drawn by hand"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Yes", "Y, Space, Pad1 A"},
            {"P1 No", "N, Pad1 B"},
            {"P2 Yes", "P, Pad2 A"},
            {"P2 No", "O, Pad2 B"},
            {"Reset", "R, Pad1 Start, Pad2 Start"}}; // on both players' controllers
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Champion2711>(params);
  }
};

} // namespace

const emu::CoreFactory& champion2711_factory() {
  static const Champion2711Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
