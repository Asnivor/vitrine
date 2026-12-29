// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Television games on MOS Technology's MPS 7600 with the program "001": Radofin's SC Eight Thousand, the Video Sports
// VS-7 and Commodore's TV Game 2000K and 3000H. The chip (src/devices/games/mps7600) plays; a console adds its
// switches, its potentiometers and the colours that it gives the chip's video pins, measured on captures and
// photographs of the four. See docs/mps7600.md.

#include "cores/mps7600/mps7600.h"

#include "cores/shared/machine_base.h"
#include "cores/shared/paddle.h"
#include "devices/games/mps7600/mps7600.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using Chip = devices::Mps7600;

// Twice the colour clock of 3.579545 MHz, to have a whole number of a line's 227.5.
constexpr int kClockHz = 7'159'090;
constexpr int kLineCycles = 455;
// A set shows about 188 of a line's colour clocks and 240 lines (288 at 50 Hz) at 4:3.
constexpr int kVirtualWidth60 = 300;
constexpr int kVirtualWidth50 = 363;
constexpr std::int32_t kGunMost = 1023;

constexpr std::size_t kGames = 4;
using Palette = std::array<std::uint32_t, Chip::kElements>;

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

struct Model {
  std::string_view id;
  Chip::Mask mask;
  std::array<Palette, kGames> palettes; // blank, field, border, net, player A, player B, ball, score, target
};

constexpr Palette kVs7Colours = {0xFFF08232, 0xFFF08232, kWhite, kWhite, kWhite, kWhite, kWhite, kWhite, kWhite};
constexpr Palette kVs7Target = {kBlack, kBlack, kWhite, kWhite, kWhite, kWhite, kWhite, kWhite, kWhite};
constexpr Palette k3000hColours = {0xFF1E3C00, 0xFF1E3C00, 0xFFF4F4E0, 0xFFF4F4F4, 0xFFF05A60,
                                   0xFFC8E0FF, 0xFFF4F4F4, 0xFFF4F4F4, 0xFFF4F4F4};
constexpr Palette k3000hTarget = {kBlack,     kBlack,     0xFFF4F4F4, 0xFFF4F4F4, 0xFFF05A60,
                                  0xFFC8E0FF, 0xFFF4F4F4, 0xFFF4F4F4, 0xFFFFFFE0};

constexpr std::array<Model, 4> kModels = {
    {{"sc8000",
      Chip::Mask::Mps7600,
      {{{0xFF000947, 0xFF000947, 0xFF70FEFF, 0xFFD6D2FF, 0xFFFFE26C, 0xFF77FFD1, 0xFFD6D2FF, 0xFF70FEFF, kWhite},
        {0xFF1A0300, 0xFF1A0300, 0xFF70FEFF, 0xFFD6D2FF, 0xFFFFE26C, 0xFF77FFD1, 0xFFD6D2FF, 0xFF70FEFF, kWhite},
        {0xFF3C0000, 0xFF3C0000, 0xFF70FEFF, 0xFFD6D2FF, 0xFFFFE26C, 0xFF77FFD1, 0xFFD6D2FF, 0xFF70FEFF, kWhite},
        {kBlack, kBlack, 0xFF70FEFF, 0xFFD6D2FF, 0xFFFFE26C, 0xFF77FFD1, 0xFFD6D2FF, 0xFF70FEFF, 0xFF70FEFF}}}},
     {"vs7", Chip::Mask::Mps7600, {kVs7Colours, kVs7Colours, kVs7Colours, kVs7Target}},
     {"tvg2000k",
      Chip::Mask::Mps7601,
      {{{0xFF002FFA, 0xFF002FFA, 0xFFE8F0FA, 0xFFE8F0FA, 0xFFFFA020, 0xFF02BFFF, 0xFFE8F0FA, 0xFFE8F0FA, kWhite},
        {0xFF00C300, 0xFF00C300, 0xFFE8F0FA, 0xFFE8F0FA, 0xFFFFA020, 0xFF02BFFF, 0xFFE8F0FA, 0xFFE8F0FA, kWhite},
        {0xFFFE0000, 0xFFFE0000, 0xFFE8F0FA, 0xFFE8F0FA, 0xFFFFA020, 0xFF02BFFF, 0xFFE8F0FA, 0xFFE8F0FA, kWhite},
        {kBlack, kBlack, 0xFFE8F0FA, 0xFFE8F0FA, 0xFFFFA020, 0xFF02BFFF, 0xFFFFFFC0, 0xFFFFFFC0, 0xFFFFFFC0}}}},
     {"tvg3000h", Chip::Mask::M5601, {k3000hColours, k3000hColours, k3000hColours, k3000hTarget}}}};

const Model& find_model(const std::string& id) {
  for (const Model& model : kModels) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("MPS 7600: no such model: " + id);
}

constexpr std::array<std::pair<std::string_view, Chip::Game>, kGames> kGameNames = {{{"tennis", Chip::Game::Tennis},
                                                                                     {"hockey", Chip::Game::Hockey},
                                                                                     {"handball", Chip::Game::Handball},
                                                                                     {"target", Chip::Game::Target}}};

Chip::Game find_game(const std::string& id) {
  for (const auto& [name, game] : kGameNames) {
    if (name == id) {
      return game;
    }
  }
  return Chip::Game::Tennis;
}

// A switch that a button throws, one press each way.
struct Switch {
  std::size_t button = 0;
  bool held = false;
  bool closed = false;

  // True when it has just been thrown.
  bool sample(const InputFrame& input) {
    const bool down = input.pressed(button);
    const bool thrown = down && !held;
    held = down;
    closed = thrown ? !closed : closed;
    return thrown;
  }
  void sync_state(StateArchive& archive) {
    archive.sync("held", held);
    archive.sync("closed", closed);
  }
};

class Mps7600Game final : public MachineBase {
public:
  explicit Mps7600Game(const CoreCreateParams& params) : Mps7600Game(params, model_of(params)) {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    chip_.run_frame(input_);
    polled_ = true; // the chip looks at every pin in every field
    tone_.play(chip_.sound(), kLineCycles, synth_);
    paint();
    copy_registers();
    advance_clock(frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const bool fifty = chip_.frame_lines() == Chip::kMostLines;
    return {pixels_.data(),
            Chip::kWidth,
            chip_.height(),
            Chip::kWidth,
            fifty ? kVirtualWidth50 : kVirtualWidth60,
            chip_.height(),
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    tone_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mps7600_game", 1, [&] {
      archive.sync("game", game_);
      archive.sync("select_held", select_held_);
      variation_.sync_state(archive);
      manual_.sync_state(archive);
      amateur_a_.sync_state(archive);
      amateur_b_.sync_state(archive);
      for (Paddle& paddle : paddles_) {
        paddle.sync_state(archive);
      }
      chip_.sync_state(archive);
      tone_.sync_state(archive);
    });
    copy_registers();
  }

private:
  static const Model& model_of(const CoreCreateParams& params) {
    return find_model(params.sync_settings.get_string("model"));
  }

  Mps7600Game(const CoreCreateParams& params, const Model& model)
      : MachineBase("MPS 7600 TV game", kClockHz, kLineCycles * Chip(model.mask).frame_lines()), model_(model),
        chip_(model.mask), message_(params.message),
        paddles_{Paddle(controller_, 1, true), Paddle(controller_, 2, false), Paddle(controller_, 3, false),
                 Paddle(controller_, 4, false)} {
    const std::string panel = "Console";
    select_button_ = controller_.add_button("Game Select", panel);
    variation_.button = controller_.add_button("Players", panel);
    manual_.button = controller_.add_button("Manual Serve", panel);
    amateur_a_.button = controller_.add_button("Amateur A", panel);
    amateur_b_.button = controller_.add_button("Amateur B", panel);
    serve_button_ = controller_.add_button("Serve", panel);
    trigger_button_ = controller_.add_button("Gun Trigger", "Light gun");
    gun_x_ = controller_.add_axis("Gun X", {0, kGunMost, kGunMost / 2}, "Light gun");
    gun_y_ = controller_.add_axis("Gun Y", {0, kGunMost, kGunMost / 2}, "Light gun");
    add_power_buttons();

    game_ = find_game(params.sync_settings.get_string("game"));
    variation_.closed = params.sync_settings.get_bool("variation");
    manual_.closed = params.sync_settings.get_bool("manual");
    registers_domain_.rebind(std::span<std::uint8_t>(registers_));
    add_domain(registers_domain_);
    put_settings(params.settings);
    power_on();
    paint();
    copy_registers();
  }

  void power_on() override { chip_.power_on(); }
  void reset_line() override {} // the console's Reset is a pin of the chip, read in sample()

  void sample(const InputFrame& input) {
    const bool select = input.pressed(select_button_);
    if (select && !select_held_) {
      game_ = static_cast<Chip::Game>((static_cast<std::size_t>(game_) + 1) % kGames);
      tell_game();
    }
    select_held_ = select;
    if (variation_.sample(input)) {
      tell_game();
    }
    if (manual_.sample(input)) {
      tell(manual_.closed ? "Manual serve" : "Automatic serve");
    }
    if (amateur_a_.sample(input)) {
      tell(amateur_a_.closed ? "Player A: amateur" : "Player A: expert");
    }
    if (amateur_b_.sample(input)) {
      tell(amateur_b_.closed ? "Player B: amateur" : "Player B: expert");
    }
    input_.game = game_;
    input_.variation = variation_.closed;
    input_.manual = manual_.closed;
    input_.amateur_a = amateur_a_.closed;
    input_.amateur_b = amateur_b_.closed;
    input_.reset = reset_held_;
    input_.serve = input.pressed(serve_button_);
    input_.trigger = input.pressed(trigger_button_);
    input_.gun_x = input.axis(gun_x_) * Chip::kWidth / (kGunMost + 1);
    input_.gun_y = input.axis(gun_y_) * chip_.height() / (kGunMost + 1);
    for (std::size_t player = 0; player < paddles_.size(); ++player) {
      paddles_[player].sample(input);
      input_.paddles[player] = paddles_[player].position();
    }
  }

  void tell(std::string_view text) const {
    if (message_) {
      message_(text);
    }
  }
  void tell_game() const {
    const bool closed = variation_.closed;
    switch (game_) {
    case Chip::Game::Tennis:
      tell(closed ? "Tennis for four" : "Tennis for two");
      break;
    case Chip::Game::Hockey:
      tell(closed ? "Hockey for four" : "Hockey for two");
      break;
    case Chip::Game::Handball:
      tell(closed ? "Handball for one" : "Handball for two");
      break;
    case Chip::Game::Target:
      tell(closed ? "Moving target" : "Flashing target");
      break;
    }
  }

  void paint() {
    const Palette& palette = model_.palettes[static_cast<std::size_t>(chip_.game()) % kGames];
    const auto elements = chip_.elements();
    for (std::size_t dot = 0; dot < elements.size(); ++dot) {
      pixels_[dot] = palette[elements[dot]];
    }
  }

  void copy_registers() {
    for (std::size_t index = 0; index < registers_.size(); ++index) {
      registers_[index] = chip_.peek(index);
    }
  }

  const Model& model_;
  Chip chip_;
  Chip::Input input_{};
  MessageSink message_;
  std::array<Paddle, Chip::kPlayers> paddles_;
  LineTone tone_;

  Chip::Game game_ = Chip::Game::Tennis;
  bool select_held_ = false;
  Switch variation_;
  Switch manual_;
  Switch amateur_a_;
  Switch amateur_b_;
  std::size_t select_button_ = 0;
  std::size_t serve_button_ = 0;
  std::size_t trigger_button_ = 0;
  std::size_t gun_x_ = 0;
  std::size_t gun_y_ = 0;

  std::vector<std::uint32_t> pixels_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Chip::kWidth) * Chip::kMostHeight, kBlack);
  std::array<std::uint8_t, Chip::kRegisters> registers_{};
  ByteSpanDomain registers_domain_{"Registers", {}, false};
};

class Mps7600Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mps7600",
        "",
        "MPS 7600 TV Games",
        "MPS 7600 TV Games",
        "Vitrine contributors",
        "Television games of 1977 on one chip of MOS Technology's: tennis, hockey, handball and "
        "target shooting, as Commodore and others sold them.",
        "Commodore, Radofin and others",
        1977};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "none: the game is in the chip", "MOS MPS 7600-001, colour",
         "in the chip, 1 bit", "none beside the chip", "built in"},
        {"tvg2000k", "", "MOS MPS 7601-001, colour", "", "", ""},
        {"tvg3000h", "", "MOS M5601, colour", "", "", ""}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The console: the chip's version and the colours it is given.", "tvg2000k",
                      {{"tvg2000k", "Commodore TV Game 2000K"},
                       {"tvg3000h", "Commodore TV Game 3000H"},
                       {"sc8000", "Radofin SC Eight Thousand"},
                       {"vs7", "Video Sports VS-7"}});
      schema.add_enum("game", "Game at the start",
                      "Where the game switch stands when the console is turned on. Game Select moves it on.", "tennis",
                      {{"tennis", "Tennis"}, {"hockey", "Hockey"}, {"handball", "Handball"}, {"target", "Target"}});
      schema.add_bool("variation", "Second form at the start",
                      "Where the Players switch stands: tennis and hockey for four, handball for one, a target that "
                      "moves.",
                      false);
      schema.add_bool("manual", "Manual serve at the start",
                      "Where the serve switch stands: the Serve button serves, not the console.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's loudspeaker.", 40, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P2 Up", "W, Pad2 Up, Pad2 LStickUp"},
            {"P2 Down", "S, Pad2 Down, Pad2 LStickDown"},
            {"P3 Up", "I, Pad3 Up, Pad3 LStickUp"},
            {"P3 Down", "K, Pad3 Down, Pad3 LStickDown"},
            {"P4 Up", "T, Pad4 Up, Pad4 LStickUp"},
            {"P4 Down", "G, Pad4 Down, Pad4 LStickDown"},
            {"Game Select", "1, Pad1 Back"},
            {"Players", "2, Pad1 Y"},
            {"Manual Serve", "3, Pad1 X"},
            {"Amateur A", "4, Pad1 LB"},
            {"Amateur B", "5, Pad1 RB"},
            {"Serve", "Space, Pad1 A, Pad2 A"},
            {"Gun Trigger", "Mouse Left"},
            {"Reset", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mps7600Game>(params);
  }
};

} // namespace

const emu::CoreFactory& mps7600_factory() {
  static const Mps7600Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
