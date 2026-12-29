// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, cdd.cpp, Copyright (c) 2004-2025 ares team, Near et al

#pragma once

#include "devices/storage/optical/laserdisc/disc_head.h"
#include "devices/storage/optical/laserdisc/laser_disc.h"
#include "devices/storage/optical/laserdisc/laser_picture.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices::optical {

// Pioneer's PD6103A in the LaserActive, by which a module works the player: 32 registers in and 32 out. The trays, the
// disc's motion, seeking, points to stop at, playing by steps, which picture is shown, and the mixing of the sound. It
// plays compact discs and LaserDiscs.
class LaserPlayer {
public:
  static constexpr std::size_t kRegisters = 32;

  explicit LaserPlayer(DiscHead& drive) : drive_(drive) {}

  void power_on();
  // The console's way to begin anew, which leaves the picture's and the sound's mixing alone.
  void reset_drive();
  // Another disc has come through the tray, or it is taken out. The head has its digital tracks already; `side` is that
  // of a LaserDisc, or null. With `restored` the player's state follows.
  void change_disc(const LaserSide* side, bool restored);

  // FD0000h to FDFFFFh of the second processor, odd bytes.
  [[nodiscard]] std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);

  void tick(); // 75 in a second, after the drive's
  // The next of 44100 in a second: the disc's digital sound and its analogue one.
  DiscHead::Sample sample();
  // There is no sound to come: samples would all be nothing.
  [[nodiscard]] bool silent() const { return drive_.silent() && !hears_analogue(); }

  // The television's beam goes back up: the picture that has come meanwhile is the one to show.
  void begin_picture();
  // Holds until the next call.
  [[nodiscard]] LaserPicture picture() const;

  void sync_state(emu::StateArchive& archive);

private:
  // A picture as it was chosen: one stored on the side, and which of its fields.
  struct Shown {
    std::int32_t frame = -1; // none
    bool chosen = false;     // one field alone
    bool even = false;
  };
  struct Unpacked {
    std::int32_t frame = -1;
    std::vector<std::uint8_t> dots;
  };
  enum Aim : std::uint8_t { kTrackTime, kDiscTime, kFrameNumber, kVideoTime };
  using Registers = std::array<std::uint8_t, kRegisters>;
  enum Mechanics : std::uint8_t { kOpen = 1, kClosed = 2, kUnloaded = 3, kLoaded = 4, kRunning = 5 };
  enum Playback : std::uint8_t { kNormal = 0, kSkipping = 1, kStepping = 2, kFast = 3 };

  [[nodiscard]] bool has_disc() const { return drive_.disc() != nullptr; }
  [[nodiscard]] std::uint8_t output(std::size_t reg);
  [[nodiscard]] std::uint8_t inquiry(std::size_t part) const;
  [[nodiscard]] std::uint8_t video_digits(std::size_t part) const;
  void take_all();
  void take(std::size_t reg, std::uint8_t value, std::uint8_t before, bool together);
  void take_control(std::uint8_t value, std::uint8_t before);
  void take_drive(std::uint8_t value, std::uint8_t before, bool together);
  void take_playback(std::uint8_t value);
  void take_seek_mode(std::uint8_t value, std::uint8_t before);
  void enter(Mechanics state);
  void spin_up();
  void hold_or_play();
  void set_errors(bool refused, bool failed, bool halted);
  void set_pace();
  [[nodiscard]] bool names_target() const;
  bool latch_target();
  void seek();
  void seek_if_named();
  void set_stop();
  void clear_stop(std::uint8_t latched);
  void look_for_stop();
  void reach_stop();
  [[nodiscard]] std::int32_t video_place(const std::array<std::uint8_t, 4>& digits) const;
  void follow_picture();
  [[nodiscard]] bool skips(std::int32_t frame, bool first);
  void latch_picture(std::int32_t frame);
  [[nodiscard]] const std::vector<std::uint8_t>& unpack(std::int32_t frame) const;
  [[nodiscard]] bool hears_analogue() const;
  void take_analogue_level();
  [[nodiscard]] DiscHead::Sample analogue_sample(std::int32_t sector);
  [[nodiscard]] DiscHead::Sample digital_sample(DiscHead::Sample sample) const;

  DiscHead& drive_;
  const LaserSide* side_ = nullptr; // of a LaserDisc
  Registers in_{};
  Registers in_frozen_{};
  Registers out_{};
  Registers out_frozen_{};
  Registers out_written_{};                      // what a program wrote into an output,
  std::array<std::uint8_t, kRegisters> stays_{}; // and how many more reads see it
  bool in_holds_ = false;                        // inputs wait for the bit that lets them all through
  bool out_holds_ = false;

  std::uint8_t state_ = kClosed;
  std::uint8_t reported_ = kClosed; // while the mechanics move, the one before
  int busy_ = 0;                    // ticks
  bool paused_ = false;
  bool refused_ = false; // the errors: the request has no meaning,
  bool failed_ = false;  // it can't be done,
  bool halted_ = false;  // the disc stands for it

  std::uint8_t playback_ = kNormal;
  std::uint8_t speed_ = 0;
  bool backwards_ = false;
  bool stepped_from_set_ = false;
  std::int32_t stepped_from_ = 0;
  int search_ = 0; // ticks to the next leap

  bool seeks_ = false; // a request to play goes to the target
  std::uint8_t mode_ = 0;
  bool video_time_ = false;
  // In decimal digits: hour, minute, second and frame, or six digits of a picture's number. Before them the track.
  std::array<std::uint8_t, 4> target_{};
  std::uint8_t target_track_ = 0;
  std::uint8_t aim_ = kDiscTime;
  std::array<std::uint8_t, 4> stop_{};
  bool stopped_ = false;

  // ---- the picture ----
  bool sought_ = false;         // no picture has come since the head was sent elsewhere
  std::int32_t passed_ = -1;    // the last that has gone by
  std::int32_t skip_from_ = -1; // playing on while only some are shown: the first of them,
  std::uint8_t skip_speed_ = 0; // and the speed it was then
  bool held_ = false;           // the memory has a picture
  Shown latest_;
  Shown shown_;
  bool fresh_ = false; // `latest_` waits for the beam
  bool second_field_ = false;
  bool interlaced_ = false;
  bool blank_ = true;
  mutable std::array<Unpacked, 2> unpacked_; // not in the state: they are read again
  mutable std::size_t last_unpacked_ = 0;

  // ---- the analogue sound ----
  static constexpr int kSoundRun = LaserSide::kSamples;
  std::array<std::uint8_t, 2> softer_{}; // left and right, of 256
  std::array<bool, 2> muted_{};
  int fade_ = 0; // samples since the first was muted
  std::int64_t sound_at_ = 0;
  std::int32_t sound_sector_ = kNoSound; // the one read
  std::array<std::uint8_t, kRawSectorBytes> sound_{};
  static constexpr std::int32_t kNoSound = -1'000'000;
};

} // namespace vitrine::devices::optical
