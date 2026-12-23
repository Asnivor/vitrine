// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Roland's MPU-401 MIDI interface (README.md), as its two ports show it: UART mode, and of the intelligent mode the
// playing of eight tracks and the conductor, the clock to the host and direct sending. Nothing is ever received from
// its MIDI IN.
class Mpu401 {
public:
  // Status bits, both active when low.
  static constexpr int kNoData = 0x80;
  static constexpr int kNotReady = 0x40;

  struct Sent {
    std::int64_t clock = 0;
    std::uint8_t value = 0;
  };

  // `clock_hz`: of the times given here.
  explicit Mpu401(std::int64_t clock_hz);

  void reset(std::int64_t clock);
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const { return ticking() ? next_tick_ : INT64_MAX; }

  void write_command(std::uint8_t value, std::int64_t clock);
  void write_data(std::uint8_t value, std::int64_t clock);
  std::uint8_t read_data();
  [[nodiscard]] std::uint8_t status() const { return static_cast<std::uint8_t>(0x3F | (queued_ == 0 ? kNoData : 0)); }
  // The interrupt line: there is something to read.
  [[nodiscard]] bool interrupt() const { return queued_ != 0; }

  // What went out of MIDI OUT since this was last called.
  std::vector<Sent>& sent() { return sent_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kTracks = 8;
  static constexpr int kConductor = 8;
  static constexpr int kQueue = 64;
  static constexpr std::size_t kSentRoom = 4096;
  static constexpr int kLongestMessage = 4;

  // What the next bytes written to the data port are.
  enum class Expect : std::uint8_t { Nothing, Parameter, Message, Exclusive, TrackTime, TrackEvent };

  // A track's waiting event: when its counter runs out the message goes.
  struct Track {
    int counter = 0;
    std::array<std::uint8_t, kLongestMessage> message{};
    int length = 0;
    int running_status = 0;
    bool waiting = false; // an event is held
    bool ended = false;
  };

  [[nodiscard]] bool ticking() const { return !uart_ && (playing_ || clock_to_host_); }
  [[nodiscard]] std::int64_t tick_length() const;
  void answer(int value);
  void acknowledge() { answer(0xFE); }
  void send(int value) {
    if (sent_.size() < kSentRoom) {
      sent_.push_back({clock_, static_cast<std::uint8_t>(value)});
    }
  }
  void set_defaults();
  void start_playing();
  void all_notes_off();
  void restart_ticks() { next_tick_ = clock_ + tick_length(); }
  void set_parameter(int command, int value);
  void tick();
  void request(int track);
  void next_request();
  void event_byte(Track& track, std::uint8_t value);
  void perform(Track& track, int number);
  [[nodiscard]] static int message_length(int status);

  std::int64_t clock_hz_;
  std::int64_t clock_ = 0;
  std::int64_t next_tick_ = 0;
  bool uart_ = false;

  std::array<std::uint8_t, kQueue> queue_{};
  int queue_head_ = 0;
  int queued_ = 0;

  Expect expect_ = Expect::Nothing;
  int parameter_of_ = 0;
  std::array<std::uint8_t, kLongestMessage> message_{};
  int message_size_ = 0;
  int message_wanted_ = 0;
  int requested_ = -1; // the track whose event the host is writing
  int requests_ = 0;   // tracks still to be asked for, a bit each; bit 8 the conductor

  std::array<Track, kTracks + 1> tracks_{};
  int active_tracks_ = 0;
  bool conductor_on_ = false;
  bool playing_ = false;
  bool clock_to_host_ = false;
  int tempo_ = 100;
  int relative_tempo_ = 64;
  int timebase_ = 120;
  int host_rate_ = 60;
  int host_count_ = 0;

  std::vector<Sent> sent_;
};

} // namespace vitrine::devices
