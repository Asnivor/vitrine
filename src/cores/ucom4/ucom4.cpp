// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ucom4/ucom4.h"

#include "cores/handhelds/handheld.h"
#include "cores/shared/ucom4_debug.h"
#include "cores/ucom4/games.h"
#include "devices/cpu/ucom4/ucom4.h"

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
using handhelds::Button;
using ucom4::NecGame;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const NecGame* game : ucom4::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string firmware_name(const NecGame& game) { return "ucom4." + std::string(game.game.id); }

[[nodiscard]] std::vector<std::uint8_t> load(const NecGame& game, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(firmware_name(game)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's program (" + game.label +
                             ")");
  }
  return std::move(*bytes);
}

class NecMachine final : public handhelds::HandheldMachine {
public:
  NecMachine(const NecGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), nec_(game), chip_(*this, game.chip, load(game, params.firmware)),
        debug_(chip_, clock_), listing_(debug_.listing()), ram_domain_("RAM", chip_.ram()),
        program_domain_("Program", std::span(listing_), false) {
    add_domain(ram_domain_);
    add_domain(display_domain());
    add_domain(program_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    chip_.power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    running_ = running_ || pressed(Button::Power::On);
    if (nec_.interrupt_line >= 0) {
      const bool down = line(static_cast<std::size_t>(nec_.interrupt_line)) != 0;
      polled_ = polled_ || down;
      chip_.set_interrupt(down);
    }
    while (frame_cycle_ < frame_cycles_) {
      if (running_) {
        chip_.step();
      } else {
        advance_clock(instruction_cycles());
      }
      if (switched_off_) {
        switch_off();
      }
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync_array("ports", std::span(ports_));
      archive.sync("running", running_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.place(address), false); }
  [[nodiscard]] std::uint8_t read_port(int port) {
    if (nec_.multiplexed) {
      return static_cast<std::uint8_t>(port == Chip::kA ? answer() : 0u);
    }
    constexpr int kInputs = 3;
    if (port >= kInputs) {
      return 0;
    }
    polled_ = true;
    return static_cast<std::uint8_t>(line(static_cast<std::size_t>(port)));
  }
  void write_port(int port, std::uint8_t lines) {
    std::uint32_t& held = ports_[static_cast<std::size_t>(port)];
    switched_off_ = switched_off_ || (port == Chip::kD && (held & ~std::uint32_t{lines} & nec_.off_line) != 0);
    held = lines;
    put(nec_.wire(ports_));
  }
  void tick() { advance_clock(instruction_cycles()); }

private:
  using Chip = devices::Ucom4<NecMachine>;

  // The program takes the supply away from everything but its own memory.
  void switch_off() {
    chip_.reset();
    switched_off_ = false;
    running_ = false;
  }
  void power_on() override {
    restart_handheld();
    chip_.power_on();
    switched_off_ = false;
    running_ = true;
  }
  // These games have no reset but their switch.
  void reset_line() override { power_on(); }

  const NecGame& nec_;
  ucom4::Ports ports_{};
  bool switched_off_ = false; // in the instruction that is just over
  bool running_ = true;
  Chip chip_;
  Ucom4Debug<Chip> debug_;
  std::vector<std::uint8_t> listing_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

class NecFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ucom4",
                                "",
                                "Electronic games on NEC's uCOM-4",
                                "uCOM-4 Games",
                                "Vitrine contributors",
                                "Electronic games of around 1980 on NEC's four-bit processors: Game Robot 9, which was "
                                "Fabulous Fred in America, Tactix, Name That Tune, Break Free and Electronic Football.",
                                "Various",
                                1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModels[] = {
        {"grobot9", "NEC uCOM-43 (uPD557L)", "9 lamps", "1-bit", "96 nibbles", "built in"},
        {"tactix", "NEC uCOM-43 (uPD557L)", "16 LEDs", "1-bit", "96 nibbles", "built in"},
        {"ctntune", "NEC uCOM-43 (uPD557L)", "3 LED digits and 2 lamps", "1-bit", "96 nibbles", "built in"},
        {"mvbfree", "NEC uCOM-43 (uPD553)", "Fluorescent, 14 x 10 dots", "1-bit", "96 nibbles", "built in"},
        {"efball", "NEC uCOM-43 (uPD553)", "Fluorescent, 10 digits and players", "1-bit", "96 nibbles", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "grobot9");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const NecGame* game : ucom4::games()) {
        FirmwareRequirement needed;
        needed.id = firmware_name(*game);
        needed.description = std::string(game->game.name) + ": program";
        needed.required = game == ucom4::games().front(); // the game that the start screen offers first
        needed.known_dumps.push_back(
            {game->sha1, devices::Ucom4<NecMachine>::rom_size(game->chip), game->label, KnownDump::Status::Ideal});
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
    for (const NecGame* game : ucom4::games()) {
      if (game->game.id == model) {
        return std::make_unique<NecMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& ucom4_factory() {
  static const NecFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
