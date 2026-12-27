// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/segaai/tape_layout.h"
#include "cores/segaai/tape_receiver.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8251/i8251.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/recording/tape_recording.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::segaai {

// A tape: its recording, and where the reel's counts are on it.
struct Tape {
  explicit Tape(std::vector<std::uint8_t> file) : recording(std::move(file)), layout(find_layout(recording)) {}

  devices::TapeRecording recording;
  TapeLayout layout;
};

// The cassette drive, which has no buttons: the machine moves the head and winds the tape itself, and counts the reel's
// turns to know where it is. The right track is data, for the 8251; the left one is speech and music, which the machine
// lets through to the loudspeaker.
//
// The mechanism has a motor and two solenoids. What the ROM does to play, to wind and to rewind is known from its code;
// what the solenoids move is worked out from that.
class TapeDrive final : public QueuedSlot<std::unique_ptr<Tape>>, public emu::DriveLight {
public:
  // `clock_hz` is what run_to() counts in, and the synth.
  TapeDrive(devices::I8251& serial, int clock_hz);

  void power_on();
  // Up to `time`, from the start of the frame.
  void run_to(int time, devices::StereoSynth& synth);
  void end_frame(int time, devices::StereoSynth& synth);
  // Until the next sample of the tape, or a large number when it doesn't move.
  [[nodiscard]] int ticks_to_event() const;

  // ---- what the machine drives; run to the present first ----
  enum Control : std::uint8_t { kMotor = 0x01, kSolenoid = 0x02, kWind = 0x04, kRecord = 0x08 };
  void set_control(std::uint8_t lines);
  void set_narration(bool heard) { narration_ = heard; }
  void set_volume(int percent) { volume_ = percent; }

  // ---- what it reads ----
  [[nodiscard]] bool loaded() const { return queue_.current_entry() != nullptr; }
  [[nodiscard]] bool head_engaged() const { return mode_ == Mode::Play; }
  // Changes at each count of the reel.
  [[nodiscard]] bool reel_line() const { return (count_ & 1) != 0; }

  // For the tape panel.
  [[nodiscard]] double position_seconds() const { return loaded() ? seconds(position_) : 0.0; }
  [[nodiscard]] double length_seconds() const {
    return loaded() ? seconds(queue_.current_entry()->value->recording.length()) : 0.0;
  }

  // For the debugger and tests.
  [[nodiscard]] int count() const { return static_cast<int>(count_); }
  [[nodiscard]] bool layout_certain() const { return loaded() && queue_.current_entry()->value->layout.certain; }

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return moving(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Released, Play, Wind, Rewind };

  void changed(bool restored) override;
  [[nodiscard]] double seconds(std::int64_t samples) const {
    return static_cast<double>(samples) / queue_.current_entry()->value->recording.rate();
  }
  [[nodiscard]] bool moving() const { return (control_ & kMotor) != 0 && mode_ != Mode::Released && loaded(); }
  void next_sample(Tape& tape);
  void output(int time, devices::StereoSynth& synth);

  devices::I8251& serial_;
  const int clock_hz_;
  TapeReceiver receiver_;
  int volume_ = 100;

  int time_ = 0;           // where the last run_to() got to in this frame
  std::int64_t phase_ = 0; // towards the next sample, in ticks times the recording's rate
  std::int64_t position_ = 0;
  std::int64_t count_ = 0;
  Mode mode_ = Mode::Released;
  std::uint8_t control_ = 0;
  std::int64_t since_solenoid_ = 0; // ticks since the first solenoid last changed
  bool narration_ = false;
  int sample_ = 0; // of the left track
  int level_ = 0;  // the output as the synth has it
};

} // namespace vitrine::cores::segaai
