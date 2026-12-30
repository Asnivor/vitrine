// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/pcd (the interface, ADPCM and fader), Copyright (c) 2004-2025 ares team,
// Near et al (ISC, licenses/ares-ISC.txt)
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/PC Engine/PCEngine.TurboCD.cs, MIT

#include "cores/pcengine/cd_unit.h"

#include <algorithm>

namespace vitrine::cores::pcengine {
namespace {
// Approximately twenty clocks of the interface's 9.217 MHz oscillator.
constexpr int kLatency = 47;
constexpr int kHalf = 4, kEnd = 8, kDone = 32, kReady = 64;
constexpr int kHold = 16, kPlay = 32, kStopAtEnd = 64;
} // namespace

CdUnit::CdUnit(bool laser) {
  if (laser) {
    drive_.turn_by_ticks();
    player_.emplace(drive_);
  }
}

void CdUnit::change_disc(const devices::optical::CdImage* disc, const devices::optical::LaserSide* side,
                         bool restored) {
  drive_.mount(disc);
  if (player_) {
    player_->change_disc(side, restored);
  }
}

void CdUnit::reset(const devices::optical::CdImage* disc) {
  s_ = {};
  s_.ports[14] = 15;
  decoder_ = {};
  decoder_.set_mode(7);
  decoder_.set_reset(false);
  drive_.mount(disc);
  both_ = {};
  sector_sample_ = 0;
  if (player_) {
    player_->power_on();
  }
}

void CdUnit::bus() {
  const auto& lines = drive_.lines();
  const int old = lines.phase();
  const bool reset = (s_.ports[4] & 2) != 0;
  drive_.step({.reset = reset, .acknowledge = s_.ack != 0 || (s_.ports[2] & 128) != 0, .data = s_.ports[1]}, s_.time);
  if (reset || !lines.busy) {
    s_.flags &= ~(kReady | kDone);
  } else if (old != lines.phase()) {
    if (lines.phase() == 1) {
      s_.flags |= kReady;
    } else if (lines.phase() == 3) {
      s_.flags = (s_.flags & ~kReady) | kDone;
      s_.ports[11] &= 0xfc;
    }
  }
}

void CdUnit::acknowledge() {
  if (drive_.lines().request && drive_.lines().phase() == 1) {
    s_.ack = s_.time + kLatency;
    bus();
  }
}

std::uint8_t CdUnit::read(int port) {
  port &= 15;
  const auto& lines = drive_.lines();
  const auto data = lines.input ? lines.data : s_.ports[1];
  switch (port) {
  case 0:
    s_.flags &= ~(kReady | kDone);
    return static_cast<std::uint8_t>((s_.ports[0] & 7) | (lines.phase() << 3) | (lines.request ? 64 : 0) |
                                     (lines.busy ? 128 : 0));
  case 1:
    return data;
  case 2:
    return s_.ports[2] | (s_.ack ? 128 : 0);
  case 3:
    s_.ports[7] &= 127;
    s_.flags ^= 2;
    return s_.flags ^ 2;
  case 5:
  case 6: {
    auto sample = (s_.flags & 2) ? s_.cd_right : s_.cd_left;
    return static_cast<std::uint8_t>(sample >> ((port - 5) * 8));
  }
  case 8:
    acknowledge();
    return data;
  case 10:
    s_.reading = s_.time + kLatency;
    return s_.input;
  case 12:
    return ((s_.flags & kEnd) ? 1 : 0) | (s_.writing ? 4 : 0) | ((s_.ports[13] & kPlay) ? 8 : 0) |
           (s_.reading ? 128 : 0);
  default:
    return s_.ports[port];
  }
}

void CdUnit::write(int port, std::uint8_t value) {
  port &= 15;
  switch (port) {
  case 0:
    drive_.step({.select = true, .data = 1}, s_.time);
    bus();
    break;
  case 2:
  case 4:
    s_.ports[port] = value;
    bus();
    return;
  case 7:
    value |= s_.ports[7] & 128;
    break;
  case 8:
  case 9:
    s_.latch = static_cast<std::uint16_t>(port == 8 ? (s_.latch & 0xff00) | value : (s_.latch & 255) | (value << 8));
    if (s_.ports[13] & kHold) {
      s_.length = s_.latch;
    }
    break;
  case 10:
    s_.output = value;
    s_.writing = s_.time + kLatency;
    break;
  case 13:
    control(value);
    return;
  case 14:
    s_.voice_phase = 0;
    break;
  case 15:
    if (value != s_.ports[15]) {
      s_.fade_start = s_.time;
    }
    break;
  }
  s_.ports[port] = value;
}

void CdUnit::control(std::uint8_t value) {
  if (value & 128) {
    s_.reading = s_.writing = 0;
    s_.reader = s_.writer = s_.length = s_.latch = 0;
    s_.input = s_.output = s_.sample = 0;
    s_.flags &= ~(kEnd | kHalf);
    s_.ports[13] = 0;
    decoder_.set_reset(true);
    decoder_.sample();
    decoder_.set_reset(false);
    return;
  }
  const int rising = value & ~s_.ports[13];
  if (rising & 2) {
    s_.writer = static_cast<std::uint16_t>(s_.latch - !(value & 1));
  }
  if (rising & 8) {
    s_.reader = static_cast<std::uint16_t>(s_.latch - !(value & 4));
  }
  if (value & kHold) {
    s_.length = s_.latch;
    s_.flags &= ~kEnd;
  }
  if (rising & kPlay) {
    s_.low = false;
    s_.flags &= ~kHalf;
  }
  if ((s_.flags & kEnd) && (value & kStopAtEnd)) {
    value &= ~kPlay;
  }
  s_.ports[13] = value;
}

void CdUnit::consume() {
  if (!(s_.ports[13] & kHold)) {
    if (s_.length) {
      --s_.length;
    }
    if (!s_.length) {
      s_.flags = (s_.flags & ~kHalf) | kEnd;
      if (s_.ports[13] & kStopAtEnd) {
        s_.ports[13] &= ~kPlay;
      }
      return;
    }
  }
  if (s_.length < 0x8000) {
    s_.flags |= kHalf;
  }
}

int CdUnit::gain() const {
  const auto fade = s_.ports[15];
  const std::uint64_t duration = (fade & 4) ? kClock * 5 / 2 : kClock * 6;
  return (fade & 8) ? static_cast<int>((duration - std::min(duration, s_.time - s_.fade_start)) * 256 / duration) : 256;
}

// Through the player, which mixes a LaserDisc's analogue sound in behind the fader.
bool CdUnit::next_sample() {
  if (!player_) {
    return drive_.sample(s_.cd_left, s_.cd_right);
  }
  if (sector_sample_ == 0) {
    drive_.tick();
    player_->tick();
  }
  sector_sample_ = (sector_sample_ + 1) % devices::NecCd::kSamples;
  drive_.set_gain((s_.ports[15] & 2) ? 256 : gain());
  both_ = player_->sample();
  s_.cd_left = static_cast<std::int16_t>(drive_.last_sample().left);
  s_.cd_right = static_cast<std::int16_t>(drive_.last_sample().right);
  return drive_.take_end();
}

void CdUnit::mix(int time, devices::StereoSynth& synth) {
  const int voices = (s_.ports[15] & 2) ? gain() : 256;
  const int cd = (s_.ports[15] & 2) ? 256 : gain();
  const int voice = (s_.ports[13] & kPlay) ? decoder_.level() * voices / 32 : 0;
  const int left = voice + (player_ ? both_.left / 2 : s_.cd_left * cd / 512);
  const int right = voice + (player_ ? both_.right / 2 : s_.cd_right * cd / 512);
  if (left != s_.left || right != s_.right) {
    synth.add_delta(static_cast<std::uint32_t>(time), left - s_.left, right - s_.right);
    s_.left = left;
    s_.right = right;
  }
}

void CdUnit::advance(int clocks, int frame_time, devices::StereoSynth& synth) {
  s_.time += clocks;
  if (s_.ack && s_.time >= s_.ack) {
    s_.ack = 0;
    bus();
  } else if (drive_.busy() && !drive_.lines().request && !s_.ack && !(s_.ports[2] & 128)) {
    bus();
  }
  if (s_.writing && s_.time >= s_.writing) {
    s_.writing = 0;
    adpcm_[s_.writer++] = s_.output;
    if (!(s_.ports[13] & kHold) && s_.length < 65535) {
      ++s_.length;
    }
    s_.flags = (s_.flags & ~kHalf) | (s_.length < 0x8000 ? kHalf : 0);
  }
  if ((s_.ports[11] & 3) && !s_.writing && drive_.lines().phase() == 1 && drive_.lines().request) {
    write(10, read(8));
  }
  if (s_.reading && s_.time >= s_.reading) {
    s_.reading = 0;
    s_.input = adpcm_[s_.reader++];
    consume();
  }
  s_.audio_phase += clocks * 44100;
  s_.voice_phase += clocks * 32000;
  const auto period = static_cast<std::uint32_t>(kClock * (16 - (s_.ports[14] & 15)));
  if (s_.voice_phase >= period) {
    s_.voice_phase -= period;
    if (s_.ports[13] & kPlay) {
      if (!s_.low) {
        s_.sample = adpcm_[s_.reader++];
      }
      decoder_.write_data(s_.low ? s_.sample & 15 : s_.sample >> 4);
      decoder_.sample();
      if (s_.low) {
        consume();
      }
      s_.low = !s_.low;
    }
    mix(frame_time, synth);
  }
  if (s_.audio_phase >= kClock) {
    s_.audio_phase -= kClock;
    if (next_sample()) {
      s_.flags |= kDone;
    }
    mix(frame_time, synth);
  }
}

void CdUnit::sync_state(emu::StateArchive& archive) {
  drive_.sync_state(archive);
  decoder_.sync_state(archive);
  archive.sync_array("ADPCM", std::span(adpcm_));
  archive.sync_array("CDRAM", std::span(ram_));
  archive.sync_array("BRAM", std::span(backup_));
  archive.sync_array("Ports", std::span(s_.ports));
  archive.sync("time", s_.time);
  archive.sync("fade_start", s_.fade_start);
  archive.sync("ack", s_.ack);
  archive.sync("reading", s_.reading);
  archive.sync("writing", s_.writing);
  archive.sync("audio_phase", s_.audio_phase);
  archive.sync("voice_phase", s_.voice_phase);
  archive.sync("left", s_.left);
  archive.sync("right", s_.right);
  archive.sync("cd_left", s_.cd_left);
  archive.sync("cd_right", s_.cd_right);
  archive.sync("latch", s_.latch);
  archive.sync("reader", s_.reader);
  archive.sync("writer", s_.writer);
  archive.sync("length", s_.length);
  archive.sync("flags", s_.flags);
  archive.sync("input", s_.input);
  archive.sync("output", s_.output);
  archive.sync("sample", s_.sample);
  archive.sync("low", s_.low);
  if (player_) {
    archive.sync("sector_sample", sector_sample_);
    archive.sync("both_left", both_.left);
    archive.sync("both_right", both_.right);
    player_->sync_state(archive);
  }
}
} // namespace vitrine::cores::pcengine
