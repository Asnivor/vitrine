// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/handhelds/handheld.h"

#include <bit>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::handhelds {
namespace {

constexpr int kFullVolume = 100;
constexpr int kLoudest = 12000;

} // namespace

HandheldMachine::HandheldMachine(const Game& game, emu::MessageSink message)
    : MachineBase(std::string(game.name), game.clock_hz, game.clock_hz / kFramesASecond), game_(game),
      message_(std::move(message)), panel_(game.width, game.height, game.behind), meter_(game.grids, game.share),
      cycles_(game.cycles), shown_(game.grids * 2), display_domain_("Display", std::span(shown_), false) {
  if (game.buttons.size() > kMostButtons || game.switches.size() > kMostSwitches) {
    throw std::logic_error("A handheld game with more buttons than there is room for.");
  }
  for (const Button& button : game.buttons) {
    button_ids_.push_back(controller_.add_button(button.control, "Game"));
  }
  for (const Switch& item : game.switches) {
    switch_ids_.push_back(controller_.add_button(item.control, "Switches"));
  }
  add_power_buttons();
  for (std::size_t index = 0; index < game.switches.size(); ++index) {
    stand_[index] = game.switches[index].first;
  }
  show_as(game);
  close_contacts();
  offer<emu::OnScreenKeyboard>(*this);
}

void HandheldMachine::show_as(const Game& face) {
  panel_ = Panel(face.width, face.height, face.behind);
  if (face.draw) {
    face.draw(panel_.surface());
  }
  panel_.finish(face.lights, face.buttons, face.switches);
}

void HandheldMachine::put_settings(const emu::SettingsValues& settings) {
  volume_ = static_cast<int>(settings.get_int("volume"));
  play(speaker_);
}

void HandheldMachine::begin_handheld_frame(const emu::InputFrame& input) {
  sample(input);
  begin_frame(input);
}

emu::FrameResult HandheldMachine::end_handheld_frame(emu::RunFlags flags) {
  meter_.end_frame(clock_, frame_cycles_);
  for (std::size_t grid = 0; grid < game_.grids; ++grid) {
    const std::uint32_t seen = meter_.visible(grid);
    shown_[grid * 2] = static_cast<std::uint8_t>(seen & 0xFF);
    shown_[grid * 2 + 1] = static_cast<std::uint8_t>((seen >> 8) & 0xFF);
  }
  if (flags.render_video) {
    panel_.draw(meter_, down_, stand_);
  }
  return end_frame(flags);
}

void HandheldMachine::put(const Game::Outputs& outputs) {
  meter_.show(clock_, outputs.grids, outputs.segments);
  asked_ = outputs.asked;
  if (outputs.speaker != speaker_) {
    play(outputs.speaker);
  }
}

std::uint32_t HandheldMachine::answer() {
  polled_ = polled_ || asked_ != 0;
  std::uint32_t bits = 0;
  for (std::uint32_t lines = asked_; lines != 0; lines &= lines - 1) {
    const auto index = static_cast<std::size_t>(std::countr_zero(lines));
    bits |= index < kLines ? lines_[index] : 0u;
  }
  return bits;
}

bool HandheldMachine::pressed(Button::Power power) const {
  for (std::size_t index = 0; index < game_.buttons.size(); ++index) {
    if (down_[index] && game_.buttons[index].power == power) {
      return true;
    }
  }
  return false;
}

void HandheldMachine::restart_handheld() {
  meter_.clear();
  play(0);
  asked_ = 0;
}

void HandheldMachine::sync_handheld(emu::StateArchive& archive) {
  sync_base(archive);
  archive.section("handheld", 1, [&] {
    archive.sync_array("down", std::span(down_));
    archive.sync_array("switch_held", std::span(switch_held_));
    std::array<std::uint8_t, kMostSwitches> stands{};
    for (std::size_t index = 0; index < stands.size(); ++index) {
      stands[index] = static_cast<std::uint8_t>(stand_[index]);
    }
    archive.sync_array("stand", std::span(stands));
    for (std::size_t index = 0; index < game_.switches.size(); ++index) {
      stand_[index] = stands[index] % game_.switches[index].positions.size();
    }
    archive.sync("asked", asked_);
    archive.sync("speaker", speaker_);
    archive.sync("heard", heard_);
    archive.sync_array("shown", std::span(shown_));
  });
  meter_.sync_state(archive, "lights");
  if (archive.is_reading()) {
    close_contacts();
  }
}

std::vector<emu::KeyboardRow> HandheldMachine::keyboard_layout() const {
  constexpr std::size_t kInRow = 6;
  std::vector<emu::KeyboardRow> rows;
  std::size_t placed = 0;
  const auto add = [&](const std::string& control, bool modifier) {
    if (placed % kInRow == 0) {
      rows.emplace_back();
    }
    ++placed;
    emu::KeyCap cap;
    cap.control = control;
    cap.label = control;
    cap.width = 1.8f;
    cap.modifier = modifier;
    rows.back().keys.push_back(std::move(cap));
  };
  for (const Button& button : game_.buttons) {
    add(button.control, false);
  }
  for (const Switch& item : game_.switches) {
    add(item.control, true);
  }
  return rows;
}

void HandheldMachine::sample(const emu::InputFrame& input) {
  for (std::size_t index = 0; index < button_ids_.size(); ++index) {
    down_[index] = input.pressed(button_ids_[index]);
  }
  for (std::size_t index = 0; index < switch_ids_.size(); ++index) {
    const bool pressed = input.pressed(switch_ids_[index]);
    if (pressed && !switch_held_[index]) {
      const Switch& item = game_.switches[index];
      stand_[index] = (stand_[index] + 1) % item.positions.size();
      if (message_) {
        message_(item.name + ": " + item.positions[stand_[index]].label);
      }
    }
    switch_held_[index] = pressed;
  }
  close_contacts();
}

void HandheldMachine::close_contacts() {
  lines_.fill(0);
  for (std::size_t index = 0; index < game_.buttons.size(); ++index) {
    const Button& button = game_.buttons[index];
    if (down_[index]) {
      lines_[static_cast<std::size_t>(button.line)] |= static_cast<std::uint32_t>(button.bits);
    }
  }
  cycles_ = game_.cycles;
  for (std::size_t index = 0; index < game_.switches.size(); ++index) {
    const Switch::Position& position = game_.switches[index].positions[stand_[index]];
    lines_[static_cast<std::size_t>(position.line)] |= static_cast<std::uint32_t>(position.bits);
    cycles_ = position.cycles != 0 ? position.cycles : cycles_;
  }
}

void HandheldMachine::play(int level) {
  speaker_ = level;
  const int wanted = level * kLoudest / Game::kSpeakerFull * volume_ / kFullVolume;
  if (wanted != heard_) {
    synth_.add_delta(sound_time(), wanted - heard_, wanted - heard_);
    heard_ = wanted;
  }
}

void add_model_setting(emu::SettingsSchema& schema, std::span<const Game* const> games, const std::string& first) {
  std::vector<emu::SettingOption> options;
  for (const Game* game : games) {
    options.push_back({std::string(game->id), std::string(game->name) + " (" + std::string(game->maker) + ")"});
  }
  schema.add_enum("model", "Game", "The game: each is a machine of its own, with the same kind of processor.", first,
                  std::move(options));
}

const emu::SettingsSchema& handheld_settings() {
  static const emu::SettingsSchema kSettings = [] {
    emu::SettingsSchema schema;
    schema.add_int("volume", "Sound volume", "The game's loudspeaker.", 40, 0, kFullVolume);
    return schema;
  }();
  return kSettings;
}

std::map<std::string, std::string> handheld_bindings(std::span<const Game* const> games) {
  std::map<std::string, std::string> bindings{{"Reset", "Backspace"}};
  for (const Game* game : games) {
    for (const Button& button : game->buttons) {
      bindings.emplace(button.control, button.host);
    }
    for (const Switch& item : game->switches) {
      bindings.emplace(item.control, item.host);
    }
  }
  return bindings;
}

} // namespace vitrine::cores::handhelds
