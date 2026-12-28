// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/tms1000/tms1000.h"

#include "cores/handhelds/handheld.h"
#include "cores/tms1000/games/games.h"
#include "cores/tms1000/tms1000_debug.h"
#include "devices/cpu/tms1000/tms1000.h"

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
using tms1000::Extra;
using tms1000::File;
using tms1000::TiGame;

[[nodiscard]] std::span<const TiGame* const> games() {
  static const std::vector<const TiGame*> kGames = [] {
    std::vector<const TiGame*> all = {&tms1000::simon(),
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
    for (const auto& more :
         {tms1000::coleco_games(), tms1000::entex_games(), tms1000::team_games(), tms1000::board_games(),
          tms1000::pastime_games(), tms1000::learning_games(), tms1000::lighted_games()}) {
      all.insert(all.end(), more.begin(), more.end());
    }
    return all;
  }();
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
  return {game.chip, {files[0], files[1], files[2], files[3], files[4], game.known_outputs}};
}

class Tms1000Machine final : public handhelds::HandheldMachine {
public:
  Tms1000Machine(const TiGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), wire_(game.wire), off_line_(game.off_line), extra_(game.extra),
        tied_output_(game.tied_output), tied_input_(game.tied_input), program_(load(game, params.firmware)),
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
    if (pressed(handhelds::Button::Power::Off)) {
      power_off();
    } else if (pressed(handhelds::Button::Power::Restart) || (!running_ && pressed(handhelds::Button::Power::On))) {
      power_on();
    }
    while (frame_cycle_ < frame_cycles_) {
      if (running_ && !asleep()) {
        chip_.step();
      }
      advance_clock(instruction_cycles());
      if (extra_ == Extra::Drum) {
        turn_drum();
      } else if (extra_ == Extra::Beeper) {
        swing();
      }
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync("r", r_);
      archive.sync("o", o_);
      archive.sync("running", running_);
      archive.sync("charged_since", charged_since_);
      archive.sync("charged_until", charged_until_);
      archive.sync("drum_turns_at", drum_turns_at_);
      archive.sync("drum", drum_);
      archive.sync("motor_speed", motor_speed_);
      archive.sync("motor_runs", motor_runs_);
      archive.sync("shifter", shifter_);
      archive.sync("beeper_swings_at", beeper_swings_at_);
      archive.sync("beeper", beeper_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_k() {
    auto lines = static_cast<std::uint8_t>(answer() & 0x1F);
    if (extra_ == Extra::Capacitor && ((r_ & kR9) != 0 || clock_ < charged_until_)) {
      lines |= kK8;
    } else if (extra_ == Extra::Drum && drum_sensor()) {
      lines |= kK8;
    }
    if ((r_ & tied_output_) != 0) {
      lines |= tied_input_;
    }
    return lines;
  }
  void write_r(std::uint32_t lines) {
    const std::uint32_t changed = r_ ^ lines;
    r_ = lines;
    if (extra_ == Extra::Capacitor && (changed & kR9) != 0) {
      charge((lines & kR9) != 0);
    } else if (extra_ == Extra::Drum && (lines & kR9) != 0) {
      motor_runs_ = true;
    } else if (extra_ == Extra::Shifter) {
      shift(changed);
    }
    put_outputs();
  }
  void write_o(std::uint16_t lines) {
    const bool off = off_line_ != 0 && (o_ & off_line_) != 0 && (lines & off_line_) == 0;
    o_ = lines;
    if (off) {
      power_off();
    } else {
      put_outputs();
    }
  }
  void power_off() {
    if (has_power_button_) {
      running_ = false;
      put({});
    }
  }

private:
  using Chip = devices::Tms1000<Tms1000Machine>;
  static_assert(devices::Tms1000<Tms1000Machine>::kPeriods == tms1000::kPeriods);

  void power_on() override {
    restart_handheld();
    running_ = true;
    r_ = 0;
    o_ = 0;
    charged_until_ = 0;
    motor_speed_ = 0;
    motor_runs_ = false;
    shifter_ = kLastOutput;
    chip_.power_on();
  }

  void put_outputs() {
    constexpr int kExtraLines = 16; // what is above the chip's own
    const std::uint32_t more = extra_ == Extra::Shifter ? shifter_ : extra_ == Extra::Beeper && beeper_ ? 1 : 0;
    handhelds::Game::Outputs outputs = wire_(r_ | (more << kExtraLines), o_);
    if (extra_ == Extra::Flippers) {
      constexpr std::size_t kAlwaysRead = 19;
      outputs.grids |= (line(kAlwaysRead) << 7) & 0x600;
    } else if (extra_ == Extra::Drum) {
      constexpr int kFirstCard = 2; // the grids before are the digits'
      outputs.grids |= 1u << (kFirstCard + drum_ / kDrumPlaces);
    }
    put(outputs);
  }

  // ---- the pin HALT ----
  [[nodiscard]] bool asleep() {
    constexpr std::uint16_t kO5 = 1u << 5;
    constexpr std::uint32_t kK4 = 4;
    return extra_ == Extra::Sleep && (o_ & kO5) == 0 && (answer() & kK4) == 0;
  }

  // ---- the capacitor on R9 ----
  void charge(bool on) {
    constexpr std::int64_t kFullMicroseconds = 1300;
    constexpr std::int64_t kSlower = 27; // running down to a nought takes so many times as long
    if (on) {
      charged_since_ = clock_;
    } else {
      const std::int64_t full = kFullMicroseconds * game_.clock_hz / 1'000'000;
      charged_until_ = clock_ + std::min(clock_ - charged_since_, full) * kSlower;
    }
  }

  // ---- the DS8874 ----
  // Its outputs are on when low, one at a time. Either edge of R0 moves it on as far as the last, where it stays until
  // R1 goes low and starts it again.
  static constexpr std::uint16_t kLastOutput = 0x0FF;
  void shift(std::uint32_t changed) {
    if ((changed & 1) != 0 && shifter_ != kLastOutput) {
      shifter_ = static_cast<std::uint16_t>(((shifter_ << 1) & 0x1FF) | 1);
    }
    if ((changed & 2) != 0 && (r_ & 2) == 0) {
      shifter_ = 0x1FE;
    }
  }

  // ---- the oscillator ----
  void swing() {
    if (clock_ >= beeper_swings_at_) {
      constexpr int kHertz = 2400;
      beeper_swings_at_ += game_.clock_hz / (2 * kHertz);
      beeper_ = !beeper_;
      put_outputs();
    }
  }

  // ---- the drum behind Dark Tower's windows ----
  static constexpr int kDrumSteps = 128; // of a turn
  static constexpr int kDrumPlaces = 16; // steps to a card
  void turn_drum() {
    if (clock_ < drum_turns_at_) {
      return;
    }
    constexpr std::int64_t kTurnMilliseconds = 3500;
    drum_turns_at_ = clock_ + kTurnMilliseconds * game_.clock_hz / 1000 / kDrumSteps;
    if (!motor_runs_) {
      return;
    }
    drum_ = static_cast<std::uint8_t>((drum_ + kDrumSteps - 1) % kDrumSteps);
    constexpr std::uint8_t kFullSpeed = 4; // it runs on for so many steps
    if ((r_ & kR9) != 0) {
      motor_speed_ = std::min(static_cast<std::uint8_t>(motor_speed_ + 1), kFullSpeed);
    } else if (motor_speed_ > 0) {
      --motor_speed_;
    } else {
      motor_runs_ = false;
    }
    put_outputs();
  }
  // Its disc has a hole for each card, and the first is much longer.
  [[nodiscard]] bool drum_sensor() const {
    constexpr int kHole = 4;
    constexpr int kLongHole = 12;
    const bool lamp = (r_ & 0x110) == 0x100;
    return lamp && (drum_ % kDrumPlaces < kHole || drum_ < kLongHole);
  }
  // These games have no reset but their switch.
  void reset_line() override { power_on(); }

  static constexpr std::uint32_t kR9 = 1u << 9;
  static constexpr std::uint8_t kK8 = 8;

  handhelds::Game::Outputs (*wire_)(std::uint32_t r, std::uint32_t o);
  std::uint16_t off_line_; // the output that switches the game off by going low; 0: none
  Extra extra_;
  std::uint32_t tied_output_;
  std::uint8_t tied_input_;
  bool has_power_button_ = std::ranges::any_of(
      game_.buttons, [](const handhelds::Button& button) { return button.power == handhelds::Button::Power::On; });
  bool running_ = true;
  std::int64_t charged_since_ = 0;
  std::int64_t charged_until_ = 0;
  std::int64_t drum_turns_at_ = 0;
  std::uint8_t drum_ = 0;
  std::uint8_t motor_speed_ = 0;
  bool motor_runs_ = false;
  std::uint16_t shifter_ = kLastOutput;
  std::int64_t beeper_swings_at_ = 0;
  bool beeper_ = false;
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
                                "Simon, Merlin, Dark Tower, Coleco's and Entex's sports and more.",
                                "Texas Instruments",
                                1977};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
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
        {"h2hbaskb|h2hhockey|esoccer|ebball|ebball2", "TMS1000", "LED playing field and digits", "1-bit", "32 bytes",
         "built in"},
        {"h2hbaseb", "TMS1170", "Fluorescent digits and LED playing field", "1-bit", "64 bytes", "built in"},
        {"ebball3|einvader|raisedvl|tcfball|starwbc", "TMS1100", "LED playing field and digits", "1-bit", "64 bytes",
         "built in"},
        {"tc4", "TMS1400", "LED playing field and digits", "1-bit", "64 bytes", "4 cartridges, built in"},
        {"lostreas", "TMS1100", "11 LEDs", "1-bit, 4 levels", "64 bytes", "built in"},
        {"arcmania", "TMS1100", "9 LEDs", "1-bit, 3 pins", "64 bytes", "built in"},
        {"mbdtower", "TMS1400", "2 LED digits and a drum of 24 cards", "1-bit", "64 bytes", "built in"},
        {"cnsector", "TMS0970", "6 LED digits and 4 LEDs", "", "32 bytes", "built in"},
        {"wizatron", "TMS0970", "9 LED digits", "", "32 bytes", "built in"},
        {"lilprof", "TMS1990", "9 LED digits", "", "32 bytes", "built in"},
        {"elecdet", "TMS0980", "7 LED digits", "1-bit, 2 pins", "72 bytes", "built in"},
        {"stopthief", "TMS0980", "3 LED digits", "1-bit, 6 pins", "72 bytes", "built in"},
        {"f2pbball|cnbaskb|eleciq|tmvolleyb|blastit", "TMS1000", "LED playing field and digits", "1-bit", "32 bytes",
         "built in"},
        {"cnfball", "TMS1000 and DS8874", "LED playing field and digits", "1-bit, 2 pins", "32 bytes", "built in"},
        {"f3in1|ssports4|scruiser|ebaskb2|h2hboxing|phpball|ebknight", "TMS1100", "LED playing field and digits",
         "1-bit", "64 bytes", "built in"},
        {"playmaker", "TMS1100", "LED playing field and digits", "1-bit", "64 bytes", "3 cards, built in"},
        {"fingbowl", "TMS1100", "3 LED digits", "1-bit", "64 bytes", "built in"},
        {"dxfootb", "TMS1400", "Red and green LED playing field and digits", "1-bit, 2 pins", "64 bytes", "built in"},
        {"t7in1ss", "TMS1400", "LED playing field and digits", "1-bit", "64 bytes", "built in"},
        {"matchnum", "TMS1000", "4 LED digits and 3 LEDs", "1-bit, 2 pins", "32 bytes", "built in"},
        {"strobe", "TMS1100", "4 lamps", "1-bit", "64 bytes", "built in"},
        {"starwlb", "TMS1000", "12 LEDs and a lamp", "1-bit, 4 pins", "32 bytes", "built in"},
        {"pbmastm", "TMS1000", "10 LEDs", "", "32 bytes", "built in"},
        {"astro", "TMS1470", "9 fluorescent digits and 8 LEDs", "", "64 bytes", "built in"},
        {"monkeysee", "TMS1000", "2 LEDs", "1-bit", "32 bytes", "built in"},
        {"subwars", "TMS1200", "4 LED digits and 55 LEDs", "1-bit", "32 bytes", "built in"},
        {"zodiac", "TMS1100", "8 LED digits and 12 LEDs", "1-bit", "64 bytes", "built in"},
        {"esbattle", "TMS1000", "2 LED digits and 34 LEDs", "1-bit", "32 bytes", "built in"},
        {"qfire", "TMS1000", "2 LED digits and 5 lamps", "1-bit", "32 bytes", "built in"},
        {"gpoker", "TMS1370", "Fluorescent, 11 digits with the suits of cards", "Oscillator", "64 bytes", "built in"},
        {"mathmagi", "TMS1100", "10 LED digits and 4 LEDs", "", "64 bytes", "built in"},
        {"ditto", "TMS1700", "4 LEDs", "1-bit, 2 pins", "16 bytes", "built in"},
        {"comparc", "TMS1100", "12 lamps", "1-bit", "64 bytes", "built in"},
        {"quizwizc", "TMS1000", "4 LED digits and 17 LEDs", "1-bit", "32 bytes", "8 cartridges, built in"},
        {"xl25", "TMS1000C", "28 LEDs", "1-bit", "32 bytes", "built in"},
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
