// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/panel.h"
#include "cores/shared/machine_base.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::handhelds {

// A game whose whole works is one processor with lights, buttons and a loudspeaker on its pins.
struct Game {
  std::string_view id;   // the model's value
  std::string_view name; // "Simon"
  std::string_view maker;
  int clock_hz = 0;      // what the machine is counted in
  int cycles = 0;        // of an instruction, in those
  std::size_t grids = 1; // of the display
  int share = 1;         // a light that is on for one part in this many looks fully lit
  int width = 480;       // of the picture
  int height = 720;
  Colour behind{44, 46, 50};
  std::vector<Light> lights;
  std::vector<Button> buttons;
  std::vector<Switch> switches;
  std::function<void(Drawing& surface)> draw; // the case

  // What reached the pins, by the game's wiring.
  struct Outputs {
    std::uint32_t grids = 0;
    std::uint32_t segments = 0;
    std::uint32_t asked = 0; // the lines of buttons that are read
    int speaker = 0;         // of kSpeakerFull, and less than 0 for the other way round
  };
  static constexpr int kSpeakerFull = 60;
};

// The machine around the processor. The core with the processor in it derives from this, runs it between
// begin_handheld_frame() and end_handheld_frame(), and passes on what its pins do.
class HandheldMachine : public MachineBase, private emu::OnScreenKeyboard {
public:
  static constexpr int kFramesASecond = 60; // these machines have no picture of their own to count by

  [[nodiscard]] emu::VideoView video() const override { return panel_.view(); }
  void put_settings(const emu::SettingsValues& settings) override;

protected:
  HandheldMachine(const Game& game, emu::MessageSink message);

  void begin_handheld_frame(const emu::InputFrame& input);
  emu::FrameResult end_handheld_frame(emu::RunFlags flags);
  void put(const Game::Outputs& outputs);
  [[nodiscard]] emu::MemoryDomain& display_domain() { return display_domain_; }
  // What the buttons and switches answer on the lines asked, and on one line.
  [[nodiscard]] std::uint32_t answer();
  [[nodiscard]] std::uint32_t line(std::size_t index) const { return lines_[index]; }
  [[nodiscard]] std::span<const std::uint32_t> lines() const { return lines_; }
  // The clock's cycles that an instruction takes, which a switch can change.
  [[nodiscard]] int instruction_cycles() const { return cycles_; }
  // Whether a button that switches the game on, or off, is down.
  [[nodiscard]] bool pressed(Button::Power power) const;
  void restart_handheld();
  // Another picture of the same machine, of the same size: the wiring and the order of the buttons must be the same.
  void show_as(const Game& face);
  void sync_handheld(emu::StateArchive& archive);

  const Game& game_;

private:
  static constexpr std::size_t kLines = 20;
  static constexpr std::size_t kMostButtons = 56;
  static constexpr std::size_t kMostSwitches = 6;

  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"handheld"}; }
  [[nodiscard]] std::vector<PictureKey> picture_keys() const override { return panel_.picture_keys(); }

  void sample(const emu::InputFrame& input);
  void close_contacts();
  void play(int level);

  emu::MessageSink message_;
  Panel panel_;
  LightMeter meter_;
  std::vector<std::size_t> button_ids_;
  std::vector<std::size_t> switch_ids_;
  std::array<bool, kMostButtons> down_{};
  std::array<bool, kMostSwitches> switch_held_{};
  std::array<std::size_t, kMostSwitches> stand_{};
  std::array<std::uint32_t, kLines> lines_{};
  int cycles_;
  std::uint32_t asked_ = 0;
  int speaker_ = 0; // the level
  int volume_ = 0;
  int heard_ = 0;                   // what the synth was last told
  std::vector<std::uint8_t> shown_; // two bytes for each grid: its segments that can be seen
  emu::ByteSpanDomain display_domain_;
};

// ---- what the factories share ----

// "model", with the games in their order.
void add_model_setting(emu::SettingsSchema& schema, std::span<const Game* const> games, const std::string& first);
[[nodiscard]] const emu::SettingsSchema& handheld_settings();
// The default keys of every game's buttons and switches. The same control has the same keys in each.
[[nodiscard]] std::map<std::string, std::string> handheld_bindings(std::span<const Game* const> games);

} // namespace vitrine::cores::handhelds
