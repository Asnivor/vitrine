// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/crossbar.c
//   Falcon Crossbar (Matrice) emulation, (C) Laurent Sallafranque and Hatari contributors
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#pragma once

#include "devices/cpu/dsp56001/dsp56001.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::falcon030 {

// The Falcon's sound: the DMA channels that play and record, the DSP's serial port and the codec, joined by a matrix
// in which each receiver chooses one source. The words of all the tracks follow one another on each connection, at a
// rate divided from the codec's 25.175 MHz crystal or from the board's 32 MHz, or at one of the STE's four rates.
//
// Nothing is plugged into the external connector or the microphone socket: the first is absent and the second silent.
class Crossbar {
public:
  Crossbar();

  void reset(std::int64_t now);

  // FF8900 to FF8943, by the offset.
  static constexpr int kRegisters = 0x44;
  [[nodiscard]] std::uint8_t read(int offset) const;
  void write(int offset, std::uint8_t value, devices::Dsp56001& dsp);

  // Runs to `now`, in the master clock; never past next_event() in one go.
  void advance(std::int64_t now, std::span<std::uint8_t> ram, devices::Dsp56001& dsp);
  [[nodiscard]] std::int64_t next_event() const;

  // The two lines to the MFP: SNDINT to GPIP 7 and SOUNDINT to timer A's input. Low while the channel that FF8900
  // chooses is running.
  [[nodiscard]] bool gpip_line() const { return !line_low(kPlayGpip, kRecordGpip); }
  [[nodiscard]] bool timer_line() const { return !line_low(kPlayTimer, kRecordTimer); }
  // A channel has begun its buffer again since last asked: the lines it drives were high for a moment.
  [[nodiscard]] bool take_repeat(bool& gpip, bool& timer);

  // The codec's output for the frame that ends now, with the YM2149's samples mixed in as its registers say.
  emu::AudioView finish(std::int64_t now, std::span<const std::int16_t> psg);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kPlayGpip = 0x01;
  static constexpr std::uint8_t kRecordGpip = 0x02;
  static constexpr std::uint8_t kPlayTimer = 0x04;
  static constexpr std::uint8_t kRecordTimer = 0x08;

  enum class Rate { kCodec, kBoard };
  static constexpr int kTaps = 12;
  static constexpr int kSteps = 4;

  struct Channel {
    std::uint32_t start = 0; // as set
    std::uint32_t end = 0;
    std::uint32_t from = 0; // of the buffer being played or recorded
    std::uint32_t to = 0;
    std::uint32_t offset = 0;
    bool running = false;
    bool looping = false;
  };
  // Words fall due when `phase` reaches `period`; it grows by `step` a clock.
  struct Clock {
    std::int64_t phase = 0;
    std::int64_t step = 1;
    std::int64_t period = 1;
    [[nodiscard]] std::int64_t due() const { return (period - phase + step - 1) / step; }
  };

  [[nodiscard]] bool line_low(std::uint8_t play, std::uint8_t record) const {
    return ((registers_[0] & play) != 0 && play_.running) || ((registers_[0] & record) != 0 && record_.running);
  }
  [[nodiscard]] int words_a_frame() const { return ((registers_[0x20] & 3) + 1) * 2; }
  [[nodiscard]] bool ste_rates() const { return (registers_[0x35] & 15) == 0; }
  [[nodiscard]] bool muted() const;
  [[nodiscard]] bool idle() const;
  // The sources that the receivers in FF8932 choose: 0 the DMA, 1 the DSP, 2 the external connector, 3 the ADC.
  [[nodiscard]] int dma_source() const { return registers_[0x33] >> 1 & 3; }
  [[nodiscard]] int dsp_source() const { return registers_[0x33] >> 5 & 3; }
  [[nodiscard]] int dac_source() const { return registers_[0x32] >> 5 & 3; }

  void set_rates();
  void control_written();
  void begin(Channel& channel);
  void finish_buffer(Channel& channel, bool playing);
  void tick(Rate rate, std::span<std::uint8_t> ram, devices::Dsp56001& dsp);
  void play_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp);
  void dsp_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp);
  void adc_word(std::span<std::uint8_t> ram, devices::Dsp56001& dsp);
  void to_dsp(std::uint32_t value, bool first, devices::Dsp56001& dsp);
  void to_record(int value, std::span<std::uint8_t> ram);
  void to_dac(int value, int position);
  void emit(std::int64_t until);

  std::array<std::uint8_t, kRegisters> registers_{};
  Channel play_;
  Channel record_;
  Clock codec_clock_;
  Clock board_clock_;
  std::int64_t time_ = 0;
  int play_position_ = 0; // within a frame of all the tracks
  int dsp_position_ = 0;
  int adc_position_ = 0;
  bool play_paced_ = false;     // the DSP asks for each word
  bool play_wanted_ = false;    // and has asked
  std::uint16_t play_last_ = 0; // the word before
  bool repeated_gpip_ = false;
  bool repeated_timer_ = false;

  // The codec's converter: the last samples, newest first, and the steps in which their curve goes to the output.
  std::array<std::int16_t, kTaps> left_{};
  std::array<std::int16_t, kTaps> right_{};
  int next_left_ = 0;
  std::int64_t sample_time_ = 0;
  std::int64_t sample_period_ = 0;
  int steps_done_ = kSteps;
  int level_left_ = 0;
  int level_right_ = 0;
  std::int64_t frame_start_ = 0;
  devices::StereoSynth synth_;
  std::array<std::int16_t, 8192> samples_{};
};

} // namespace vitrine::cores::falcon030
