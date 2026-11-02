// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::host {

// What a machine sent out of its MIDI socket (emu::MidiOut), as a Standard MIDI File: format 0, one track, the
// times kept to a quarter of a millisecond (2000 ticks a beat at 120 bpm), from the first message.
//
// The bytes are read as a MIDI device reads them:
// - channel messages, running status included, are stored whole;
// - a system exclusive message (&F0 ... &F7) as SMF's &F0 event, and the system common ones as &F7 "escapes";
// - real-time bytes (&F8-&FF: clock, start, stop, active sensing...) are dropped, as SMF has no place for them;
// - a message cut short by another status byte is dropped.
class MidiFileWriter {
public:
  void add(std::span<const emu::MidiOut::Byte> bytes);
  [[nodiscard]] bool empty() const { return events_.empty(); }
  [[nodiscard]] std::size_t messages() const { return events_.size(); }
  [[nodiscard]] std::vector<std::uint8_t> smf() const;

  static constexpr int kTicksPerBeat = 2000;
  static constexpr int kMicrosecondsPerBeat = 500'000;

private:
  struct Event {
    std::uint64_t time_us = 0;
    std::vector<std::uint8_t> bytes;  // as the track stores them, after the delta time
  };
  void emit(std::uint64_t time_us, std::vector<std::uint8_t> bytes);

  std::vector<Event> events_;
  std::uint8_t status_ = 0;  // the running status (0: none)
  int need_ = 0;             // its data bytes
  std::vector<std::uint8_t> data_;
  bool in_sysex_ = false;
  std::vector<std::uint8_t> sysex_;
};

} // namespace vitrine::host
