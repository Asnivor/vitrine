// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/bus/pc98_cbus/pc9801_26.cpp and pc9801_86.cpp (the boards' ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/sound_boards.h"

#include <algorithm>

namespace vitrine::cores::pc98 {
namespace {

// A466's status.
constexpr int kFull = 0x80;
constexpr int kEmpty = 0x40;
constexpr int kSampleClock = 0x01;
// A468's control.
constexpr int kInterruptEnable = 0x20;
constexpr int kInterruptFlag = 0x10;
constexpr int kQueueReset = 0x08;
// A46A's format.
constexpr int kEightBit = 0x40;
constexpr int kLeft = 0x20;
constexpr int kRight = 0x10;

// The converters' clock is a sixteenth of 25.4 MHz.
constexpr std::int64_t kPcmClock = 25'400'000 / 16;

constexpr int kBeeperLevel = 3'500;

// The boards' identities at A460.
constexpr int k86Identity = 0x40;

constexpr std::array<const char*, 6> kPadButtons{"Up", "Down", "Left", "Right", "Button 1", "Button 2"};

} // namespace

// ---- the queue ----

void PcmQueue::reset() {
  head_ = 0;
  count_ = 0;
  threshold_ = 128;
  control_ = 0;
  mode_ = 0x32;
  volume_ = 15;
  muted_ = false;
  interrupt_ = false;
  requested_ = false;
}

std::int64_t PcmQueue::period() const {
  static constexpr std::array<int, 8> kDividers{36, 48, 72, 96, 144, 192, 288, 384};
  return kTicksPerSecond * kDividers[static_cast<std::size_t>(control_ & 7)] / kPcmClock;
}

bool PcmQueue::take_request() {
  const bool requested = requested_;
  requested_ = false;
  return requested;
}

std::uint8_t PcmQueue::read(int port, std::int64_t time) const {
  switch (port) {
  case 0xA466: {
    // Playing or not, the sample clock can be seen.
    const bool second_half = (playing() ? next_sample_ - time : -time % period() + period()) < period() / 2;
    return static_cast<std::uint8_t>((count_ == kSize ? kFull : 0) | (count_ == 0 ? kEmpty : 0) |
                                     (second_half ? kSampleClock : 0));
  }
  case 0xA468:
    return static_cast<std::uint8_t>((control_ & ~kInterruptFlag) | (interrupt_ ? kInterruptFlag : 0));
  case 0xA46A:
    return mode_;
  case 0xA66E:
    return muted_ ? 1 : 0;
  default:
    return 0;
  }
}

void PcmQueue::write(int port, std::uint8_t value, std::int64_t time) {
  switch (port) {
  case 0xA466:
    if ((value & 0xE0) == 0xA0) {
      volume_ = ~value & 15;
    }
    break;
  case 0xA468: {
    const bool was_playing = playing();
    control_ = value;
    if ((value & kQueueReset) != 0) {
      head_ = 0;
      count_ = 0;
    }
    if (playing() && !was_playing) {
      next_sample_ = time + period();
    }
    if ((value & kInterruptFlag) == 0) {
      // With the queue still low it asks at once: Policenauts waits for that.
      interrupt_ = playing() && (value & kInterruptEnable) != 0 && count_ != 0 && count_ <= threshold_;
      requested_ = interrupt_;
    }
    if ((value & kInterruptEnable) == 0) {
      interrupt_ = false;
    }
    break;
  }
  case 0xA46A:
    if ((control_ & kInterruptEnable) != 0) {
      threshold_ = value == 0xFF ? 0x7FFC : (value + 1) * 128;
    } else {
      mode_ = value;
    }
    break;
  case 0xA46C:
    if (count_ < kSize) {
      queue_[static_cast<std::size_t>((head_ + count_) % kSize)] = value;
      ++count_;
    }
    break;
  case 0xA66E:
    muted_ = (value & 1) != 0;
    break;
  default:
    break;
  }
}

int PcmQueue::take(bool wide) {
  int value = 0;
  for (int byte = 0; byte < (wide ? 2 : 1); ++byte) {
    int next = 0;
    if (count_ != 0) {
      next = queue_[static_cast<std::size_t>(head_)];
      head_ = (head_ + 1) % kSize;
      --count_;
    }
    value = value << 8 | next;
  }
  return static_cast<std::int16_t>(wide ? value : value << 8);
}

void PcmQueue::set_output(std::array<int, 2> output, std::uint32_t time, devices::StereoSynth& synth) {
  synth.add_delta(time, output[0] - output_[0], output[1] - output_[1]);
  output_ = output;
}

void PcmQueue::run_to(std::int64_t time, std::int64_t start, devices::StereoSynth& synth) {
  while (playing() && next_sample_ <= time) {
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(next_sample_ - start, 0) / Sound::kClockTicks);
    next_sample_ += period();
    if (count_ == 0) {
      continue; // the converters hold what they have
    }
    const bool wide = (mode_ & kEightBit) == 0;
    if ((mode_ & kLeft) != 0) {
      sample_[0] = take(wide);
    }
    if ((mode_ & kRight) != 0) {
      sample_[1] = take(wide);
    }
    const int level = muted_ ? 0 : volume_;
    set_output({sample_[0] * level / 30, sample_[1] * level / 30}, at, synth);
    if ((control_ & kInterruptEnable) != 0 && count_ <= threshold_) {
      requested_ = !interrupt_;
      interrupt_ = true;
    }
  }
}

void PcmQueue::sync_state(emu::StateArchive& archive) {
  archive.section("pcm", 1, [&] {
    archive.sync_array("queue", std::span(queue_));
    archive.sync("head", head_);
    archive.sync("count", count_);
    archive.sync("threshold", threshold_);
    archive.sync("control", control_);
    archive.sync("mode", mode_);
    archive.sync("volume", volume_);
    archive.sync("muted", muted_);
    archive.sync("interrupt", interrupt_);
    archive.sync("requested", requested_);
    archive.sync("next_sample", next_sample_);
    archive.sync_array("sample", std::span(sample_));
    archive.sync_array("output", std::span(output_));
  });
}

// ---- the boards ----

Sound::Sound(SoundKind kind, std::span<const std::uint8_t> rhythm, emu::ControllerDefinition& controller)
    : kind_(kind) {
  synth_.set_rates(kClock, emu::kAudioSampleRate);
  if (kind == SoundKind::None) {
    return;
  }
  for (std::size_t pad = 0; pad < buttons_.size(); ++pad) {
    for (std::size_t i = 0; i < kPadButtons.size(); ++i) {
      buttons_[pad][i] = controller.add_button("P" + std::to_string(pad + 1) + " " + kPadButtons[i],
                                               "Joystick " + std::to_string(pad + 1));
    }
  }
  // The YM2203 runs at 3.9936 MHz and the YM2608 at twice that.
  if (kind == SoundKind::k26K) {
    chip_ = std::make_unique<devices::YmOpn>(1, std::span<const std::uint8_t>{});
  } else {
    static constexpr std::array<std::uint8_t, 0x2000> kSilence{};
    chip_ = std::make_unique<devices::YmOpn>(2, rhythm.empty() ? std::span<const std::uint8_t>(kSilence) : rhythm);
  }
  chip_->set_external_io([this](int port) { return port == 0 ? read_joystick() : std::uint8_t{0xFF}; },
                         [this](int port, std::uint8_t value) {
                           if (port == 1) {
                             select_ = value;
                           }
                         });
}

void Sound::reset(std::int64_t time) {
  run_to(time);
  if (chip_) {
    chip_->reset();
  }
  pcm_.reset();
  select_ = 0;
  extension_ = 0;
}

void Sound::update(const emu::InputFrame& input) {
  if (kind_ == SoundKind::None) {
    return;
  }
  for (std::size_t pad = 0; pad < buttons_.size(); ++pad) {
    int pressed = 0;
    for (std::size_t i = 0; i < kPadButtons.size(); ++i) {
      pressed |= input.pressed(buttons_[pad][i]) ? 1 << i : 0;
    }
    pads_[pad] = static_cast<std::uint8_t>(~pressed & 0x3F);
  }
}

std::uint8_t Sound::read_joystick() {
  polled_ = true;
  // The top bits say which interrupt the board is set to: INT5.
  if ((select_ & 0x80) == 0) {
    return 0xFF;
  }
  return static_cast<std::uint8_t>(0xC0 | pads_[(select_ & 0x40) != 0 ? 1 : 0]);
}

bool Sound::take_polled() {
  const bool polled = polled_;
  polled_ = false;
  return polled;
}

void Sound::run_to(std::int64_t time) {
  if (chip_) {
    chip_->run_to(static_cast<int>((time - start_) / kClockTicks), synth_);
  }
  if (kind_ == SoundKind::k86) {
    pcm_.run_to(time, start_, synth_);
  }
  if (cd_ != nullptr) {
    run_cd(time);
  }
}

void Sound::run_cd(std::int64_t time) {
  constexpr int kCdRate = 44'100;
  if (!cd_->playing() && cd_output_ == std::array<int, 2>{}) {
    cd_time_ = time;
    return;
  }
  while (cd_time_ <= time) {
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(cd_time_ - start_, 0) / kClockTicks);
    const std::array<std::int16_t, 2> sample = cd_->next_sample();
    const std::array<int, 2> output{sample[0] / 2, sample[1] / 2};
    synth_.add_delta(at, output[0] - cd_output_[0], output[1] - cd_output_[1]);
    cd_output_ = output;
    cd_time_ += kTicksPerSecond / kCdRate;
    cd_remainder_ += static_cast<int>(kTicksPerSecond % kCdRate);
    if (cd_remainder_ >= kCdRate) {
      cd_remainder_ -= kCdRate;
      ++cd_time_;
    }
  }
}

std::int64_t Sound::next_event() const {
  if (!chip_) {
    return INT64_MAX;
  }
  return std::min(start_ + chip_->next_event() * kClockTicks, pcm_.next_event());
}

std::span<const std::int16_t> Sound::end_frame(std::int64_t time) {
  run_to(time);
  const std::int64_t clocks = (time - start_) / kClockTicks;
  start_ += clocks * kClockTicks;
  if (chip_) {
    chip_->end_frame();
  }
  return synth_.end_frame(static_cast<std::uint32_t>(clocks));
}

void Sound::set_beeper(bool high, std::int64_t time) {
  if (high != beeper_) {
    beeper_ = high;
    const int step = high ? kBeeperLevel : -kBeeperLevel;
    synth_.add_delta(static_cast<std::uint32_t>((time - start_) / kClockTicks), step, step);
  }
}

bool Sound::read(int port, std::uint8_t& value, std::int64_t time) {
  if (kind_ == SoundKind::None) {
    return false;
  }
  if ((port & 0xFFF9) == 0x0188) {
    const int reg = port >> 1 & 3;
    if (reg >= 2 && (kind_ == SoundKind::k26K || (kind_ == SoundKind::k86 && (extension_ & 1) == 0))) {
      return false;
    }
    run_to(time);
    value = chip_->read(reg);
    return true;
  }
  if (kind_ != SoundKind::k86) {
    return false;
  }
  if (port == 0xA460) {
    value = static_cast<std::uint8_t>(k86Identity | extension_);
    return true;
  }
  if ((port >= 0xA462 && port <= 0xA46E && (port & 1) == 0) || port == 0xA66E) {
    run_to(time);
    value = pcm_.read(port, time);
    return true;
  }
  return false;
}

bool Sound::write(int port, std::uint8_t value, std::int64_t time) {
  if (kind_ == SoundKind::None) {
    return false;
  }
  if ((port & 0xFFF9) == 0x0188) {
    const int reg = port >> 1 & 3;
    if (reg >= 2 && (kind_ == SoundKind::k26K || (kind_ == SoundKind::k86 && (extension_ & 1) == 0))) {
      return false;
    }
    run_to(time);
    chip_->write(reg, value);
    return true;
  }
  if (kind_ != SoundKind::k86) {
    return false;
  }
  if (port == 0xA460) {
    extension_ = value & 3;
    return true;
  }
  if ((port >= 0xA466 && port <= 0xA46C && (port & 1) == 0) || port == 0xA66E) {
    run_to(time);
    pcm_.write(port, value, time);
    return true;
  }
  return false;
}

std::map<std::string, std::string> Sound::bindings() {
  std::map<std::string, std::string> result;
  for (const std::string pad : {"1", "2"}) {
    const std::string host = "Pad" + pad + " ";
    for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
      result["P" + pad + " " + direction] = host + direction + ", " + host + "LStick" + direction;
    }
    result["P" + pad + " Button 1"] = host + "A";
    result["P" + pad + " Button 2"] = host + "B";
  }
  return result;
}

void Sound::sync_state(emu::StateArchive& archive) {
  archive.section("sound", 2, [&] {
    if (chip_) {
      chip_->sync_state(archive);
    }
    pcm_.sync_state(archive);
    archive.sync_array("pads", std::span(pads_));
    archive.sync("select", select_);
    archive.sync("extension", extension_);
    archive.sync("beeper", beeper_);
    archive.sync("cd_time", cd_time_);
    archive.sync("cd_remainder", cd_remainder_);
    archive.sync_array("cd_output", std::span(cd_output_));
    archive.sync("start", start_);
    synth_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pc98
