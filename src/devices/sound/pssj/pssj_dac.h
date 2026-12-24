// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The converter in Tandy's PSSJ (8079021: parallel port, sound, serial port and joysticks in one chip), of the Tandy
// 1000 TL and SL and what followed them, from its specification in the TL's Technical Reference Manual. The chip's
// SN76496 is Sn76489's; this is the rest of its sound, at four ports:
//
//   0  mode: bits 0-1 joysticks, a sound channel, recording, or bytes to the converter; bit 2 DMA; bit 3 low clears the
//      interrupt; bit 4 lets the end of a DMA block interrupt
//   1  a byte for the converter, or the sound channel's wave
//   2  the low eight bits of a divider of 3.58 MHz
//   3  its high four, and in bits 5-7 the volume
//
// Time is in clocks of that 3.58 MHz. Nothing is plugged in to record from: it takes silence.
class PssjDac {
public:
  static constexpr std::int64_t kNever = INT64_MAX;

  void reset();

  [[nodiscard]] std::uint8_t read(int port) const;
  // Run to the time of a write first.
  void write(int port, std::uint8_t value);

  // `frame_start` is the time of the synth's 0.
  void run_to(std::int64_t time, StereoSynth& synth, std::int64_t frame_start);
  // When it next wants a byte.
  [[nodiscard]] std::int64_t next_event() const { return moving() ? tick_ : kNever; }

  [[nodiscard]] bool data_request() const { return moving() && request_; }
  void dma_write(std::uint8_t value);
  std::uint8_t dma_read();
  void terminal_count();
  [[nodiscard]] bool interrupt() const { return finished_ && (mode_ & kInterruptEnable) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Function : std::uint8_t { kJoysticks = 0, kSoundChannel = 1, kRecord = 2, kDirect = 3 };
  static constexpr std::uint8_t kDmaEnable = 0x04;
  static constexpr std::uint8_t kInterruptAllowed = 0x08;
  static constexpr std::uint8_t kInterruptEnable = 0x10;

  [[nodiscard]] int function() const { return mode_ & 3; }
  // Bytes go by DMA.
  [[nodiscard]] bool moving() const { return function() >= kRecord && (mode_ & kDmaEnable) != 0; }
  [[nodiscard]] int period() const;
  [[nodiscard]] int wave() const;
  [[nodiscard]] int level() const;
  void step();

  std::uint8_t mode_ = 0;
  std::uint8_t wave_ = 0;
  std::uint8_t divider_low_ = 0;
  std::uint8_t divider_high_ = 0; // and the volume
  std::uint8_t data_ = 0;         // what the converter has
  std::uint8_t next_ = 0;         // and will have at the end of the period
  std::uint8_t wave_step_ = 0;    // of 32
  bool request_ = false;
  bool finished_ = false; // a DMA block has ended
  std::int64_t time_ = 0;
  std::int64_t tick_ = 0; // the end of the divider's period
  int heard_ = 0;         // the level the synth has
};

} // namespace vitrine::devices
