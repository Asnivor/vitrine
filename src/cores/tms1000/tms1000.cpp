// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/tms1000/tms1000.h"

#include "cores/handhelds/handheld.h"
#include "cores/tms1000/games/games.h"
#include "cores/tms1000/tms1000_debug.h"
#include "devices/cpu/tms1000/tms1000.h"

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
using tms1000::File;
using tms1000::TiGame;

[[nodiscard]] std::span<const TiGame* const> games() {
  static const std::array kGames = {&tms1000::simon(),
                                    &tms1000::super_simon(),
                                    &tms1000::merlin(),
                                    &tms1000::master_merlin(),
                                    &tms1000::copy_cat(),
                                    &tms1000::comp_iv(),
                                    &tms1000::amaze_a_tron(),
                                    &tms1000::electronic_quarterback(),
                                    &tms1000::head_to_head_football(),
                                    &tms1000::bank_shot(),
                                    &tms1000::split_second()};
  return kGames;
}
[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const TiGame* game : games()) {
    all.push_back(&game->game);
  }
  return all;
}

// A game's files: what their firmware names end with, and where a program takes them.
struct Part {
  const char* ending;
  const char* description;
  File TiGame::* file;
};
constexpr std::array<Part, 5> kParts = {{{"", "program", &TiGame::program},
                                         {".outputs", "output array", &TiGame::output_array},
                                         {".instructions", "instruction array", &TiGame::instruction_array},
                                         {".micro", "micro-instruction array", &TiGame::micro_array},
                                         {".segments", "segment array", &TiGame::segment_array}}};
[[nodiscard]] std::string firmware_name(const TiGame& game, const Part& part) {
  return "tms1000." + std::string(game.game.id) + part.ending;
}

[[nodiscard]] devices::Tms1000Program load(const TiGame& game, const FirmwareProvider& firmware) {
  std::array<std::vector<std::uint8_t>, kParts.size()> files;
  for (std::size_t index = 0; index < kParts.size(); ++index) {
    const File& file = game.*kParts[index].file;
    if (file.size == 0) {
      continue;
    }
    auto bytes = firmware ? firmware(firmware_name(game, kParts[index])) : std::nullopt;
    if (!bytes) {
      throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's " +
                               kParts[index].description + " (" + file.label + ")");
    }
    files[index] = std::move(*bytes);
  }
  return {game.chip, {files[0], files[1], files[2], files[3], files[4]}};
}

class Tms1000Machine final : public handhelds::HandheldMachine {
public:
  Tms1000Machine(const TiGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), wire_(game.wire), program_(load(game, params.firmware)),
        chip_(*this, program_), debug_(chip_, program_, clock_), ram_domain_("RAM", chip_.ram()),
        program_domain_("Program", std::span(listing_), false) {
    for (std::size_t at = 0; at < program_.traits().rom_size; ++at) {
      const std::uint32_t address = debug_.order().address(static_cast<std::uint32_t>(at));
      listing_.push_back(static_cast<std::uint8_t>(program_.opcode(static_cast<std::uint16_t>(address)) & 0xFF));
    }
    program_domain_.rebind(std::span(listing_));
    add_domain(ram_domain_);
    add_domain(display_domain());
    add_domain(program_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    chip_.power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    while (frame_cycle_ < frame_cycles_) {
      chip_.step();
      advance_clock(instruction_cycles());
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync("r", r_);
      archive.sync("o", o_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_k() { return static_cast<std::uint8_t>(answer() & 0x1F); }
  void write_r(std::uint32_t lines) {
    r_ = lines;
    put(wire_(r_, o_));
  }
  void write_o(std::uint16_t lines) {
    o_ = lines;
    put(wire_(r_, o_));
  }
  void power_off() {} // only calculators have it wired

private:
  using Chip = devices::Tms1000<Tms1000Machine>;
  static_assert(devices::Tms1000<Tms1000Machine>::kPeriods == tms1000::kPeriods);

  void power_on() override {
    restart_handheld();
    chip_.power_on();
  }
  // These games have no reset but their switch.
  void reset_line() override { power_on(); }

  handhelds::Game::Outputs (*wire_)(std::uint32_t r, std::uint32_t o);
  devices::Tms1000Program program_;
  std::uint32_t r_ = 0;
  std::uint16_t o_ = 0;
  Chip chip_;
  Tms1000Debug<Chip> debug_;
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

class Tms1000Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tms1000",
                                "",
                                "TMS1000 handheld games",
                                "Texas Instruments TMS1000 Handhelds",
                                "Vitrine contributors",
                                "Electronic games with lights and buttons on Texas Instruments' one-chip processors: "
                                "Simon, Merlin, Electronic Quarterback and more.",
                                "Texas Instruments",
                                1977};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModels[] = {
        {"simon|copycat", "TMS1000", "4 lamps", "1-bit", "32 bytes", "built in"},
        {"ssimon", "TMS1100", "8 lamps", "1-bit", "64 bytes", "built in"},
        {"merlin", "TMS1100", "11 LEDs", "1-bit, 3 pins", "64 bytes", "built in"},
        {"mmerlin", "TMS1400", "11 LEDs", "1-bit, 3 pins", "64 bytes", "built in"},
        {"comp4", "TMS0970", "10 LEDs", "", "32 bytes", "built in"},
        {"amaztron", "TMS1100", "2 LED digits and 2 LEDs", "1-bit", "64 bytes", "built in"},
        {"cqback|h2hfootb", "TMS1100", "9 LED digits as a playing field", "1-bit", "64 bytes", "built in"},
        {"bankshot|splitsec", "TMS1400", "LED playing field", "1-bit", "64 bytes", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "simon");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const TiGame* game : games()) {
        for (const Part& part : kParts) {
          const File& file = game->*part.file;
          if (file.size == 0) {
            continue;
          }
          FirmwareRequirement needed;
          needed.id = firmware_name(*game, part);
          needed.description = std::string(game->game.name) + ": " + part.description;
          needed.required = game == games().front(); // the game that the start screen offers first
          needed.known_dumps.push_back({file.sha1, file.size, file.label, Status::Ideal});
          if (part.file == &TiGame::program && game->second_program.size != 0) {
            const File& other = game->second_program;
            needed.known_dumps.push_back({other.sha1, other.size, other.label, Status::Acceptable});
          }
          all.push_back(std::move(needed));
        }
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
    for (const TiGame* game : games()) {
      if (game->game.id == model) {
        return std::make_unique<Tms1000Machine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& tms1000_factory() {
  static const Tms1000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
