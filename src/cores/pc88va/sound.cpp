// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/sound.h"

#include <algorithm>

namespace vitrine::cores::pc88va {
namespace {

constexpr int kBeeperLevel = 3'500;

// The socket is an MSX's, and so is the mouse: four nibbles, across and then down, high half first. After a pause it
// begins again.
constexpr int kNibbles = 4;
constexpr std::int64_t kMousePause = 2 * kMillisecond;

// The YM2608's drums come from a ROM inside it. Without its dump they are silent.
constexpr std::array<std::uint8_t, 0x2000> kNoRhythm{};

} // namespace

Sound::Sound(std::span<const std::uint8_t> rhythm, bool mouse, emu::ControllerDefinition& controller)
    : mouse_(mouse), chip_(2, rhythm.empty() ? std::span<const std::uint8_t>(kNoRhythm) : rhythm) {
  synth_.set_rates(kClock, emu::kAudioSampleRate);
  if (mouse_) {
    mouse_buttons_ = {controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Right", "Mouse")};
    axes_ = {controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
             controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")};
  } else {
    std::size_t pin = 0;
    for (const char* name : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Button 1", "P1 Button 2"}) {
      buttons_[pin] = controller.add_button(name, "Joystick");
      ++pin;
    }
  }
  chip_.set_external_io([this](int port) { return port == 0 ? directions() : triggers(); },
                        [](int, std::uint8_t) {});
}

void Sound::reset(std::int64_t time) {
  run_to(time);
  chip_.reset();
  nibble_ = 0;
  strobe_ = false;
  strobe_time_ = time;
}

void Sound::update(const emu::InputFrame& input, std::int64_t time) {
  run_to(time);
  int pressed = 0;
  if (mouse_) {
    for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
      pressed |= input.pressed(mouse_buttons_[button]) ? 0x10 << button : 0;
    }
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
      moved_[axis] = std::clamp(moved_[axis] + input.axis(axes_[axis]), -4096, 4096);
    }
  } else {
    for (std::size_t pin = 0; pin < buttons_.size(); ++pin) {
      pressed |= input.pressed(buttons_[pin]) ? 1 << pin : 0;
    }
  }
  pressed_ = static_cast<std::uint8_t>(pressed);
}

std::uint8_t Sound::directions() {
  polled_ = true;
  if (!mouse_) {
    return static_cast<std::uint8_t>(0xF0 | (~pressed_ & 0x0F));
  }
  // The mouse counts the other way to the screen: its movement is taken from the pointer's place.
  const std::size_t axis = nibble_ < 2 ? 0 : 1;
  const int value = -latched_[axis];
  return static_cast<std::uint8_t>(0xF0 | ((nibble_ & 1) == 0 ? value >> 4 & 15 : value & 15));
}

std::uint8_t Sound::triggers() {
  polled_ = true;
  return static_cast<std::uint8_t>(0xFC | (~pressed_ >> 4 & 3));
}

void Sound::set_strobe(bool high, std::int64_t time) {
  if (high == strobe_) {
    return;
  }
  strobe_ = high;
  nibble_ = time - strobe_time_ > kMousePause ? 0 : (nibble_ + 1) % kNibbles;
  strobe_time_ = time;
  if (nibble_ == 0) {
    for (std::size_t axis = 0; axis < moved_.size(); ++axis) {
      latched_[axis] = std::clamp(moved_[axis], -127, 127);
      moved_[axis] -= latched_[axis];
    }
  }
}

bool Sound::take_polled() {
  const bool polled = polled_;
  polled_ = false;
  return polled;
}

void Sound::run_to(std::int64_t time) { chip_.run_to(static_cast<int>((time - start_) / kClockTicks), synth_); }

std::int64_t Sound::next_event() const { return start_ + chip_.next_event() * kClockTicks; }

std::span<const std::int16_t> Sound::end_frame(std::int64_t time) {
  run_to(time);
  const std::int64_t clocks = (time - start_) / kClockTicks;
  start_ += clocks * kClockTicks;
  chip_.end_frame();
  return synth_.end_frame(static_cast<std::uint32_t>(clocks));
}

std::uint8_t Sound::read(int port, std::int64_t time) {
  run_to(time);
  return chip_.read(port & 3);
}

void Sound::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  chip_.write(port & 3, value);
}

void Sound::set_beeper(bool high, std::int64_t time) {
  if (high != beeper_) {
    beeper_ = high;
    const int step = high ? kBeeperLevel : -kBeeperLevel;
    synth_.add_delta(static_cast<std::uint32_t>((time - start_) / kClockTicks), step, step);
  }
}

std::map<std::string, std::string> Sound::bindings() {
  std::map<std::string, std::string> result;
  for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
    result["P1 " + direction] = "Pad1 " + direction + ", Pad1 LStick" + direction;
  }
  result["P1 Button 1"] = "Pad1 A";
  result["P1 Button 2"] = "Pad1 B";
  return result;
}

void Sound::sync_state(emu::StateArchive& archive) {
  archive.section("sound", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("pressed", pressed_);
    archive.sync_array("moved", std::span(moved_));
    archive.sync_array("latched", std::span(latched_));
    archive.sync("nibble", nibble_);
    archive.sync("strobe", strobe_);
    archive.sync("strobe_time", strobe_time_);
    archive.sync("beeper", beeper_);
    archive.sync("start", start_);
    synth_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pc88va
