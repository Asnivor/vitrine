// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/msm5205/msm5205.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/optical/laserdisc/laser_player.h"
#include "devices/storage/scsi/nec_cd/nec_cd.h"

#include <optional>

namespace vitrine::cores::pcengine {

class CdUnit {
public:
  // `laser`: in a LaserActive, whose player turns the disc and is worked at FF9920h to FF995Fh.
  explicit CdUnit(bool laser = false);
  void reset(const devices::optical::CdImage* disc);
  // A LaserActive's disc: a side of a LaserDisc, or null with a compact disc.
  void change_disc(const devices::optical::CdImage* disc, const devices::optical::LaserSide* side, bool restored);
  devices::optical::LaserPlayer* player() { return player_ ? &*player_ : nullptr; }
  void advance(int clocks, int frame_time, devices::StereoSynth& synth);
  std::uint8_t read(int port);
  void write(int port, std::uint8_t value);
  bool irq() const { return (s_.flags & s_.ports[2] & 0x6c) != 0; }
  bool unlocked() const { return (s_.ports[7] & 128) != 0; }
  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, 65536> adpcm_{};
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, 2048> backup_{'H', 'U', 'B', 'M', 0, 0x88, 0x10, 0x80};

private:
  static constexpr int kClock = 21'477'270;
  void bus();
  void acknowledge();
  void control(std::uint8_t value);
  void consume();
  int gain() const; // of the fader, of 256
  bool next_sample();
  void mix(int time, devices::StereoSynth& synth);

  devices::NecCd drive_{kClock};
  std::optional<devices::optical::LaserPlayer> player_;
  devices::optical::DiscHead::Sample both_; // the disc's two sounds from the player
  int sector_sample_ = 0;
  devices::Msm5205 decoder_;
  struct Registers {
    std::array<std::uint8_t, 16> ports{};
    std::uint64_t time = 0, fade_start = 0;
    std::uint64_t ack = 0, reading = 0, writing = 0;
    std::uint32_t audio_phase = 0, voice_phase = 0;
    int left = 0, right = 0;
    std::int16_t cd_left = 0, cd_right = 0;
    std::uint16_t latch = 0, reader = 0, writer = 0, length = 0;
    std::uint8_t flags = 0, input = 0, output = 0, sample = 0;
    bool low = false;
  } s_;
};
} // namespace vitrine::cores::pcengine
