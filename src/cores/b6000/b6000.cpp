// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/b6000/b6000.h"

#include "cores/b6000/b6000_debug.h"
#include "cores/b6000/games.h"
#include "cores/handhelds/handheld.h"
#include "devices/cpu/b6000/b6000.h"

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
using b6000::MattelGame;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const MattelGame* game : b6000::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string firmware_name(const MattelGame& game) { return "b6000." + std::string(game.game.id); }

[[nodiscard]] std::vector<std::uint8_t> load(const MattelGame& game, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(firmware_name(game)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's program (" + game.label +
                             ")");
  }
  return std::move(*bytes);
}

class MattelMachine final : public handhelds::HandheldMachine {
public:
  MattelMachine(const MattelGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), wire_(game.wire),
        chip_(*this, game.chip, load(game, params.firmware)), debug_(chip_, game.chip, clock_),
        ram_domain_("RAM", chip_.ram()), program_domain_("Program", std::span(listing_), false) {
    const std::size_t size = Chip::program_size(game.chip) == 0x200 ? 0x200 : 0x400;
    for (std::size_t at = 0; at < size; ++at) {
      listing_.push_back(
          chip_.peek_rom(static_cast<std::uint16_t>(debug_.order().address(static_cast<std::uint32_t>(at)))));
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
    show(); // a button can light something by itself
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
      archive.sync("strobes", strobes_);
      archive.sync("segments", segments_);
      archive.sync("speaker", speaker_on_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_kb() {
    polled_ = true;
    return static_cast<std::uint8_t>(line(b6000::kKeys));
  }
  [[nodiscard]] std::uint8_t read_din() {
    polled_ = true;
    return static_cast<std::uint8_t>(line(b6000::kDirect));
  }
  void write_strobes(std::uint16_t lines) {
    strobes_ = lines;
    show();
  }
  void write_segments(std::uint16_t lines) {
    segments_ = lines;
    show();
  }
  void write_speaker(bool level) {
    speaker_on_ = level;
    show();
  }

private:
  using Chip = devices::B6000<MattelMachine>;

  void show() {
    handhelds::Game::Outputs outputs = wire_(strobes_, segments_, line(b6000::kDirect));
    outputs.speaker = speaker_on_ ? handhelds::Game::kSpeakerFull : 0;
    put(outputs);
  }
  void power_on() override {
    restart_handheld();
    chip_.power_on();
  }
  // These games have no reset but their switch.
  void reset_line() override { power_on(); }

  handhelds::Game::Outputs (*wire_)(std::uint32_t strobes, std::uint32_t segments, std::uint32_t direct);
  std::uint16_t strobes_ = 0;
  std::uint16_t segments_ = 0;
  bool speaker_on_ = false;
  Chip chip_;
  B6000Debug<Chip> debug_;
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

class MattelFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"b6000",
                                "",
                                "Mattel Electronics handheld games",
                                "Mattel Electronics Handhelds",
                                "Vitrine contributors",
                                "Mattel's first electronic games, on Rockwell's one-chip processors: Football, Auto "
                                "Race, Missile Attack, Baseball and Gravity.",
                                "Mattel",
                                1976};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModels[] = {
        {"mfootb", "Rockwell B6100", "7 LED digits and 27 LEDs", "1-bit", "48 nibbles", "built in"},
        {"autorace|misatk", "Rockwell B6000", "2 LED digits and 21 LEDs", "1-bit", "45 nibbles", "built in"},
        {"mbaseb", "Rockwell B6100", "4 LED digits and 28 LEDs", "1-bit", "48 nibbles", "built in"},
        {"gravity", "Rockwell B6100", "3 LED digits and 27 LEDs", "1-bit", "48 nibbles", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "mfootb");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const MattelGame* game : b6000::games()) {
        FirmwareRequirement needed;
        needed.id = firmware_name(*game);
        needed.description = std::string(game->game.name) + ": program";
        needed.required = game == b6000::games().front(); // the game that the start screen offers first
        needed.known_dumps.push_back({game->sha1, devices::B6000<MattelMachine>::program_size(game->chip), game->label,
                                      KnownDump::Status::Ideal});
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
    for (const MattelGame* game : b6000::games()) {
      if (game->game.id == model) {
        return std::make_unique<MattelMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& b6000_factory() {
  static const MattelFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
