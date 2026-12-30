// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mn1400/mn1400.h"

#include "cores/handhelds/handheld.h"
#include "cores/mn1400/games.h"
#include "cores/shared/mn1400_debug.h"
#include "devices/cpu/mn1400/mn1400.h"
#include "devices/logic/pla/berkeley_pla.h"

#include <algorithm>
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
using mn1400::MnGame;
using mn1400::Pins;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const MnGame* game : mn1400::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string program_name(const MnGame& game) { return "mn1400." + std::string(game.game.id); }
[[nodiscard]] std::string outputs_name(const MnGame& game) { return program_name(game) + ".outputs"; }

[[nodiscard]] std::vector<std::uint8_t> load(const MnGame& game, const std::string& name, const std::string& what,
                                             const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(name) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's " + what);
  }
  return std::move(*bytes);
}

class MnMachine;

struct MnLink {
  MnMachine* machine;
  std::uint8_t a_in();
  std::uint8_t b_in();
  std::uint8_t sense_in();
  void c_out(std::uint16_t value);
  void d_out(std::uint8_t value);
  void e_out(std::uint8_t value);
  void instruction(std::uint16_t pc);
};
using Chip = devices::Mn1400<MnLink>;

class MnMachine final : public handhelds::HandheldMachine {
public:
  MnMachine(const MnGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), mn_(game),
        program_(load(game, program_name(game), "program", params.firmware)),
        chip_(MnLink{this}, game.model, game.pins), debug_(chip_, clock_), ram_domain_("RAM", chip_.ram()),
        program_domain_("Program", std::span(program_), false) {
    chip_.set_rom(program_);
    chip_.set_outputs(devices::BerkeleyPla(load(game, outputs_name(game), "outputs", params.firmware)));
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
      archive.sync("c", pins_.c);
      archive.sync("d", pins_.d);
      archive.sync("e", pins_.e);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(address, false); }
  [[nodiscard]] std::uint8_t a_in() { return static_cast<std::uint8_t>(answers().a & 0x0F); }
  [[nodiscard]] std::uint8_t b_in() { return static_cast<std::uint8_t>(answers().b & 0x0F); }
  [[nodiscard]] std::uint8_t sense_in() { return static_cast<std::uint8_t>(answers().sense & 3); }
  void c_out(std::uint16_t value) {
    pins_.c = value;
    show();
  }
  void d_out(std::uint8_t value) {
    pins_.d = value;
    show();
  }
  void e_out(std::uint8_t value) {
    pins_.e = value;
    show();
  }

private:
  [[nodiscard]] mn1400::Inputs answers() {
    polled_ = true;
    return mn_.read(pins_, lines());
  }
  void show() { put(mn_.wire(pins_)); }

  void start() {
    restart_handheld();
    pins_ = {};
    chip_.reset();
  }
  void power_on() override {
    std::ranges::fill(chip_.ram(), std::uint8_t{0});
    start();
  }
  void reset_line() override { power_on(); } // the only reset that these games have is their switch

  const MnGame& mn_;
  std::vector<std::uint8_t> program_;
  Pins pins_;
  Chip chip_;
  Mn1400Debug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t MnLink::a_in() { return machine->a_in(); }
std::uint8_t MnLink::b_in() { return machine->b_in(); }
std::uint8_t MnLink::sense_in() { return machine->sense_in(); }
void MnLink::c_out(std::uint16_t value) { machine->c_out(value); }
void MnLink::d_out(std::uint8_t value) { machine->d_out(value); }
void MnLink::e_out(std::uint8_t value) { machine->e_out(value); }
void MnLink::instruction(std::uint16_t pc) { machine->instruction_start(pc); }

class MnFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mn1400",
        "",
        "Electronic games on Matsushita's MN1400",
        "MN1400 Games",
        "Vitrine contributors",
        "Electronic games of 1979 and 1980 on Matsushita's MN1400 and MN1405: Lakeside's Computer Perfection, Tomy's "
        "Basketball and one of the two versions of Selchow & Righter's Scrabble Lexor.",
        "Various",
        1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr const char* kChip = "Matsushita MN1400";
    static constexpr const char* kMemory = "32 bytes";
    static constexpr ModelParts kModels[] = {
        {"compperf", kChip, "10 LEDs", "1-bit, 2 pins", kMemory, "built in"},
        {"tmbaskb", kChip, "2 LED digits and 29 LEDs", "1-bit", kMemory, "built in"},
        {"scrablexa", "Matsushita MN1405", "8 LED letters", "1-bit, 2 pins", "64 bytes", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "compperf");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      const auto add = [&](std::string id, std::string what, const char* file, const char* sha1, std::size_t size) {
        FirmwareRequirement needed;
        needed.id = std::move(id);
        needed.description = std::move(what);
        needed.required = all.size() < 2; // the game that the start screen offers first
        needed.known_dumps.push_back({sha1, size, file, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      };
      for (const MnGame* game : mn1400::games()) {
        const std::string name(game->game.name);
        add(program_name(*game), name + ": program", game->label, game->sha1, Chip::rom_bytes(game->model));
        add(outputs_name(*game), name + ": what the D outputs show for a digit", game->outputs_label,
            game->outputs_sha1, 428);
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
    for (const MnGame* game : mn1400::games()) {
      if (game->game.id == model) {
        return std::make_unique<MnMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& mn1400_factory() {
  static const MnFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
