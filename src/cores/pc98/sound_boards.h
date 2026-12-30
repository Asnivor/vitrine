// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/bus/pc98_cbus/pc9801_26.cpp and pc9801_86.cpp (the boards' ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/clock.h"
#include "cores/pc98/model.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ymopn/ymopn.h"
#include "devices/storage/ide/atapi_cd.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::pc98 {

// The PC-9801-86's sampled sound: a 32 KB queue that empties into a pair of 16-bit converters, and interrupts when it
// runs low. Neko Project II's cbus/pcm86io.c says what programs depend on. Time is master ticks.
class PcmQueue {
public:
  void reset();
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time) const;
  void write(int port, std::uint8_t value, std::int64_t time);
  void run_to(std::int64_t time, std::int64_t start, devices::StereoSynth& synth);
  [[nodiscard]] std::int64_t next_event() const { return playing() ? next_sample_ : INT64_MAX; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // It has asked again, though the line may not have fallen since.
  bool take_request();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kSize = 0x8000;

  [[nodiscard]] bool playing() const { return (control_ & 0xC0) == 0x80; }
  [[nodiscard]] std::int64_t period() const;
  void set_output(std::array<int, 2> output, std::uint32_t time, devices::StereoSynth& synth);
  int take(bool wide);

  std::vector<std::uint8_t> queue_ = std::vector<std::uint8_t>(kSize);
  int head_ = 0;
  int count_ = 0;
  int threshold_ = 128;
  std::uint8_t control_ = 0;
  std::uint8_t mode_ = 0x32;
  int volume_ = 15;
  bool muted_ = false;
  bool interrupt_ = false;
  bool requested_ = false;
  std::int64_t next_sample_ = 0;
  std::array<int, 2> sample_{};
  std::array<int, 2> output_{};
};

// All that makes a sound: the beeper, the CD, and the board in the expansion slot with the joysticks on its connectors.
class Sound {
public:
  static constexpr int kClock = 3'993'600;
  static constexpr std::int64_t kClockTicks = kTicksPerSecond / kClock;

  Sound(SoundKind kind, std::span<const std::uint8_t> rhythm, emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;
  std::span<const std::int16_t> end_frame(std::int64_t time);

  void set_beeper(bool high, std::int64_t time);
  // The CD drive whose audio tracks are heard. Call run_to() before anything that may start or stop one.
  void connect_cd(devices::AtapiCd& drive) { cd_ = &drive; }

  // False when the board has nothing at the port.
  bool read(int port, std::uint8_t& value, std::int64_t time);
  bool write(int port, std::uint8_t value, std::int64_t time);
  // INT5.
  [[nodiscard]] bool interrupt() const { return (chip_ && chip_->interrupt()) || pcm_.interrupt(); }
  bool take_request() { return pcm_.take_request(); }
  bool take_polled();

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();

private:
  std::uint8_t read_joystick();
  void run_cd(std::int64_t time);

  SoundKind kind_;
  std::array<std::array<std::size_t, 6>, 2> buttons_{};
  std::array<std::uint8_t, 2> pads_{0x3F, 0x3F};
  std::unique_ptr<devices::YmOpn> chip_;
  PcmQueue pcm_;
  int select_ = 0;    // the chip's port B
  int extension_ = 0; // of the -86: whether the YM2608's second half answers
  bool polled_ = false;
  bool beeper_ = false;
  devices::AtapiCd* cd_ = nullptr;
  std::int64_t cd_time_ = 0; // of the CD's next sample
  int cd_remainder_ = 0;     // in 1/44,100 of a tick
  std::array<int, 2> cd_output_{};
  std::int64_t start_ = 0; // of the frame
  // Room for the longest frame.
  devices::StereoSynth synth_{8192};
};

} // namespace vitrine::cores::pc98
