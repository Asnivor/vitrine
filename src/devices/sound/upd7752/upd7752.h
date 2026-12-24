// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// NEC's uPD7752 speech synthesiser, of the PC-6001mkII, the PC-6601 and their SR models. The computer's ROM sends it a
// frame of seven parameter bytes for each 10 or 20 ms of speech: five formant filters' frequencies and bandwidths as
// changes from the last frame, an amplitude, a pitch, and whether the source is voiced. The chip interpolates between
// frames and makes 10,000 samples a second.
//
// Ports: 0 the status (read) and the parameters (write), 2 the mode, 3 the command.
//
// The synthesis is cisc's reconstruction (d7752.c), which found the filters' coefficients by ear and measurement, not
// from the chip; the handshake is as the machines' ROMs use it. The five phrases in the chip's own ROM (commands 0 to
// 4) are not dumped: asked for one, it says nothing.
class Upd7752 {
public:
  enum Status : std::uint8_t { kBusy = 0x80, kRequest = 0x40, kExternal = 0x20, kError = 0x10 };

  // The clock that run_to() counts in, which is also the synth's.
  void set_clock(int ticks_per_second) { clock_ = ticks_per_second; }
  void reset();

  // Makes the sound up to `time`, in ticks from the start of the frame. Call it before a port is read or written.
  void run_to(int time, StereoSynth& synth);
  // Starts the next frame's count.
  void end_frame(int time, StereoSynth& synth);

  void write(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read(int port) const;

  // The chip asks for each parameter byte with an edge on REQ, which the SR models wire to an interrupt.
  [[nodiscard]] bool take_request() {
    const bool wanted = request_edge_;
    request_edge_ = false;
    return wanted;
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFormants = 5;
  static constexpr int kParameters = 7;
  // The filters' coefficients and the source, in 16.16 fixed point.
  struct Coefficients {
    std::array<std::int32_t, kFormants> frequency{};
    std::array<std::int32_t, kFormants> bandwidth{};
    std::int32_t amplitude = 0;
    std::int32_t pitch = 0;
  };

  void start();
  void stop();
  void request();
  void frame_boundary();
  void load_frame();
  int next_sample();
  static void sync_coefficients(emu::StateArchive& archive, Coefficients& coefficients);

  int clock_ = 1;
  int time_ = 0;                  // where the last run_to() got to in this frame
  std::int64_t phase_ = 0;        // towards the next sample, in ticks times the sample rate
  int level_ = 0;                 // the output as the synth has it
  std::uint8_t status_ = 0;
  std::uint8_t mode_ = 0;
  bool request_edge_ = false;

  std::array<std::uint8_t, kParameters> parameters_{};
  int received_ = 0;              // bytes of the frame being sent
  int repeats_ = 0;               // frames still to come that send only their amplitude and pitch
  bool ready_ = false;            // a whole frame is waiting
  bool last_ = false;             // its frame count was zero: the message ends here

  int samples_ = 0;               // left in the frame being spoken
  bool speaking_ = false;         // that frame has parameters (the first one, while the chip waits for them, has none)
  bool voiced_ = false, noisy_ = false;
  Coefficients current_, target_, step_;
  std::array<std::array<std::int32_t, 2>, kFormants> delay_{};
  int pitch_count_ = 0;
  std::uint32_t noise_ = 1;
};
} // namespace vitrine::devices
