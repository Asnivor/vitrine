// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/scrablex.cpp (what the pins do)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine around it.

#include "cores/mb8841/mb8841.h"

#include "cores/handhelds/handheld.h"
#include "cores/mb8841/games.h"
#include "cores/shared/mb8841_debug.h"
#include "devices/cpu/mb88xx/mb88xx.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using handhelds::Game;

[[nodiscard]] std::string program_name(const Game& game) { return "mb8841." + std::string(game.id); }

[[nodiscard]] std::vector<std::uint8_t> load(const Game& game, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(program_name(game)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.name) + " needs its firmware: the chip's program");
  }
  return std::move(*bytes);
}

class LexorMachine;

struct LexorLink {
  LexorMachine* machine;
  std::uint8_t k_in() { return 0; } // nothing is wired to these
  std::uint8_t r_in(unsigned port);
  void r_out(unsigned port, std::uint8_t value);
  void p_out(std::uint8_t value);
  void o_out(std::uint8_t index);
  bool serial_in() { return false; }
  void instruction(std::uint16_t pc);
};
using Chip = devices::Mb8841<LexorLink>;

class LexorMachine final : public handhelds::HandheldMachine {
public:
  LexorMachine(const Game& game, const CoreCreateParams& params)
      : HandheldMachine(game, params.message), program_(load(game, params.firmware)), chip_(LexorLink{this}),
        debug_(chip_, clock_), ram_domain_("RAM", chip_.ram()), program_domain_("Program", std::span(program_), false) {
    chip_.set_rom(program_);
    add_domain(ram_domain_);
    add_domain(display_domain());
    add_domain(program_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    start();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    while (frame_cycle_ < frame_cycles_) {
      const int cycles = chip_.step();
      advance_clock(cycles * instruction_cycles());
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync("r", r_);
      archive.sync("p", p_);
      archive.sync("o", o_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(address, false); }
  // R0 to R8 are low while a button is down on one of the lines that are asked.
  [[nodiscard]] std::uint8_t r_in(unsigned port) {
    const std::uint32_t lines = asked();
    polled_ = polled_ || lines != 0; // the program reads a port back to change one line of it as well
    unsigned down = 0;
    for (std::size_t at = 0; at < kLines; ++at) {
      down |= (lines >> at & 1u) != 0 ? line(at) : 0u;
    }
    return static_cast<std::uint8_t>(~down >> (port * 4) & 0x0F);
  }
  void r_out(unsigned port, std::uint8_t value) {
    r_ = static_cast<std::uint16_t>((r_ & ~(0x0Fu << (port * 4))) | unsigned{value} << (port * 4));
    show();
  }
  void p_out(std::uint8_t value) {
    p_ = value;
    show();
  }
  void o_out(std::uint8_t index) {
    o_ = index;
    show();
  }

private:
  static constexpr std::size_t kLines = 5;

  // P0 to P3 and R15 choose the lines of buttons, low.
  [[nodiscard]] std::uint32_t asked() const {
    return (~std::uint32_t{p_} & 0x0Fu) | (~std::uint32_t{r_} >> 11 & 0x10u);
  }
  void show() {
    // The chip's table makes one line of eight of the numbers from 8 on. R0 to R13 are the bars, low.
    constexpr std::array<std::uint8_t, 14> kBars = {0, 1, 2, 3, 4, 5, 13, 9, 7, 11, 12, 6, 8, 10};
    const unsigned chosen = o_ & 0x0Fu;
    std::uint32_t segments = 0;
    for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
      segments |= (~std::uint32_t{r_} >> kBars[bar] & 1u) << bar;
    }
    const int level = (r_ >> 14 & 1) - (r_ >> 15 & 1); // a loudspeaker between two pins
    put({chosen >= 8 ? 1u << (chosen - 8) : 0u, segments, asked(), level * Game::kSpeakerFull});
  }

  void start() {
    restart_handheld();
    r_ = 0xFFFF;
    p_ = 0x0F;
    o_ = 0;
    chip_.reset();
  }
  void power_on() override {
    std::ranges::fill(chip_.ram(), std::uint8_t{0});
    start();
  }
  void reset_line() override { power_on(); } // the only reset that this game has is its switch

  std::vector<std::uint8_t> program_;
  std::uint16_t r_ = 0xFFFF; // what the program has put on each port
  std::uint8_t p_ = 0x0F;
  std::uint8_t o_ = 0;
  Chip chip_;
  Mb8841Debug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t LexorLink::r_in(unsigned port) { return machine->r_in(port); }
void LexorLink::r_out(unsigned port, std::uint8_t value) { machine->r_out(port, value); }
void LexorLink::p_out(std::uint8_t value) { machine->p_out(value); }
void LexorLink::o_out(std::uint8_t index) { machine->o_out(index); }
void LexorLink::instruction(std::uint16_t pc) { machine->instruction_start(pc); }

class LexorFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mb8841",
        "",
        "Scrabble Lexor",
        "Scrabble Lexor",
        "Vitrine contributors",
        "Selchow & Righter's computer word game of 1980, on Fujitsu's MB8841: a keyboard with the alphabet, and eight "
        "places for letters.",
        "Selchow & Righter",
        1980};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModels[] = {
        {"scrablex", "Fujitsu MB8841", "8 LED letters", "1-bit, 2 pins", "128 bytes", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, mb8841::games(), "scrablex");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Game* game : mb8841::games()) {
        FirmwareRequirement needed;
        needed.id = program_name(*game);
        needed.description = std::string(game->name) + ": program";
        needed.required = true;
        needed.known_dumps.push_back(
            {"44e385225c5e8818ed93c3654a294aa412042e34", Chip::kRomBytes, "mb8841_320m", KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return handhelds::handheld_bindings(mb8841::games());
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    for (const Game* game : mb8841::games()) {
      if (game->id == model) {
        return std::make_unique<LexorMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& mb8841_factory() {
  static const LexorFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
