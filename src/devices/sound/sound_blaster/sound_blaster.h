// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Creative's Sound Blasters without their FM chips: the DSP (the processor that plays and records samples), its
// converters and the mixer. Written from the Sound Blaster Series Hardware Programming Guide.
//
// The host's times are in clocks of `clock_hz`. Its DMA controller asks byte_request() and word_request(), and moves a
// byte or a word for each.
class SoundBlaster {
public:
  enum class Model : std::uint8_t { k15, k20, kPro, k16 };
  static constexpr std::int64_t kNever = INT64_MAX;

  struct Config {
    Model model = Model::k20;
    std::int64_t clock_hz = 1'000'000;
    std::int64_t sound_ticks = 1; // host clocks to one of the synth's
    int interrupt = 7;
    int byte_channel = 1;
    int word_channel = 5; // the 16's
  };
  explicit SoundBlaster(const Config& config);

  void reset();

  // The card's 16 ports, less those of its FM chip.
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_ < answer_time_ ? event_ : answer_time_; }
  [[nodiscard]] bool interrupt() const { return byte_interrupt_ || word_interrupt_; }
  [[nodiscard]] int interrupt_line() const { return interrupt_line_; }
  [[nodiscard]] int byte_channel() const { return byte_channel_; }
  [[nodiscard]] int word_channel() const { return word_channel_; }

  [[nodiscard]] bool byte_request() const { return !wide_ && wants_data(); }
  [[nodiscard]] bool word_request() const { return wide_ && wants_data(); }
  std::uint8_t dma_read(); // a recording: there is nothing at the input but silence
  std::uint16_t dma_read_word();
  void dma_write(std::uint8_t value);
  void dma_write_word(std::uint16_t value);

  // The frame that begins at `start` puts its steps into `synth` from there on.
  void begin_frame(std::int64_t start) { frame_start_ = start; }
  void set_synth(StereoSynth* synth) { synth_ = synth; }

  // What the mixer lets through of its other inputs, of 256.
  struct Gain {
    int left = 256;
    int right = 256;
  };
  [[nodiscard]] Gain fm_gain() const { return gain(kFm); }
  [[nodiscard]] Gain cd_gain() const { return gain(kCd); }

  // What the system has sent to the MIDI connector.
  bool take_midi(std::uint8_t& value);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { kIdle, kPlaying, kRecording, kSilence };
  enum Input : std::uint8_t { kMaster, kVoice, kFm, kCd };
  static constexpr std::size_t kFifoBytes = 16;

  [[nodiscard]] bool wants_data() const;
  void command_byte(std::uint8_t value, std::int64_t time);
  void execute(std::int64_t time);
  void execute_transfer(std::int64_t time);
  void answer(std::uint8_t value);
  void start(Mode mode, bool automatic, int bytes, std::int64_t time);
  void stop();
  void end_block();
  void play_sample(std::int64_t time);
  [[nodiscard]] int take_value();
  [[nodiscard]] int decode_adpcm();
  void put_level(int left, int right, std::int64_t time);
  void update_level(std::int64_t time);
  void set_time_constant(std::uint8_t value);
  [[nodiscard]] std::int64_t sample_ticks() const;
  void restart_dsp();
  void reset_mixer();
  [[nodiscard]] std::uint8_t read_mixer() const;
  void write_mixer(std::uint8_t value);
  [[nodiscard]] Gain gain(Input input) const;

  Config config_;
  StereoSynth* synth_ = nullptr;
  std::int64_t frame_start_ = 0;

  int interrupt_line_, byte_channel_, word_channel_;

  // The way in and out of the DSP.
  bool in_reset_ = false;
  std::int64_t answer_time_ = kNever; // when the DSP has restarted
  std::array<std::uint8_t, 64> answers_{};
  std::uint8_t answer_first_ = 0, answer_count_ = 0;
  std::uint8_t last_answer_ = 0xFF;
  std::uint8_t command_ = 0;
  std::uint8_t parameters_ = 0, wanted_ = 0; // how many it has and how many it takes
  std::array<std::uint8_t, 4> parameter_{};
  std::int64_t busy_until_ = 0;
  std::uint8_t test_register_ = 0;
  bool byte_interrupt_ = false, word_interrupt_ = false;
  std::uint8_t midi_ = 0;
  bool midi_sent_ = false;

  // The transfer.
  Mode mode_ = Mode::kIdle;
  bool automatic_ = false, ending_ = false, paused_ = false;
  bool wide_ = false, stereo_ = false, is_signed_ = false;
  bool high_speed_ = false;
  bool speaker_ = false;
  std::uint8_t adpcm_bits_ = 0;
  std::uint8_t adpcm_byte_ = 0, adpcm_left_ = 0, adpcm_step_ = 0;
  std::uint8_t adpcm_value_ = 0x80;
  bool adpcm_reference_ = false; // the next byte is the first value
  std::uint8_t time_constant_ = 0x83;
  std::int32_t rate_ = 0;      // or 0: by the time constant
  std::int32_t block_ = 0x800; // bytes or words of the automatic transfers
  std::int32_t length_ = 0, to_fetch_ = 0, to_play_ = 0;
  std::array<std::uint8_t, kFifoBytes> fifo_{};
  std::uint8_t fifo_count_ = 0;
  std::int64_t event_ = kNever;
  std::int32_t left_ = 0, right_ = 0;         // the converters
  std::int32_t left_out_ = 0, right_out_ = 0; // what the synth has been given

  std::uint8_t mixer_index_ = 0;
  std::array<std::uint8_t, 256> mixer_{};
};

} // namespace vitrine::devices
