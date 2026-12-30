// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// The DS8874 is derived from: MAME src/devices/video/ds8874.cpp, BSD-3-Clause, copyright-holder hap
// (licenses/MAME-handhelds-BSD-3-Clause.txt)

#include "cores/mm5799/mm5799.h"

#include "cores/handhelds/handheld.h"
#include "cores/mm5799/games.h"
#include "cores/mm5799/mm5799_debug.h"
#include "devices/cpu/mm5799/mm5799.h"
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
using mm5799::MmGame;
using mm5799::Pins;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const MmGame* game : mm5799::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string program_name(const MmGame& game) { return "mm5799." + std::string(game.game.id); }
[[nodiscard]] std::string figures_name(const MmGame& game) { return program_name(game) + ".figures"; }

[[nodiscard]] std::vector<std::uint8_t> load(const MmGame& game, const std::string& name, const std::string& what,
                                             const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(name) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's " + what);
  }
  return std::move(*bytes);
}

class MmMachine;

struct MmLink {
  MmMachine* machine;
  std::uint8_t k_in();
  bool inb_in();
  std::uint8_t f_in(std::uint8_t f);
  bool do3_in(bool held);
  bool si_in() { return false; }
  void digits_out(std::uint8_t value);
  void segments_out(std::uint8_t value);
  void f_out(std::uint8_t value);
  void blank_out(bool level);
  void instruction(std::uint16_t pc);
};
using Chip = devices::Mm5799<MmLink>;

class MmMachine final : public handhelds::HandheldMachine {
public:
  MmMachine(const MmGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), mm_(game),
        program_(load(game, program_name(game), "program", params.firmware)), chip_(MmLink{this}, game.options),
        debug_(chip_, clock_), ram_domain_("RAM", chip_.ram()), program_domain_("Program", std::span(listing_), false) {
    chip_.set_rom(program_);
    chip_.set_figures(devices::BerkeleyPla(load(game, figures_name(game), "figures", params.firmware)));
    for (std::uint32_t at = 0; at <= Chip::kPcMask; ++at) {
      listing_.push_back(chip_.rom_byte(static_cast<std::uint16_t>(debug_.order().address(at))));
    }
    program_domain_.rebind(std::span(listing_));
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
      archive.sync("digits", pins_.digits);
      archive.sync("s", pins_.s);
      archive.sync("f", pins_.f);
      archive.sync("blank", pins_.blank);
      archive.sync("walk", pins_.walk);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t k_in() {
    polled_ = true;
    return static_cast<std::uint8_t>(mm_.k(pins_, lines()) & 0x0F);
  }
  [[nodiscard]] bool inb_in() {
    polled_ = true;
    return mm_.inb_line >= 0 && line(static_cast<std::size_t>(mm_.inb_line)) != 0;
  }
  [[nodiscard]] std::uint8_t f_in(std::uint8_t f) const { return static_cast<std::uint8_t>(mm_.f(pins_, lines(), f)); }
  [[nodiscard]] bool do3_in(bool held) const { return held && !mm_.do3_low; }
  void digits_out(std::uint8_t value) {
    if (mm_.walker) {
      // DO1 is the DS8874's clock: each of its edges moves on to the next of the nine digits, and it stays with the
      // last. As its input, DO4, falls, it begins again with the first.
      constexpr std::uint16_t kLast = 0x100;
      const int changed = value ^ pins_.digits;
      if ((changed & 1) != 0 && pins_.walk != kLast) {
        pins_.walk = static_cast<std::uint16_t>(pins_.walk << 1);
      }
      if ((changed & 8) != 0 && (value & 8) == 0) {
        pins_.walk = 1;
      }
    }
    pins_.digits = value;
    show();
  }
  void segments_out(std::uint8_t value) {
    pins_.s = value;
    show();
  }
  void f_out(std::uint8_t value) {
    pins_.f = value;
    show();
  }
  void blank_out(bool level) {
    pins_.blank = level;
    show();
  }

private:
  void show() { put(mm_.wire(pins_)); }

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

  const MmGame& mm_;
  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> listing_; // the program in the order that it runs in
  Pins pins_;
  Chip chip_;
  Mm5799Debug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t MmLink::k_in() { return machine->k_in(); }
bool MmLink::inb_in() { return machine->inb_in(); }
std::uint8_t MmLink::f_in(std::uint8_t f) { return machine->f_in(f); }
bool MmLink::do3_in(bool held) { return machine->do3_in(held); }
void MmLink::digits_out(std::uint8_t value) { machine->digits_out(value); }
void MmLink::segments_out(std::uint8_t value) { machine->segments_out(value); }
void MmLink::f_out(std::uint8_t value) { machine->f_out(value); }
void MmLink::blank_out(bool level) { machine->blank_out(level); }
void MmLink::instruction(std::uint16_t pc) { machine->instruction_start(pc); }

class MmFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mm5799",
                                "",
                                "Electronic games on National's MM5799",
                                "MM5799 Games",
                                "Vitrine contributors",
                                "Electronic games and calculators of 1977 and 1978 on National Semiconductor's MM5799: "
                                "Mattel's Basketball, Soccer and Hockey, the QuizKid Racer and Speller, and Sinclair's "
                                "Cambridge Programmable.",
                                "Various",
                                1977};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr const char* kChip = "National MM5799";
    static constexpr const char* kField = "2 LED digits and 21 LEDs";
    static constexpr const char* kMemory = "48 bytes";
    static constexpr ModelParts kModels[] = {
        {"mbaskb|msoccer|mhockey|mhockeya", kChip, kField, "1-bit, 2 pins", kMemory, "built in"},
        {"qkracer", kChip, "8 LED digits and 1 LED", "None", kMemory, "built in"},
        {"qkspeller", kChip, "2 LED digits and 2 LEDs", "None", kMemory, "built in"},
        {"cambrp", kChip, "9 LED digits", "None", kMemory, "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "mbaskb");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    constexpr std::size_t kFiguresBytes = 254;
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      const auto add = [&](std::string id, std::string what, const mm5799::File& file, std::size_t size) {
        FirmwareRequirement needed;
        needed.id = std::move(id);
        needed.description = std::move(what);
        needed.required = all.size() < 2; // the game that the start screen offers first
        needed.known_dumps.push_back({file.sha1, size, file.label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      };
      for (const MmGame* game : mm5799::games()) {
        const std::string name(game->game.name);
        add(program_name(*game), name + ": program", game->program, Chip::kRomBytes);
        add(figures_name(*game), name + ": figures of the display", game->figures, kFiguresBytes);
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
    for (const MmGame* game : mm5799::games()) {
      if (game->game.id == model) {
        return std::make_unique<MmMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& mm5799_factory() {
  static const MmFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
