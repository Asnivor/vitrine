// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, cdd.cpp, Copyright (c) 2004-2025 ares team, Near et al

#pragma once

#include "cores/megadrive/cd_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::megadrive {

// Pioneer's PD6103A in the LaserActive, by which the Sega module works the player: 32 registers in and 32 out. The
// trays, the disc's motion, seeking, points to stop at, playing by steps, and the mixing of the sound. Compact discs
// only: a LaserDisc's picture and its analogue sound aren't here.
class LaserPlayer {
public:
  static constexpr std::size_t kRegisters = 32;

  explicit LaserPlayer(CdDrive& drive) : drive_(drive) {}

  void power_on();
  // The console's way to begin anew, which leaves the picture's and the sound's mixing alone.
  void reset_drive();
  // Another disc has come through the tray, or it is taken out.
  void change_disc(bool there);

  // FD0000h to FDFFFFh of the second processor, odd bytes.
  [[nodiscard]] std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);

  void tick(); // 75 in a second, after the drive's
  // What becomes of a sample of the disc.
  [[nodiscard]] CdDrive::Sample mix(CdDrive::Sample sample) const;

  void sync_state(emu::StateArchive& archive);

private:
  using Registers = std::array<std::uint8_t, kRegisters>;
  enum Mechanics : std::uint8_t { kOpen = 1, kClosed = 2, kUnloaded = 3, kLoaded = 4, kRunning = 5 };
  enum Playback : std::uint8_t { kNormal = 0, kSkipping = 1, kStepping = 2, kFast = 3 };

  [[nodiscard]] bool has_disc() const { return drive_.disc() != nullptr; }
  [[nodiscard]] std::uint8_t output(std::size_t reg);
  [[nodiscard]] std::uint8_t inquiry(std::size_t part) const;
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

  CdDrive& drive_;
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
  std::array<std::uint8_t, 4> target_{}; // track or 0, minute, second, frame, in decimal digits
  bool target_in_track_ = false;
  std::array<std::uint8_t, 3> stop_{};
  bool stopped_ = false;
};

} // namespace vitrine::cores::megadrive
