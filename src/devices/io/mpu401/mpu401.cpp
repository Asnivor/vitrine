// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mpu401/mpu401.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kEndOfData = 0xFC;
constexpr int kMeasureEnd = 0xF9;
constexpr int kTimerOverflow = 0xF8;
constexpr int kOverflowTicks = 240;
constexpr int kClockToHost = 0xFD;
constexpr int kConductorRequest = 0xF9;
constexpr int kAllNotesOff = 123;
constexpr int kNormalTempo = 64; // the relative tempo's 1:1

} // namespace

Mpu401::Mpu401(std::int64_t clock_hz) : clock_hz_(clock_hz) { sent_.reserve(kSentRoom); }

void Mpu401::reset(std::int64_t clock) {
  clock_ = clock;
  uart_ = false;
  queue_head_ = 0;
  queued_ = 0;
  sent_.clear();
  set_defaults();
}

void Mpu401::set_defaults() {
  expect_ = Expect::Nothing;
  requested_ = -1;
  requests_ = 0;
  tracks_ = {};
  active_tracks_ = 0;
  conductor_on_ = false;
  playing_ = false;
  clock_to_host_ = false;
  tempo_ = 100;
  relative_tempo_ = kNormalTempo;
  timebase_ = 120;
  host_rate_ = 60;
  host_count_ = 0;
}

// ---- time ----

std::int64_t Mpu401::tick_length() const {
  return clock_hz_ * 60 * kNormalTempo / (std::int64_t{tempo_} * std::max(relative_tempo_, 1) * timebase_);
}

void Mpu401::run_to(std::int64_t clock) {
  while (ticking() && next_tick_ <= clock) {
    clock_ = next_tick_;
    next_tick_ += tick_length();
    tick();
  }
  clock_ = std::max(clock_, clock);
}

void Mpu401::tick() {
  if (clock_to_host_) {
    // The rate is in quarters of a tick.
    host_count_ += 4;
    if (host_count_ >= host_rate_) {
      host_count_ -= host_rate_;
      answer(kClockToHost);
    }
  }
  if (!playing_) {
    return;
  }
  for (int i = 0; i <= kTracks; ++i) {
    Track& track = tracks_[static_cast<std::size_t>(i)];
    if (track.ended || !track.waiting) {
      continue;
    }
    if (track.counter > 0) {
      --track.counter;
    }
    if (track.counter == 0) {
      perform(track, i);
    }
  }
  next_request();
}

// ---- what the host reads ----

void Mpu401::answer(int value) {
  if (queued_ < kQueue) {
    queue_[static_cast<std::size_t>((queue_head_ + queued_) % kQueue)] = static_cast<std::uint8_t>(value);
    ++queued_;
  }
}

std::uint8_t Mpu401::read_data() {
  if (queued_ == 0) {
    return 0xFF;
  }
  const std::uint8_t value = queue_[static_cast<std::size_t>(queue_head_)];
  queue_head_ = (queue_head_ + 1) % kQueue;
  --queued_;
  return value;
}

// ---- commands ----

void Mpu401::write_command(std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  if (uart_) {
    if (value == 0xFF) {
      uart_ = false;
      set_defaults();
    }
    return; // and it isn't acknowledged
  }
  acknowledge();
  if (value < 0x30) {
    // Bits 2 and 3 are for playing: 1 stops, 2 starts, 3 goes on.
    switch (value & 0x0C) {
    case 0x04:
      playing_ = false;
      all_notes_off();
      break;
    case 0x08:
      start_playing();
      break;
    case 0x0C:
      playing_ = true;
      restart_ticks();
      break;
    default:
      break;
    }
    return;
  }
  if (value >= 0xD0 && value <= 0xD7) {
    expect_ = Expect::Message;
    message_size_ = 0;
    message_wanted_ = 0;
    return;
  }
  if (value >= 0xE0 && value <= 0xEF) {
    expect_ = Expect::Parameter;
    parameter_of_ = value;
    return;
  }
  switch (value) {
  case 0x3F:
    uart_ = true;
    break;
  case 0x8E:
    conductor_on_ = false;
    break;
  case 0x8F:
    conductor_on_ = true;
    break;
  case 0x94:
    clock_to_host_ = false;
    break;
  case 0x95:
    if (!ticking()) {
      restart_ticks();
    }
    clock_to_host_ = true;
    host_count_ = 0;
    break;
  case 0xAB:
    answer(0);
    break; // the recording counter
  case 0xAC:
    answer(0x15);
    break; // version 1.5
  case 0xAD:
    answer(0x01);
    break; // revision A
  case 0xAF:
    answer(tempo_);
    break;
  case 0xB1:
    relative_tempo_ = kNormalTempo;
    break;
  case 0xB8:
    for (Track& track : tracks_) {
      track.counter = 0;
      track.waiting = false;
      track.ended = false;
    }
    break;
  case 0xC2:
  case 0xC3:
  case 0xC4:
  case 0xC5:
  case 0xC6:
  case 0xC7:
  case 0xC8:
    timebase_ = (value - 0xC0) * 24;
    break;
  case 0xDF:
    expect_ = Expect::Exclusive;
    break;
  case 0xFF:
    set_defaults();
    break;
  default:
    break;
  }
}

void Mpu401::set_parameter(int command, int value) {
  switch (command) {
  case 0xE0:
    tempo_ = std::max(value, 8);
    relative_tempo_ = kNormalTempo;
    break;
  case 0xE1:
    relative_tempo_ = value;
    break;
  case 0xE7:
    host_rate_ = std::max(value, 4);
    break;
  case 0xEC:
    active_tracks_ = value;
    break;
  default:
    break; // the metronome, MIDI clocks in and the channel filters
  }
}

void Mpu401::start_playing() {
  for (Track& track : tracks_) {
    track = {};
  }
  requests_ = active_tracks_ | (conductor_on_ ? 1 << kConductor : 0);
  requested_ = -1;
  playing_ = true;
  restart_ticks();
  next_request();
}

void Mpu401::all_notes_off() {
  for (int channel = 0; channel < 16; ++channel) {
    send(0xB0 | channel);
    send(kAllNotesOff);
    send(0);
  }
}

// ---- playing ----

// The host is asked for one track's event at a time.
void Mpu401::next_request() {
  if (requested_ >= 0 || requests_ == 0) {
    return;
  }
  for (int i = 0; i <= kTracks; ++i) {
    if ((requests_ >> i & 1) != 0) {
      requests_ &= ~(1 << i);
      requested_ = i;
      expect_ = Expect::TrackTime;
      answer(i == kConductor ? kConductorRequest : 0xF0 + i);
      return;
    }
  }
}

void Mpu401::perform(Track& track, int number) {
  track.waiting = false;
  if (track.length > 0 && track.message[0] == kEndOfData) {
    track.ended = true;
    for (int i = 0; i < kTracks; ++i) {
      if ((active_tracks_ >> i & 1) != 0 && !tracks_[static_cast<std::size_t>(i)].ended) {
        return;
      }
    }
    playing_ = false;
    answer(kEndOfData);
    return;
  }
  if (number == kConductor) {
    if (track.length == 2) {
      set_parameter(track.message[0], track.message[1]);
    }
  } else if (track.length > 0 && track.message[0] < 0xF0) {
    for (int i = 0; i < track.length; ++i) {
      send(track.message[static_cast<std::size_t>(i)]);
    }
  }
  requests_ |= 1 << number;
}

int Mpu401::message_length(int status) {
  if (status >= 0xF0) {
    return status == 0xF2 ? 3 : status == 0xF1 || status == 0xF3 ? 2 : 1;
  }
  return (status & 0xE0) == 0xC0 ? 2 : 3;
}

void Mpu401::event_byte(Track& track, std::uint8_t value) {
  if (track.length == 0 && value < 0x80 && requested_ != kConductor) {
    track.message[0] = static_cast<std::uint8_t>(track.running_status);
    track.length = 1;
  }
  track.message[static_cast<std::size_t>(track.length++)] = value;
  const int status = track.message[0];
  if (status < 0xF0) {
    track.running_status = status;
  }
  // The conductor's commands have a parameter from E0 to EF.
  const int wanted = requested_ == kConductor ? (status >= 0xE0 && status < 0xF0 ? 2 : 1) : message_length(status);
  if (track.length < wanted) {
    return;
  }
  track.waiting = true;
  const int number = requested_;
  requested_ = -1;
  expect_ = Expect::Nothing;
  if (track.counter == 0) {
    perform(track, number);
  }
  next_request();
}

void Mpu401::write_data(std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  if (uart_) {
    send(value);
    return;
  }
  switch (expect_) {
  case Expect::Parameter:
    set_parameter(parameter_of_, value);
    expect_ = requested_ >= 0 ? Expect::TrackTime : Expect::Nothing;
    break;
  case Expect::Message:
    if (message_size_ == 0) {
      message_wanted_ = value >= 0x80 ? message_length(value) : 1;
    }
    send(value);
    if (++message_size_ == message_wanted_) {
      expect_ = requested_ >= 0 ? Expect::TrackTime : Expect::Nothing;
    }
    break;
  case Expect::Exclusive:
    send(value);
    if (value == 0xF7) {
      expect_ = requested_ >= 0 ? Expect::TrackTime : Expect::Nothing;
    }
    break;
  case Expect::TrackTime: {
    Track& track = tracks_[static_cast<std::size_t>(requested_)];
    track.length = 0;
    if (value == kTimerOverflow) {
      // Nothing to send: only time that passes.
      track.counter = kOverflowTicks;
      track.message[0] = kMeasureEnd;
      track.length = 1;
      track.waiting = true;
      requested_ = -1;
      expect_ = Expect::Nothing;
      next_request();
      break;
    }
    track.counter = value;
    expect_ = Expect::TrackEvent;
    break;
  }
  case Expect::TrackEvent:
    event_byte(tracks_[static_cast<std::size_t>(requested_)], value);
    break;
  default:
    break;
  }
}

void Mpu401::sync_state(emu::StateArchive& archive) {
  archive.section("mpu401", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("next_tick", next_tick_);
    archive.sync("uart", uart_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queued", queued_);
    archive.sync("expect", expect_);
    archive.sync("parameter_of", parameter_of_);
    archive.sync_array("message", std::span(message_));
    archive.sync("message_size", message_size_);
    archive.sync("message_wanted", message_wanted_);
    archive.sync("requested", requested_);
    archive.sync("requests", requests_);
    for (Track& track : tracks_) {
      archive.sync("counter", track.counter);
      archive.sync_array("event", std::span(track.message));
      archive.sync("length", track.length);
      archive.sync("running_status", track.running_status);
      archive.sync("waiting", track.waiting);
      archive.sync("ended", track.ended);
    }
    archive.sync("active_tracks", active_tracks_);
    archive.sync("conductor_on", conductor_on_);
    archive.sync("playing", playing_);
    archive.sync("clock_to_host", clock_to_host_);
    archive.sync("tempo", tempo_);
    archive.sync("relative_tempo", relative_tempo_);
    archive.sync("timebase", timebase_);
    archive.sync("host_rate", host_rate_);
    archive.sync("host_count", host_count_);
  });
}

} // namespace vitrine::devices
