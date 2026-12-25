// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/h19_keyboard.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/terminal/h19/h19.h"
#include "emu/core.h"
#include "emu/settings.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores {

// Heath's H19 terminal as a machine's console, on the desk or in the case: with its keyboard, its picture and its
// beeper. Its clock is the machine's.
class H19Console {
public:
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 270;
  static constexpr int kVirtualWidth = 640;
  static constexpr int kVirtualHeight = 480;

  H19Console(emu::ControllerDefinition& controller, const emu::CoreCreateParams& params);

  static void add_sync_settings(emu::SettingsSchema& schema);
  static void add_settings(emu::SettingsSchema& schema);
  static void add_firmware(std::vector<emu::FirmwareRequirement>& list);
  // The picture's rate, in clocks to a frame.
  [[nodiscard]] static int frame_clocks(const emu::SettingsValues& sync);
  void put_settings(const emu::SettingsValues& settings);

  [[nodiscard]] devices::H19Terminal& terminal() { return terminal_; }
  [[nodiscard]] H19Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] const H19Keyboard& keyboard() const { return keyboard_; }

  void sample(const emu::InputFrame& input) { keyboard_.sample(input, terminal_); }
  // Runs to a time, `sound_time` clocks into the frame.
  void run_to(std::int64_t clock, devices::StereoSynth& synth, std::uint32_t sound_time) {
    terminal_.run_to(clock);
    beeper_.set_level(synth, sound_time, terminal_.speaker());
  }
  // Puts the last whole picture into the frame buffer.
  void draw();
  [[nodiscard]] emu::VideoView video() const {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kVirtualWidth, kVirtualHeight, 1};
  }

  void sync_state(emu::StateArchive& archive);

private:
  devices::H19Terminal terminal_;
  H19Keyboard keyboard_;
  devices::OneBitBeeper beeper_{"terminal"};
  std::vector<std::uint32_t> framebuffer_;
  std::uint32_t ink_ = 0;
};

// A ROM a machine can't do without, by its firmware's id.
[[nodiscard]] std::vector<std::uint8_t> required_firmware(const emu::CoreCreateParams& params, const std::string& id,
                                                          std::size_t size);

} // namespace vitrine::cores
