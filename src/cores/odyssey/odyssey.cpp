// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/odyssey/odyssey.h"

#include "cores/odyssey/overlay.h"
#include "cores/shared/machine_base.h"
#include "devices/video/crt_monitor/crt_monitor.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using namespace odyssey;

constexpr int kLine = 640;
constexpr int kSync = 47;

bool spanish(const CoreCreateParams& params) { return params.sync_settings.get_string("model") == "overkal"; }

int lines(const CoreCreateParams& params) { return spanish(params) ? 312 : 262; }

int pixel_clock(const CoreCreateParams& params) { return lines(params) * kLine * (spanish(params) ? 50 : 60); }

struct Dial {
  const char* name;
  const char* decrease;
  const char* increase;
};

constexpr Dial kDials[] = {{"P1 Horizontal", "A, Pad1 LStickLeft", "D, Pad1 LStickRight"},
                           {"P1 Vertical", "W, Pad1 LStickUp", "S, Pad1 LStickDown"},
                           {"P1 English", "Q, Pad1 RStickUp", "E, Pad1 RStickDown"},
                           {"P2 Horizontal", "Left, Pad2 LStickLeft", "Right, Pad2 LStickRight"},
                           {"P2 Vertical", "Up, Pad2 LStickUp", "Down, Pad2 LStickDown"},
                           {"P2 English", "K, Pad2 RStickUp", "L, Pad2 RStickDown"},
                           {"Speed", "Z, Pad1 RStickLeft", "X, Pad1 RStickRight"},
                           {"Center", "N, Pad2 RStickLeft", "M, Pad2 RStickRight"}};

// The TV is clocked even on discarded frames. The rifle sees the beam before the plastic film.
class Odyssey final : public MachineBase {
public:
  explicit Odyssey(const CoreCreateParams& params)
      : MachineBase("Odyssey", pixel_clock(params), kLine * lines(params)),
        tv_(devices::CrtMonitor::Profile::tv({clock_hz_, kLine, lines(params), kSync, spanish(params), 90, 530,
                                              spanish(params) ? 20 : 16, spanish(params) ? 288 : 243})),
        display_(tv_.picture().size()), film_(display_.size()) {
    const auto& sync = params.sync_settings;
    controls_.overkal = spanish(params);
    controls_.revised = sync.get_string("model") == "bk12";
    controls_.width = static_cast<int>(sync.get_int("width"));
    controls_.height = static_cast<int>(sync.get_int("height"));
    cards_[0] = Card(sync.get_string("links"));
    for (int i = 1; i <= 12; ++i) {
      cards_[i] = numbered_card(i);
    }
    selected_ = static_cast<int>(sync.get_int("card"));
    if (controls_.overkal && (selected_ < 1 || selected_ > 6)) {
      selected_ = 1;
    }
    for (int i = 0; i < KnobCount; ++i) {
      const std::string name = kDials[i].name;
      controller_.add_axis(name, {0, 1000, controls_.knobs[i]}, "Knobs");
      controller_.add_button(name + " -", "Knobs");
      controller_.add_button(name + " +", "Knobs");
    }
    pointer_ = controller_.add_axis("Pointer X", {0, 1000, 500}, "Pointer");
    controller_.add_axis("Pointer Y", {0, 1000, 500}, "Pointer");
    drag_ = controller_.add_button("Move P1", "Pointer");
    controller_.add_button("Move P2", "Pointer");
    controller_.add_button("Set English", "Pointer");
    controller_.add_button("Set Console", "Pointer");
    trigger_ = controller_.add_button("Trigger", "Rifle");
    first_reset_ = controller_.add_button("P1 Reset", "Controls");
    second_reset_ = controller_.add_button("P2 Reset", "Controls");
    card_button_ = controller_.add_button("Custom Card", "Cards");
    for (int i = 1; i <= 12; ++i) {
      controller_.add_button("Card " + std::to_string(i), "Cards");
    }
    add_power_buttons();
    put_settings(params.settings);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    polled_ = true;
    for (int i = controls_.overkal ? 1 : 0; i <= (controls_.overkal ? 6 : 12); ++i) {
      if (input.pressed(card_button_ + i) && selected_ != i) {
        selected_ = i;
        circuit_ = {}; // removing the card opens the battery circuit
      }
    }
    const auto& card = cards_[selected_];
    read_controls(input);
    const bool trigger = input.pressed(trigger_);
    const bool shoot = trigger && !held_ && card.feeds(24);
    held_ = trigger;
    tv_.aim_light_gun(shoot ? input.axis(pointer_) : -1, input.axis(pointer_ + 1), 1000);
    tv_.light_gun_strobe = false;
    for (int line = 0; line < frame_cycles_ / kLine; ++line) {
      std::array<int, kLine> light{};
      for (const auto& spot : circuit_.scan(card, controls_, line)) {
        if (spot.active(line)) {
          const int left = std::max(kSync, (spot.x - spot.width / 2) / 256);
          const int end = std::min(kLine, (spot.x + spot.width / 2) / 256 + 1);
          for (int x = left; x < end; ++x) {
            light[x] = std::max(light[x], spot.coverage(x * 256));
          }
        }
      }
      std::array<std::uint32_t, kLine> dots;
      for (int x = 0; x < kLine; ++x) {
        dots[x] = 0xff000000u | static_cast<std::uint32_t>(std::min(light[x], 255)) * 0x10101u;
      }
      tv_.video_line(dots.data(), kLine, 0, kSync, line < 3, flags.render_video);
      if (shoot && tv_.light_gun_strobe) {
        circuit_.crowbar = true;
      }
    }
    tv_.end_frame();
    if (flags.render_video && overlay_) {
      for (std::size_t i = 0; i < display_.size(); ++i) {
        display_[i] = tv_.picture()[i] | film_[i];
      }
    }
    advance_clock(frame_cycles_);
    return end_frame(flags);
  }

  VideoView video() const override {
    return {overlay_ ? display_.data() : tv_.picture().data(), tv_.width(), tv_.height(), tv_.width(), 640, 480, 2};
  }

  void put_settings(const SettingsValues& settings) override {
    const auto& game = settings.get_string("overlay");
    overlay_ = game != "off";
    draw_overlay(game, film_, tv_.width(), tv_.height());
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("odyssey", 1, [&] {
      archive.sync("card", selected_);
      archive.sync("trigger", held_);
      for (int i = 0; i < KnobCount; ++i) {
        archive.sync(kDials[i].name, controls_.knobs[i]);
        archive.sync(std::string(kDials[i].name) + " axis", last_[i]);
      }
      circuit_.sync(archive);
      tv_.sync_state(archive);
    });
  }

private:
  void power_on() override {
    circuit_ = {};
    held_ = false;
    tv_.reset();
  }

  void reset_line() override { circuit_.reset(false); }

  void read_controls(const InputFrame& input) {
    auto& knob = controls_.knobs;
    for (int i = 0; i < KnobCount; ++i) {
      if (input.axis(i) != last_[i]) {
        last_[i] = input.axis(i);
        knob[i] = std::clamp(last_[i], 0, 1000);
      }
      const int direction = input.pressed(2 * i + 1) - input.pressed(2 * i);
      knob[i] = std::clamp(knob[i] + 12 * direction, 0, 1000);
    }
    const int x = std::clamp(input.axis(pointer_), 0, 1000);
    const int y = std::clamp(input.axis(pointer_ + 1), 0, 1000);
    if (input.pressed(drag_) && !cards_[selected_].feeds(24)) {
      knob[Horizontal1] = x;
      knob[Vertical1] = y;
    }
    if (input.pressed(drag_ + 1)) {
      knob[Horizontal2] = x;
      knob[Vertical2] = y;
    }
    if (input.pressed(drag_ + 2)) {
      knob[English1] = x;
      knob[English2] = y;
    }
    if (input.pressed(drag_ + 3)) {
      knob[Speed] = x;
      knob[Centre] = y;
    }
    if (input.pressed(first_reset_) || input.pressed(second_reset_)) {
      circuit_.reset(input.pressed(second_reset_));
      const auto& card = cards_[selected_];
      if (card.joins(26, 38)) {
        circuit_.roulette_x = 0;
      }
      if (card.joins(3, 9) && input.pressed(first_reset_)) {
        circuit_.roulette_y = 0;
      }
    }
  }

  devices::CrtMonitor tv_;
  std::vector<std::uint32_t> display_, film_;
  bool overlay_ = false;
  Controls controls_;
  std::array<int, KnobCount> last_ = controls_.knobs;
  std::array<Card, 13> cards_;
  Circuit circuit_;
  int selected_ = 1;
  bool held_ = false;
  std::size_t pointer_, drag_, trigger_, first_reset_, second_reset_, card_button_;
};

class OdysseyFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"odyssey",
                                "",
                                "Odyssey",
                                "Odyssey",
                                "Vitrine contributors",
                                "The first home games console. The Magnavox 1TL200, BK12 and ITT Odyssee use cards "
                                "to connect four spots of light. The Spanish Overkal uses buttons.",
                                "Magnavox",
                                1972};
    return kInfo;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"odyssey", "none", "703493-2 spot generators, monochrome TV", "none", "none", "jumper cards"},
        {"bk12", "none", "703493-3 spot generators, monochrome TV", "none", "none", "jumper cards"},
        {"overkal", "none", "Discrete spot generators, monochrome TV", "none", "none", "game switches"},
        {"odyssee", "none", "703493-2 spot generators, monochrome TV", "none", "none", "jumper cards"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "odyssey",
                      {{"odyssey", "Magnavox Odyssey 1TL200"},
                       {"bk12", "Magnavox Odyssey 1TL200BK12"},
                       {"odyssee", "ITT Schaub-Lorenz Odyssee"},
                       {"overkal", "Inter Electrónica Overkal"}});
      schema.add_int("card", "Game card", "0 uses your own links. Change cards during play with the number keys.", 1, 0,
                     12);
      schema.add_string("links", "Custom card", "Join pins with a dash. Separate groups with a semicolon.", "2-4;6-8");
      schema.add_int("width", "Width trim (kilohms)", "Resistance added to each width control.", 5, 0, 50);
      schema.add_int("height", "Height trim (kilohms)", "Resistance added to the player and ball height controls.", 2,
                     0, 15);
      return schema;
    }();
    return kSchema;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("overlay", "Screen overlay", "Choose the matching card separately. Off gives a bare TV picture.",
                      "off",
                      {{"off", "Off"},
                       {"table", "Table Tennis (1)"},
                       {"hockey", "Hockey (3)"},
                       {"football", "Football (3 and 4)"},
                       {"ski", "Ski (2)"},
                       {"simon", "Simon Says (2)"},
                       {"cat", "Cat and Mouse (4)"},
                       {"house", "Haunted House (4)"},
                       {"sub", "Submarine (5)"},
                       {"roulette", "Roulette (6)"},
                       {"analogic", "Analogic (3)"},
                       {"states", "States (6)"},
                       {"tennis", "Tennis (3)"}});
      return schema;
    }();
    return kSchema;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys = {{"P1 Reset", "Space, Pad1 A"},
                                               {"P2 Reset", "Return, Pad2 A"},
                                               {"Move P1", "Mouse Left"},
                                               {"Move P2", "Mouse Right"},
                                               {"Set English", "Mouse Middle"},
                                               {"Set Console", "Mouse X1"},
                                               {"Trigger", "Mouse Left, Pad1 B"},
                                               {"Custom Card", "C"},
                                               {"Card 11", "-"},
                                               {"Card 12", "="}};
    for (int i = 1; i <= 10; ++i) {
      keys["Card " + std::to_string(i)] = std::to_string(i % 10);
    }
    for (const auto& dial : kDials) {
      keys[std::string(dial.name) + " -"] = dial.decrease;
      keys[std::string(dial.name) + " +"] = dial.increase;
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Odyssey>(params);
  }
};

} // namespace

const emu::CoreFactory& odyssey_factory() {
  static const OdysseyFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
