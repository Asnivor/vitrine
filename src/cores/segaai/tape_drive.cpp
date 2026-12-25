// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/segaai/tape_drive.h"

#include "common/hash.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::segaai {
namespace {

constexpr int kNever = 1 << 30;
// How much faster than playing: a guess. The ROM looks at the reel once a frame, and still counts every turn at this.
constexpr int kWindSpeed = 16;
// The narration beside the other sounds, as MAME mixes it.
constexpr int kNarrationPercent = 70;

// The ROM holds the solenoid for 6 frames to play and for 13 to rewind.
constexpr int kRewindMilliseconds = 150;
// To wind, the second solenoid follows the first at once.
constexpr int kWindMilliseconds = 40;

} // namespace

TapeDrive::TapeDrive(devices::I8251& serial, int clock_hz)
    : QueuedSlot({"tape", "Cassette", {"flac", "wav"}, false}), serial_(serial), clock_hz_(clock_hz) {}

void TapeDrive::power_on() {
  mode_ = Mode::Released;
  control_ = 0;
  since_solenoid_ = 0;
  narration_ = false;
  sample_ = 0;
  phase_ = 0;
}

std::size_t TapeDrive::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::make_unique<Tape>(std::move(image)));
}

// A tape goes in rewound.
void TapeDrive::changed(bool restored) {
  const auto* entry = queue_.current_entry();
  if (restored) {
    return;
  }
  mode_ = Mode::Released;
  count_ = 0;
  phase_ = 0;
  sample_ = 0;
  position_ = 0;
  receiver_ = TapeReceiver();
  if (entry != nullptr) {
    position_ = entry->value->layout.start;
    receiver_ = TapeReceiver(entry->value->recording.rate());
  }
}

void TapeDrive::set_control(std::uint8_t lines) {
  const std::uint8_t changes = lines ^ control_;
  control_ = lines;
  const bool motor = (lines & kMotor) != 0;
  const bool solenoid = (lines & kSolenoid) != 0;
  const bool wind = (lines & kWind) != 0;
  const auto within = [&](int milliseconds) {
    return since_solenoid_ < static_cast<std::int64_t>(clock_hz_) * milliseconds / 1000;
  };
  if ((changes & kSolenoid) != 0) {
    if (!solenoid) {
      if (!motor) {
        mode_ = Mode::Released;
      } else if (wind) {
        mode_ = Mode::Wind;
      } else {
        mode_ = within(kRewindMilliseconds) ? Mode::Play : Mode::Rewind;
      }
    }
    since_solenoid_ = 0;
  } else if ((changes & kWind) != 0 && wind && motor && mode_ == Mode::Play && within(kWindMilliseconds)) {
    mode_ = Mode::Wind;
  }
  if (!moving() || mode_ != Mode::Play) {
    sample_ = 0;
  }
}

int TapeDrive::ticks_to_event() const {
  if (!moving()) {
    return kNever;
  }
  const int rate = queue_.current_entry()->value->recording.rate();
  return static_cast<int>(std::max<std::int64_t>((clock_hz_ - phase_ + rate - 1) / rate, 1));
}

void TapeDrive::run_to(int time, devices::StereoSynth& synth) {
  since_solenoid_ += time - time_;
  if (moving()) {
    Tape& tape = *queue_.current_entry()->value;
    const int rate = tape.recording.rate();
    while (true) {
      const int ticks = ticks_to_event();
      if (time_ + ticks > time) {
        phase_ += static_cast<std::int64_t>(time - time_) * rate;
        break;
      }
      time_ += ticks;
      phase_ += static_cast<std::int64_t>(ticks) * rate - clock_hz_;
      next_sample(tape);
      output(time_, synth);
    }
  }
  time_ = time;
  output(time, synth);
}

void TapeDrive::end_frame(int time, devices::StereoSynth& synth) {
  run_to(time, synth);
  time_ = 0;
}

void TapeDrive::next_sample(Tape& tape) {
  const int rate = tape.recording.rate();
  switch (mode_) {
  case Mode::Play: ++position_; break;
  case Mode::Wind: position_ += kWindSpeed; break;
  case Mode::Rewind: position_ -= kWindSpeed; break;
  case Mode::Released: return;
  }
  position_ = std::clamp(position_, tape.layout.start, std::max(tape.layout.start, tape.recording.length()));
  while (position_ >= tape.layout.sample_at(count_ + 1, rate)) {
    ++count_;
  }
  while (count_ > 0 && position_ < tape.layout.sample_at(count_, rate)) {
    --count_;
  }
  if (mode_ == Mode::Play) {
    const auto sample = tape.recording.at(position_);
    sample_ = sample.left;
    if (const auto bit = receiver_.feed(sample.right)) {
      serial_.receive_clock(*bit);
    }
  }
}

void TapeDrive::output(int time, devices::StereoSynth& synth) {
  const int wanted = narration_ ? sample_ * kNarrationPercent * volume_ / 10'000 : 0;
  if (wanted != level_) {
    synth.add_delta(static_cast<std::uint32_t>(time), wanted - level_, wanted - level_);
    level_ = wanted;
  }
}

void TapeDrive::sync_state(emu::StateArchive& archive) {
  archive.section("tape_drive", 1, [&] {
    sync_queue(archive);
    archive.sync("time", time_);
    archive.sync("phase", phase_);
    archive.sync("position", position_);
    archive.sync("count", count_);
    archive.sync("mode", mode_);
    archive.sync("control", control_);
    archive.sync("since_solenoid", since_solenoid_);
    archive.sync("narration", narration_);
    archive.sync("sample", sample_);
    archive.sync("level", level_);
    receiver_.sync_state(archive);
  });
}

} // namespace vitrine::cores::segaai
