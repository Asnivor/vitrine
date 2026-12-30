// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/hx20/mcass.cpp and mcass.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::hx20 {

// The microcassette drive that plugs into the HX-20's cartridge bay. The machine works it entirely by itself: it shifts
// commands into the drive's register to play, record, wind and rewind and to move the head, and counts the take-up reel's
// turns to know where on the tape it is.
//
// A tape is a list of the times, in cycles of play from its start, at which its signal changes; it starts low.
class Microcassette final : public QueuedSlot<std::vector<std::uint32_t>>, public emu::DriveLight {
public:
  static constexpr int kClockHz = 614'400;

  Microcassette();

  // The machine without its batteries. The tape stays where it is.
  void power_on();
  void advance(int cycles);

  // ---- what the machine drives ----
  void set_clock(bool level);
  void set_command_data(bool level) { command_data_ = level; }
  void set_power(bool on);
  void set_write_data(bool level);

  // ---- what it reads ----
  // The reel's counter or, with the motors' power off, whether a tape is in.
  [[nodiscard]] bool counter_line() const;
  // The signal from the tape or, with the clock high, whether it can be written.
  [[nodiscard]] bool data_line() const;
  // The counter or, with the clock high, whether the head is on the tape.
  [[nodiscard]] bool sense_line() const;

  // How far along the tape is, in seconds of play.
  [[nodiscard]] double position_seconds() const;

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return movement() != Movement::Stopped; }
  [[nodiscard]] std::string light_label() const override { return "Microcassette"; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Movement : std::uint8_t { Stopped, Play, Forward, Rewind };

  void changed(bool restored) override;
  [[nodiscard]] bool tape_in() const { return queue_.current().has_value(); }
  [[nodiscard]] bool head_on() const;
  [[nodiscard]] Movement movement() const;
  [[nodiscard]] bool counter() const;
  [[nodiscard]] std::uint32_t play_time() const;
  void command_changed();
  void find_edge();
  void move(int cycles);
  void write_edge();
  void stop_recording();

  std::vector<std::uint32_t> edges_;
  std::size_t edge_ = 0;     // how many of them are behind the head
  std::size_t overrun_ = 0;  // while recording: old ones the head has passed, to be written over
  bool old_level_ = false;   // while recording: the level the old signal has here
  bool recording_ = false;
  bool recorded_ = false;    // the tape isn't what was put in
  bool protected_ = false;   // its tab is out
  std::int64_t position_ = 0; // in 256ths of a cycle of play
  int winding_ = 0;           // cycles of winding not yet counted
  int cam_ = 0;               // the head's, in cycles of its turn
  std::uint8_t command_ = 0;
  bool clock_level_ = false;
  bool command_data_ = false;
  bool power_ = false;
  bool write_level_ = false;
};

} // namespace vitrine::cores::hx20
