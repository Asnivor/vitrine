// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The home "Pong" consoles that General Instrument's one-chip TV game built: the AY-3-8500 (625 lines) and
// AY-3-8500-1 (525 lines), which make tennis, soccer (hockey), squash, practice and two rifle games, and the
// AY-3-8550 / AY-3-8550-1 that add horizontal bat motion. There is no processor: the chip (devices/games/ay38500)
// counts the raster, moves the ball, scores and makes its three tones, and the console mixes its video pins into a
// monochrome picture (or, with the AY-3-8515 colour converter, into the four colours of its table).
//
// The picture is the whole raster less blanking: lines 0 to 305 (625) or 257 (525) and clocks 0 to 115 (58 us) of
// each line, each clock two pixels wide. The sound is the chip's square-wave pin through StereoSynth.
//
// Models: Coleco's Telstar (AY-3-8500-1, tennis, hockey, handball and three skill levels), Binatone's TV Master MK 6
// and Unisonic's Tournament 2000 (625 and 525 lines) with six games, a colour console with the AY-3-8515, and two-axis
// consoles with the AY-3-8550. See docs/pong.md for what the references support and what they don't.

#include "cores/pong/pong.h"

#include "cores/shared/machine_base.h"
#include "devices/games/ay38500/ay38500.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Ay38500;

constexpr int kAxisMax = 1000;
constexpr int kAxisMid = 500;
constexpr int kPaddleStep = 25;                      // one frame's travel while a paddle button is held
constexpr int kClockPixels = 2;                      // each 0.497 us clock is two pixels wide
constexpr int kActiveClocks = Ay38500::kRetraceClock; // 58 us of each 64 us line is picture
constexpr int kMaxActiveLines = Ay38500::kBlankLine625;

enum class Model : std::uint8_t { kTelstar, kSix625, kSix525, kColour525, kTwoAxis525, kTwoAxis625 };

struct ModelSpec {
  Model model = Model::kSix625;
  Ay38500::Lines lines = Ay38500::Lines::k625;
  bool two_axis = false;
  bool colour = false;     // the AY-3-8515 colour converter's palette
  bool skill = false;      // Coleco Telstar's three-position skill switch
  bool rifle = false;      // the two rifle games, with the shot and gun controls
  bool horizontal = false; // the AY-3-8550's horizontal bat motion, on at power-on
  std::array<Ay38500::Game, 6> games{};
  int game_count = 0;
};

constexpr std::array<Ay38500::Game, 6> kSixGames = {Ay38500::Game::kTennis,   Ay38500::Game::kSoccer,
                                                    Ay38500::Game::kSquash,   Ay38500::Game::kPractice,
                                                    Ay38500::Game::kRifle1,   Ay38500::Game::kRifle2};

ModelSpec spec_for(std::string_view name) {
  ModelSpec spec;
  if (name == "telstar") {
    spec.model = Model::kTelstar;
    spec.lines = Ay38500::Lines::k525;
    spec.skill = true;
    spec.games = {Ay38500::Game::kTennis, Ay38500::Game::kSoccer, Ay38500::Game::kSquash};
    spec.game_count = 3;
  } else if (name == "six525") {
    spec.model = Model::kSix525;
    spec.lines = Ay38500::Lines::k525;
    spec.rifle = true;
    spec.games = kSixGames;
    spec.game_count = 6;
  } else if (name == "colour525") {
    spec.model = Model::kColour525;
    spec.lines = Ay38500::Lines::k525;
    spec.colour = true;
    spec.games = {Ay38500::Game::kTennis, Ay38500::Game::kSoccer, Ay38500::Game::kSquash,
                  Ay38500::Game::kPractice};
    spec.game_count = 4;
  } else if (name == "twaxis525") {
    spec.model = Model::kTwoAxis525;
    spec.lines = Ay38500::Lines::k525;
    spec.two_axis = true;
    spec.rifle = true;
    spec.horizontal = true;
    spec.games = kSixGames;
    spec.game_count = 6;
  } else if (name == "twaxis625") {
    spec.model = Model::kTwoAxis625;
    spec.lines = Ay38500::Lines::k625;
    spec.two_axis = true;
    spec.rifle = true;
    spec.horizontal = true;
    spec.games = kSixGames;
    spec.game_count = 6;
  } else { // six625, the default
    spec.model = Model::kSix625;
    spec.lines = Ay38500::Lines::k625;
    spec.rifle = true;
    spec.games = kSixGames;
    spec.game_count = 6;
  }
  return spec;
}

ModelSpec spec_of(const SettingsValues& sync) { return spec_for(sync.get_string("model")); }

int line_count_of(const ModelSpec& spec) {
  return spec.lines == Ay38500::Lines::k625 ? Ay38500::kLines625 : Ay38500::kLines525;
}

// The AY-3-8515 colour converter's table (page 25): background, field, right player, left player; the ball is
// always white. The named NTSC colours are approximated in RGB.
constexpr std::uint32_t kBlack = 0xFF000000u, kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kGreen = 0xFF00C000u, kYellow = 0xFFF0E000u, kMagenta = 0xFFD000C0u;
constexpr std::uint32_t kBlue = 0xFF0040D0u, kCyan = 0xFF00C8E0u, kDarkBlue = 0xFF1010A0u;
constexpr std::uint32_t kRed = 0xFFE02020u, kLightRed = 0xFFE88070u, kBrown = 0xFF9A5A20u;
constexpr std::uint32_t kCyanGreen = 0xFF20B090u;

struct Colours {
  std::uint32_t background = kBlack;
  std::uint32_t field = kBlack;
  std::uint32_t right = kWhite;
  std::uint32_t left = kWhite;
};

Colours colours_for(Ay38500::Game game) {
  switch (game) {
  case Ay38500::Game::kTennis:
    return {kGreen, kYellow, kMagenta, kBlue};
  case Ay38500::Game::kSoccer:
    return {kBlue, kCyan, kDarkBlue, kRed};
  case Ay38500::Game::kSquash:
    return {kMagenta, kLightRed, kBlue, kYellow};
  default: // practice
    return {kCyanGreen, kGreen, kBrown, kBlue};
  }
}

} // namespace

class PongCore final : public MachineBase {
public:
  explicit PongCore(const CoreCreateParams& params)
      : MachineBase("Pong consoles", Ay38500::kClockHz, line_count_of(spec_of(params.sync_settings)) * 128),
        spec_(spec_of(params.sync_settings)), chip_(spec_.lines, spec_.two_axis), line_count_(line_count_of(spec_)),
        width_(kActiveClocks * kClockPixels),
        active_lines_(spec_.lines == Ay38500::Lines::k625 ? Ay38500::kBlankLine625 : Ay38500::kBlankLine525),
        framebuffer_(static_cast<std::size_t>(kActiveClocks * kClockPixels) * kMaxActiveLines, kBlack) {
    add_power_buttons();
    paddle1_ = controller_.add_axis("P1 Paddle", {0, kAxisMax, kAxisMid}, "Paddles");
    paddle2_ = controller_.add_axis("P2 Paddle", {0, kAxisMax, kAxisMid}, "Paddles");
    if (spec_.two_axis) {
      paddle1_x_ = controller_.add_axis("P1 Paddle X", {0, kAxisMax, kAxisMid}, "Paddles");
      paddle2_x_ = controller_.add_axis("P2 Paddle X", {0, kAxisMax, kAxisMid}, "Paddles");
    }
    if (spec_.rifle) {
      gun_x_ = controller_.add_axis("P1 Gun X", {0, kAxisMax, 0}, "Gun");
      gun_y_ = controller_.add_axis("P1 Gun Y", {0, kAxisMax, 0}, "Gun");
    }
    paddle1_up_ = controller_.add_button("P1 Paddle Up", "Paddles");
    paddle1_down_ = controller_.add_button("P1 Paddle Down", "Paddles");
    paddle2_up_ = controller_.add_button("P2 Paddle Up", "Paddles");
    paddle2_down_ = controller_.add_button("P2 Paddle Down", "Paddles");
    game_select_ = controller_.add_button("Game Select", "Switches");
    serve_ = controller_.add_button("Serve", "Switches");
    serve_mode_ = controller_.add_button("Serve Mode", "Switches");
    if (spec_.skill) {
      skill_level_button_ = controller_.add_button("Skill Level", "Switches");
    } else {
      bat_size_ = controller_.add_button("Bat Size", "Switches");
      ball_speed_ = controller_.add_button("Ball Speed", "Switches");
      ball_angles_ = controller_.add_button("Ball Angles", "Switches");
    }
    if (spec_.two_axis) {
      horizontal_button_ = controller_.add_button("Horizontal Motion", "Switches");
    }
    if (spec_.rifle) {
      fire_ = controller_.add_button("Fire", "Gun");
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    poll(input);
    int at = 0;
    for (int line = 0; line < line_count_; ++line) {
      const bool visible_line = line < active_lines_;
      for (int clock = 0; clock < Ay38500::kClocksPerLine; ++clock) {
        const std::uint8_t pins = chip_.clock();
        if (flags.render_video && visible_line && clock < kActiveClocks) {
          const std::uint32_t colour = colour_of(pins);
          const std::size_t base = static_cast<std::size_t>(line) * static_cast<std::size_t>(width_) +
                                   static_cast<std::size_t>(clock) * kClockPixels;
          framebuffer_[base] = colour;
          framebuffer_[base + 1] = colour;
        }
        const bool sound_high = (pins & Ay38500::kSoundBit) != 0;
        if (sound_high != sound_high_) {
          const int delta = sound_high ? amplitude_ : -amplitude_;
          synth_.add_delta(static_cast<std::uint32_t>(at), delta, delta);
          sound_high_ = sound_high;
        }
        advance_clock(1);
        ++at;
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), width_, active_lines_, width_, virtual_width(), active_lines_, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    amplitude_ = static_cast<int>(settings.get_int("volume")) * 32767 / 100 / 2;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pong", 1, [&] {
      chip_.sync_state(archive);
      archive.sync("model", model_);
      archive.sync("game_index", game_index_);
      archive.sync("bat_large", bat_large_);
      archive.sync("ball_fast", ball_fast_);
      archive.sync("four_angles", four_angles_);
      archive.sync("auto_serve", auto_serve_);
      archive.sync("skill", skill_);
      archive.sync("horizontal_motion", horizontal_motion_);
      archive.sync("paddle1", paddle1_value_);
      archive.sync("paddle2", paddle2_value_);
      archive.sync("paddle1_x", paddle1_x_value_);
      archive.sync("paddle2_x", paddle2_x_value_);
      archive.sync("sound_high", sound_high_);
      archive.sync("was_game_select", was_game_select_);
      archive.sync("was_serve_mode", was_serve_mode_);
      archive.sync("was_skill", was_skill_);
      archive.sync("was_bat_size", was_bat_size_);
      archive.sync("was_ball_speed", was_ball_speed_);
      archive.sync("was_ball_angles", was_ball_angles_);
      archive.sync("was_horizontal", was_horizontal_);
      archive.sync("was_fire", was_fire_);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    model_ = spec_.model;
    game_index_ = 0;
    bat_large_ = true;
    ball_fast_ = false;
    four_angles_ = false;
    auto_serve_ = true;
    skill_ = 0;
    horizontal_motion_ = spec_.horizontal;
    paddle1_value_ = kAxisMid;
    paddle2_value_ = kAxisMid;
    paddle1_x_value_ = kAxisMid;
    paddle2_x_value_ = kAxisMid;
    was_game_select_ = false;
    was_serve_mode_ = false;
    was_skill_ = false;
    was_bat_size_ = false;
    was_ball_speed_ = false;
    was_ball_angles_ = false;
    was_horizontal_ = false;
    was_fire_ = false;
    sound_high_ = false;
    apply_skill();
    push_switches();
    chip_.set_game(spec_.games[0]);
    chip_.power_on();
    std::fill(framebuffer_.begin(), framebuffer_.end(), kBlack);
  }

  void reset_line() override { chip_.reset_game(); }

  // Coleco Telstar's three skill levels: 1 large bats, slow ball, two angles; 2 small bats, slow ball, four
  // angles; 3 small bats, fast ball, four angles. (The reference gives the number of levels, not their mapping.)
  void apply_skill() {
    if (!spec_.skill) {
      return;
    }
    bat_large_ = skill_ == 0;
    ball_fast_ = skill_ == 2;
    four_angles_ = skill_ != 0;
  }

  void push_switches() {
    chip_.set_bat_size(bat_large_);
    chip_.set_ball_speed(ball_fast_);
    chip_.set_four_angles(four_angles_);
    chip_.set_automatic_serve(auto_serve_);
    chip_.set_horizontal_motion(horizontal_motion_);
    chip_.set_bat_horizontal(paddle1_x_value_, paddle2_x_value_);
  }

  // ---- input ----
  void poll(const InputFrame& input) {
    polled_ = true;
    // The paddles: an analogue position when one is driven (not the neutral middle), and the keys or pad's up
    // and down buttons move it.
    if (input.axis(paddle1_) != kAxisMid) {
      paddle1_value_ = input.axis(paddle1_);
    }
    if (input.axis(paddle2_) != kAxisMid) {
      paddle2_value_ = input.axis(paddle2_);
    }
    if (input.pressed(paddle1_up_)) {
      paddle1_value_ += kPaddleStep;
    }
    if (input.pressed(paddle1_down_)) {
      paddle1_value_ -= kPaddleStep;
    }
    if (input.pressed(paddle2_up_)) {
      paddle2_value_ += kPaddleStep;
    }
    if (input.pressed(paddle2_down_)) {
      paddle2_value_ -= kPaddleStep;
    }
    paddle1_value_ = std::clamp(paddle1_value_, 0, kAxisMax);
    paddle2_value_ = std::clamp(paddle2_value_, 0, kAxisMax);
    if (spec_.two_axis) {
      paddle1_x_value_ = std::clamp(input.axis(paddle1_x_), 0, kAxisMax);
      paddle2_x_value_ = std::clamp(input.axis(paddle2_x_), 0, kAxisMax);
    }

    const auto edge = [&](std::size_t button, bool& was) {
      const bool now = input.pressed(button);
      const bool rising = now && !was;
      was = now;
      return rising;
    };
    const bool select = edge(game_select_, was_game_select_);
    if (select) {
      game_index_ = (game_index_ + 1) % spec_.game_count;
    }
    if (spec_.skill) {
      if (edge(skill_level_button_, was_skill_)) {
        skill_ = (skill_ + 1) % 3;
        apply_skill();
      }
    } else {
      if (edge(bat_size_, was_bat_size_)) {
        bat_large_ = !bat_large_;
      }
      if (edge(ball_speed_, was_ball_speed_)) {
        ball_fast_ = !ball_fast_;
      }
      if (edge(ball_angles_, was_ball_angles_)) {
        four_angles_ = !four_angles_;
      }
    }
    if (edge(serve_mode_, was_serve_mode_)) {
      auto_serve_ = !auto_serve_;
    }
    if (spec_.two_axis && edge(horizontal_button_, was_horizontal_)) {
      horizontal_motion_ = !horizontal_motion_;
    }
    push_switches();
    if (select) {
      chip_.set_game(spec_.games[static_cast<std::size_t>(game_index_)]);
    }

    // The bat positions: one RC one-shot a frame gives each bat its line from the paddle's axis.
    const int top = chip_.top_boundary();
    const int height = bat_large_ ? Ay38500::kBatHeightLarge : Ay38500::kBatHeightSmall;
    const int bottom = chip_.bottom_boundary() + 2 - height;
    const auto bat_line = [&](int value) {
      // axis 0 is the bottom of the travel, kAxisMax the top
      return bottom - (value * (bottom - top) + kAxisMax / 2) / kAxisMax;
    };
    // In practice the chip uses only its right bat input: the first paddle plays the single bat.
    const bool practice = chip_.game() == Ay38500::Game::kPractice;
    chip_.set_bat_lines(bat_line(paddle1_value_), bat_line(practice ? paddle1_value_ : paddle2_value_));

    chip_.set_serve(input.pressed(serve_));
    if (spec_.rifle) {
      const bool fire = input.pressed(fire_);
      const bool fire_edge = fire && !was_fire_;
      was_fire_ = fire;
      // The rifle circuit pulses the hit pin when the sights (the pointer over the picture) are on the target.
      const int gun_clock = input.axis(gun_x_) * Ay38500::kRetraceClock / kAxisMax;
      const int gun_line = input.axis(gun_y_) * active_lines_ / kAxisMax;
      chip_.set_shot(fire_edge);
      chip_.set_hit(fire_edge && chip_.target_under(gun_clock, gun_line));
    }
  }

  // ---- the picture ----
  [[nodiscard]] std::uint32_t colour_of(std::uint8_t pins) const {
    if (!spec_.colour) {
      // Black and white: the pins summed, as the modulator sees them: any video pin makes white.
      constexpr std::uint8_t kVideo = Ay38500::kBallBit | Ay38500::kLeftPlayerBit | Ay38500::kRightPlayerBit |
                                      Ay38500::kScoreFieldBit | Ay38500::kCompositeBit;
      return (pins & kVideo) != 0 ? kWhite : kBlack;
    }
    const Colours colours = colours_for(chip_.game());
    if ((pins & Ay38500::kBallBit) != 0) {
      return kWhite; // the ball (and the rifle target) is always white
    }
    // On the 8500, the left player pin is the bats and the score and field pin is the field and score.
    if ((pins & Ay38500::kLeftPlayerBit) != 0) {
      return colours.left;
    }
    if ((pins & Ay38500::kRightPlayerBit) != 0) {
      return colours.right;
    }
    if ((pins & Ay38500::kScoreFieldBit) != 0) {
      return colours.field;
    }
    return colours.background;
  }

  [[nodiscard]] int virtual_width() const {
    // The active raster shown on a 4:3 television, as its full frame would be: 4/3 of the height times the share
    // of a line and of the frame that is shown.
    return (4 * kActiveClocks * line_count_) / (3 * Ay38500::kClocksPerLine);
  }

  ModelSpec spec_;
  Ay38500 chip_;
  const int line_count_;
  const int width_;
  const int active_lines_;
  std::vector<std::uint32_t> framebuffer_;

  Model model_ = Model::kSix625;
  int game_index_ = 0;
  bool bat_large_ = true;
  bool ball_fast_ = false;
  bool four_angles_ = false;
  bool auto_serve_ = true;
  int skill_ = 0;
  bool horizontal_motion_ = false;
  int paddle1_value_ = kAxisMid;
  int paddle2_value_ = kAxisMid;
  int paddle1_x_value_ = kAxisMid;
  int paddle2_x_value_ = kAxisMid;
  int amplitude_ = 0;
  bool sound_high_ = false;
  bool was_game_select_ = false;
  bool was_serve_mode_ = false;
  bool was_skill_ = false;
  bool was_bat_size_ = false;
  bool was_ball_speed_ = false;
  bool was_ball_angles_ = false;
  bool was_horizontal_ = false;
  bool was_fire_ = false;

  std::size_t paddle1_ = 0, paddle2_ = 0, paddle1_x_ = 0, paddle2_x_ = 0;
  std::size_t gun_x_ = 0, gun_y_ = 0;
  std::size_t paddle1_up_ = 0, paddle1_down_ = 0, paddle2_up_ = 0, paddle2_down_ = 0;
  std::size_t game_select_ = 0, serve_ = 0, serve_mode_ = 0, skill_level_button_ = 0;
  std::size_t bat_size_ = 0, ball_speed_ = 0, ball_angles_ = 0, horizontal_button_ = 0, fire_ = 0;
};

namespace {

class PongFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model"); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pong",
                                "",
                                "Pong consoles",
                                "Pong consoles",
                                "Vitrine contributors",
                                "General Instrument's AY-3-8500 one-chip Pong consoles: Coleco's Telstar and the "
                                "six-game, colour and two-axis sets built round it.",
                                "General Instrument",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "none (one game chip does everything)", "", "none", "none", "none (the games are in the chip)"},
        {"telstar", "", "AY-3-8500-1, 525 lines, 128 clocks a line, black and white: tennis, hockey, handball",
         "AY-3-8500 tone generator (488, 976 and 1950 Hz)", "", ""},
        {"six625", "", "AY-3-8500, 625 lines, 128 clocks a line, black and white: six games",
         "AY-3-8500 tone generator (488, 976 and 1950 Hz)", "", ""},
        {"six525", "", "AY-3-8500-1, 525 lines, 128 clocks a line, black and white: six games",
         "AY-3-8500 tone generator (488, 976 and 1950 Hz)", "", ""},
        {"colour525", "", "AY-3-8500-1 and AY-3-8515 colour converter, 525 lines, four colours: four games",
         "AY-3-8500 tone generator (488, 976 and 1950 Hz)", "", ""},
        {"twaxis525", "", "AY-3-8550-1, 525 lines, horizontal bat motion, black and white, composite output",
         "AY-3-8550 tone generator (488, 976 and 1950 Hz)", "", ""},
        {"twaxis625", "", "AY-3-8550, 625 lines, horizontal bat motion, black and white, composite output",
         "AY-3-8550 tone generator (488, 976 and 1950 Hz)", "", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The console built round the chip.", "six625",
                      {{"telstar", "Coleco Telstar (three games, 525 lines)"},
                       {"six625", "Binatone TV Master MK 6 (six games, 625 lines)"},
                       {"six525", "Unisonic Tournament 2000 (six games, 525 lines)"},
                       {"colour525", "Colour console (four games, 525 lines)"},
                       {"twaxis525", "Two-axis console (six games, 525 lines)"},
                       {"twaxis625", "Two-axis console (six games, 625 lines)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The three tones the chip makes.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {
        {"P1 Paddle Up", "Pad1 Up, Pad1 LStickUp, W"},
        {"P1 Paddle Down", "Pad1 Down, Pad1 LStickDown, S"},
        {"P2 Paddle Up", "Pad2 Up, Pad2 LStickUp, Up"},
        {"P2 Paddle Down", "Pad2 Down, Pad2 LStickDown, Down"},
        {"Game Select", "Tab, Pad1 X, Pad1 Back, Mouse Middle"},
        {"Serve", "Space, Pad1 A, Pad1 Start, Mouse Left"},
        {"Serve Mode", "M, Pad1 B"},
        {"Bat Size", "B, Pad1 Y"},
        {"Ball Speed", "V, Pad1 RB"},
        {"Ball Angles", "C, Pad1 LB"},
        {"Skill Level", "K, Pad1 Y"},
        {"Horizontal Motion", "H, Pad1 Right"},
        {"Fire", "F, Pad1 A, Mouse Left"},
        {"Reset", "R, Pad1 LStick, Mouse Right"},
    };
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<PongCore>(params);
  }
};

} // namespace

const emu::CoreFactory& pong_factory() {
  static const PongFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
