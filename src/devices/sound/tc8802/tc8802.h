// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) Jonathan Gevaryahu, Klaus Hotsummer
// Derived from: MAME @ 83f41d69 src/devices/sound/tc8802.cpp, tc8802.h (pull request 16403)

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Toshiba's TC8802AF, a speech synthesiser: linear prediction with ten reflection coefficients, from frames of up to 56
// bits in its own ROM or in serial ROMs beside it. Unlike its relatives it reads its ROMs out to the computer too, four
// bits at a time. See README.md for the commands and the frames.
class Tc8802 {
public:
  static constexpr std::size_t kInternalSize = 0x2000;

  // `external` is what is on the serial ROMs' bus, from address 0; beyond it reads as FFh.
  void set_roms(std::span<const std::uint8_t> internal, std::span<const std::uint8_t> external);
  // The clock that run_to() counts in, which is also the synth's.
  void set_clock(int ticks_per_second) { clock_ = ticks_per_second; }
  void set_volume(int percent) { volume_ = percent; }
  void reset();

  // Makes the sound up to `time`, in ticks from the start of the frame. Call it before a read or a write.
  void run_to(int time, StereoSynth& synth);
  // Starts the next frame's count.
  void end_frame(int time, StereoSynth& synth);

  // A command in bits 0 to 5, taken as bit 7 rises. Bit 6 is high for a computer's commands; with it low the chip would
  // say one of 64 phrases by itself, which nothing here asks for.
  void write(std::uint8_t value);
  // The last four bits of ROM that were read.
  [[nodiscard]] std::uint8_t data() const { return data_; }
  // From the command to speak until the end of what is said.
  [[nodiscard]] bool busy() const { return speaking_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kStages = 10;
  static constexpr std::size_t kValues = kStages + 2; // the energy, the pitch's period, and the coefficients

  void command(unsigned selected);
  void start();
  void stop();
  [[nodiscard]] unsigned rom_nibble(std::uint32_t address) const;
  unsigned take_bits(int count);
  // The next frame, as what the interpolation goes towards. False at the end of what is said.
  bool next_frame();
  std::int32_t next_sample();
  [[nodiscard]] std::size_t stages() const;

  std::vector<std::uint8_t> internal_;
  std::vector<std::uint8_t> external_;
  int clock_ = 1;
  int volume_ = 100;
  int time_ = 0;           // where the last run_to() got to in this frame
  std::int64_t phase_ = 0; // towards the next sample, in ticks times the sample rate
  std::int32_t level_ = 0; // the output as the synth has it

  std::uint8_t written_ = 0;
  std::uint8_t condition_ = 0;
  std::uint8_t conditions_ = 0; // how many of its nibbles have come
  std::uint8_t addresses_ = 0;  // likewise
  std::uint32_t address_ = 0;   // in bytes
  std::uint32_t reading_ = 0;   // in nibbles
  bool turned_ = false;         // the first read has been, which brings nothing
  std::uint8_t data_ = 0;

  bool speaking_ = false;
  bool stopping_ = false;    // the last frame fades out
  std::uint32_t bit_ = 0;    // the next of the speech
  std::uint16_t sample_ = 0; // of the frame
  std::uint16_t pitch_count_ = 0;
  std::uint8_t pitch_ = 0; // the last code
  std::uint16_t noise_ = 1;
  std::array<std::int32_t, 2> glottal_{};
  std::array<std::uint8_t, kStages> indices_{}; // a frame that repeats keeps them
  std::uint8_t present_ = 0;                    // how many of them the last whole frame had
  std::array<std::int32_t, kValues> from_{};
  std::array<std::int32_t, kValues> to_{};
  std::array<std::int32_t, kStages> delay_{};
};

} // namespace vitrine::devices
