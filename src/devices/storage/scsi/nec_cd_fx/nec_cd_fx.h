// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Damian Rogers
// Derived from: MAME @ db241df3f0 src/devices/bus/nscsi/pcfxcd.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ide/atapi_cd.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's CD-ROM DRIVE:FX, the PC-FX's own: a double-speed drive with a lid, which has SCSI-2's commands and NEC's older
// ones for sound. The initiator has the bus's phase and request lines, and hands over a byte per handshake; the
// machine calls run_to() when next_event() has come. See README.md.
//
// Time is in clocks of the machine's choosing.
class NecCdFx {
public:
  // As a controller numbers them: MSG, C/D, I/O.
  enum Phase : std::uint8_t { kDataOut = 0, kDataIn = 1, kCommand = 2, kStatus = 3, kMessageOut = 6, kMessageIn = 7 };
  static constexpr int kId = 2;
  static constexpr int kSampleRate = 44'100;

  explicit NecCdFx(std::int64_t clock_hz);

  // The disc has to outlive its stay; null for none, with the lid open. `restored`: a state put it there.
  void set_disc(const optical::CdImage* disc, bool restored);

  void power_on();
  void reset(); // the bus's line
  bool select(std::uint8_t ids, bool attention, std::int64_t clock);
  void set_attention(bool on, std::int64_t clock);
  void acknowledge(std::uint8_t value);
  void release_acknowledge(std::int64_t clock);
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] bool request() const { return request_; }
  [[nodiscard]] Phase phase() const { return phase_; }
  [[nodiscard]] std::uint8_t data() const;

  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_to(std::int64_t clock);

  // One pair of samples, kSampleRate a second. Every sixth brings a symbol of the subcode while a track plays.
  struct Sound {
    std::int16_t left = 0, right = 0;
    bool symbol = false;
    std::uint8_t subcode = 0; // bit 7: a block's second symbol; then Q to W
  };
  Sound sample();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBuffer = 2048;
  // As the command for the Q channel gives them.
  enum class Audio : std::uint8_t { Playing = 0, Still = 1, Paused = 2, Stopped = 3 };

  void enter(Phase phase, std::size_t length, std::int64_t clock, std::int64_t delay);
  void advance_phase(std::int64_t clock);
  void finish(std::uint8_t status, std::int64_t clock);
  void good(std::int64_t clock) { finish(0, clock); }
  void fail(std::uint8_t key, std::uint8_t code, std::int64_t clock);
  void reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::int64_t clock);
  void abort();

  void execute(std::int64_t clock);
  void execute_plain(std::int64_t clock);
  void read(std::uint32_t block, std::uint32_t count, std::int64_t clock);
  void send_sector(std::int64_t clock);
  [[nodiscard]] std::int64_t sector_wait(std::int64_t clock);
  void read_header(std::int64_t clock);
  void start_or_stop(std::int64_t clock);
  void play_track(std::int32_t from, std::int32_t to, std::int64_t clock);
  void set_start(std::int64_t clock);
  void set_end(std::int64_t clock);
  void pause(Audio how, std::int64_t clock);
  void read_q(std::int64_t clock);
  void read_place(std::int64_t clock);
  void read_directory(std::int64_t clock);
  void play(std::int32_t from, std::int32_t to);
  // The address in a command of NEC's, or -1.
  [[nodiscard]] std::int32_t nec_address() const;
  [[nodiscard]] std::int32_t track_start(int number) const;
  [[nodiscard]] std::array<std::uint8_t, 12> q_at(std::int32_t block) const;

  std::int64_t second_;
  std::int64_t sector_; // clocks that one takes to pass under the head
  std::int64_t byte_;   // and from one handshake to the next request
  AtapiCd plain_;       // the commands it has in common with every drive
  const optical::CdImage* disc_ = nullptr;
  bool changed_ = false;
  std::uint8_t sense_key_ = 0, sense_code_ = 0;

  bool busy_ = false;
  bool request_ = false;
  bool attention_ = false;
  Phase phase_ = kCommand;
  std::int64_t next_event_ = INT64_MAX;
  std::array<std::uint8_t, 12> command_{};
  std::array<std::uint8_t, kBuffer> buffer_{};
  std::uint32_t position_ = 0, length_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t message_ = 0;

  // A read under way: the next sector to hand over, how many of them, how many the drive has yet to read and has in
  // its memory, and when the one under the head will be through.
  std::uint32_t block_ = 0;
  std::uint32_t blocks_ = 0;
  std::uint32_t to_read_ = 0;
  std::uint32_t held_ = 0;
  std::int64_t read_done_ = 0;
  std::int32_t head_ = 0;

  Audio audio_ = Audio::Stopped;
  bool repeats_ = false;
  bool muted_ = false;
  std::int32_t audio_from_ = 0, audio_at_ = 0, audio_to_ = 0;
  int audio_sample_ = 0; // of the sector
  std::array<std::uint8_t, 12> q_{};
  std::array<std::uint8_t, optical::kRawSectorBytes> audio_sector_{};
  std::int32_t audio_sector_held_ = INT32_MIN; // which one that is; not state
};

} // namespace vitrine::devices
