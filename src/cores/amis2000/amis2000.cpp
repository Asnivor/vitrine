// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/wildfire.cpp (what the pins do, and how the sound fades)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine around it.

#include "cores/amis2000/amis2000.h"

#include "cores/amis2000/games.h"
#include "cores/handhelds/handheld.h"
#include "cores/shared/amis2000_debug.h"
#include "devices/cpu/amis2000/amis2000.h"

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

[[nodiscard]] std::string program_name(const Game& game) { return "amis2000." + std::string(game.id); }

[[nodiscard]] std::vector<std::uint8_t> load(const Game& game, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(program_name(game)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.name) + " needs its firmware: the chip's program");
  }
  return std::move(*bytes);
}

// What its decoder shows. From 11 on that isn't what AMI's other chips do: P, C, L, E and a dash.
constexpr std::array<std::uint8_t, 16> kFigures = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                                   0x7F, 0x6F, 0x77, 0x73, 0x39, 0x38, 0x79, 0x40};

class AmiMachine;

struct AmiLink {
  AmiMachine* machine;
  std::uint8_t i_in();
  std::uint8_t d_in() { return 0; }
  void d_out(std::uint8_t value);
  void a_out(std::uint16_t value);
  void f_out(bool level);
  void instruction(std::uint16_t pc);
};
using Chip = devices::AmiS2152<AmiLink>;

class AmiMachine final : public handhelds::HandheldMachine {
public:
  AmiMachine(const Game& game, const CoreCreateParams& params)
      : HandheldMachine(game, params.message), program_(load(game, params.firmware)), chip_(AmiLink{this}, kFigures),
        debug_(chip_, clock_), ram_domain_("RAM", chip_.ram()), program_domain_("Program", std::span(listing_), false) {
    chip_.set_rom(program_);
    for (std::uint32_t at = 0; at <= Chip::kPcMask; ++at) {
      listing_.push_back(chip_.rom_byte(at));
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
      fade();
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync("a", a_);
      archive.sync("d", d_);
      archive.sync("level", level_);
      archive.sync("loudness", loudness_);
      archive.sync("fading_since", fading_since_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(address, false); }
  // I0 to I2 are low while their button is down.
  [[nodiscard]] std::uint8_t i_in() {
    polled_ = true;
    return static_cast<std::uint8_t>(~line(0) & 0x0F);
  }
  void d_out(std::uint8_t value) {
    d_ = value;
    show();
  }
  void a_out(std::uint16_t value) {
    if (sounding()) {
      fading_since_ = clock_;
    }
    a_ = value;
    if (sounding()) {
      loudness_ = kFull;
    }
    show();
  }
  void f_out(bool level) {
    level_ = level;
    show();
  }

private:
  static constexpr std::uint16_t kStrobes = 0x1FFF;
  static constexpr int kFull = 0x10000;

  // A12 is low for a sound. A condenser keeps it up for a while after that.
  [[nodiscard]] bool sounding() const { return (a_ & 0x1000) == 0; }
  // It loses a four hundredth with each tenth of a millisecond, as MAME has it.
  void fade() {
    constexpr int kStep = 85; // of the clock
    if (sounding() || loudness_ == 0 || clock_ - fading_since_ < kStep) {
      return;
    }
    while (clock_ - fading_since_ >= kStep) {
      fading_since_ += kStep;
      loudness_ = loudness_ * 400 / 401;
    }
    show();
  }
  void show() {
    // A0 to A11 choose what lights up, low; D has the segments from g to a, and a point
    std::uint32_t segments = d_ & 0x80u;
    for (int segment = 0; segment < 7; ++segment) {
      segments |= ((std::uint32_t{d_} >> (6 - segment)) & 1u) << segment;
    }
    put({~std::uint32_t{a_} & 0xFFFu, segments, 0, level_ ? Game::kSpeakerFull * loudness_ / kFull : 0});
  }

  void start() {
    restart_handheld();
    a_ = kStrobes;
    d_ = 0;
    level_ = false;
    loudness_ = 0;
    fading_since_ = clock_;
    chip_.reset();
  }
  void power_on() override {
    std::ranges::fill(chip_.ram(), std::uint8_t{0});
    start();
  }
  void reset_line() override { power_on(); } // the only reset that this game has is its switch

  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> listing_; // with the gap in the addresses
  std::uint16_t a_ = kStrobes;
  std::uint8_t d_ = 0;
  bool level_ = false; // of F
  int loudness_ = 0;
  std::int64_t fading_since_ = 0;
  Chip chip_;
  AmiS2000Debug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t AmiLink::i_in() { return machine->i_in(); }
void AmiLink::d_out(std::uint8_t value) { machine->d_out(value); }
void AmiLink::a_out(std::uint16_t value) { machine->a_out(value); }
void AmiLink::f_out(bool level) { machine->f_out(level); }
void AmiLink::instruction(std::uint16_t pc) { machine->instruction_start(pc); }

class AmiFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "amis2000",
        "",
        "Wildfire",
        "Wildfire",
        "Vitrine contributors",
        "Parker Brothers' electronic pinball of 1979, on AMI's S2150: fifty lights for the ball, and flippers that "
        "are lights as well.",
        "Parker Brothers",
        1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kModels[] = {
        {"wildfire", "AMI S2150", "3 LED digits and 57 LEDs", "1-bit, fading", "40 bytes", "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, amis2000::games(), "wildfire");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Game* game : amis2000::games()) {
        FirmwareRequirement needed;
        needed.id = program_name(*game);
        needed.description = std::string(game->name) + ": program";
        needed.required = true;
        // typed in from the patent, which has checksums for it
        needed.known_dumps.push_back(
            {"1e00ddd402acfc2cc267c34eed4b89d863e2144f", Chip::kRomBytes, "us4334679", KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return handhelds::handheld_bindings(amis2000::games());
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    for (const Game* game : amis2000::games()) {
      if (game->id == model) {
        return std::make_unique<AmiMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& amis2000_factory() {
  static const AmiFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
