// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc88va/clock.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ymopn/ymopn.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>

namespace vitrine::cores::pc88va {

// All that makes a sound: the YM2608 of the Sound Board II at ports 44 to 47, with the socket for a joystick or a mouse
// on its two parallel ports, and the beeper, which is a timer's output. Time is master ticks.
class Sound {
public:
  Sound(std::span<const std::uint8_t> rhythm, bool mouse, emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;
  std::span<const std::int16_t> end_frame(std::int64_t time);

  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  void set_beeper(bool high, std::int64_t time);
  // The socket's pin 8, which is port 40's bit 6: a mouse gives its next nibble at each change.
  void set_strobe(bool high, std::int64_t time);

  [[nodiscard]] bool interrupt() const { return chip_.interrupt(); }
  // Whether the program has looked at the socket since this was last called.
  bool take_polled();

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();

private:
  // Half the processor's clock, so that a frame's time fits the synthesiser.
  static constexpr int kClock = 3'993'600;
  static constexpr std::int64_t kClockTicks = kTicksPerSecond / kClock;

  // The directions' four pins.
  [[nodiscard]] std::uint8_t directions();
  // The two triggers' pins.
  [[nodiscard]] std::uint8_t triggers();

  bool mouse_;
  std::array<std::size_t, 6> buttons_{};
  std::array<std::size_t, 2> mouse_buttons_{};
  std::array<std::size_t, 2> axes_{};
  std::uint8_t pressed_ = 0;
  std::array<int, 2> moved_{};   // since the mouse was last read
  std::array<int, 2> latched_{};
  int nibble_ = 0;
  bool strobe_ = false;
  std::int64_t strobe_time_ = 0;
  bool polled_ = false;
  bool beeper_ = false;
  std::int64_t start_ = 0; // of the frame
  devices::YmOpn chip_;
  // Room for the longest frame.
  devices::StereoSynth synth_{8192};
};

} // namespace vitrine::cores::pc88va
