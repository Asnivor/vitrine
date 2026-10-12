// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/audio_rate_controller.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <vector>

using vitrine::host::AudioRateController;

namespace {

constexpr int kRate = 48000;
constexpr int kDeviceBuffer = kRate * 80 / 1000;  // 80 ms

struct SimResult {
  int underruns_after_warmup = 0;
  int max_queued = 0;
  int max_buffered = 0;
  double output_ratio = 0;  // audio written / audio the device played
};

// Simulates the GUI loop: a display at `display_hz` paces the loop; the core runs at 50 Hz by the
// wall clock but its audio clock is off by `core_drift` (e.g. 1.005 = 0.5% fast); the device plays
// exactly kRate samples per second.
SimResult simulate(double display_hz, double core_drift, double seconds) {
  AudioRateController drc(kRate);
  drc.set_max_deficit(kDeviceBuffer);
  drc.set_advertised_samples_per_frame(kRate / 50.0);

  const double loop_dt = 1.0 / display_hz;
  const double frame_dt = 1.0 / 50.0;
  double time_debt = 0;
  double produced_exact = 0;
  long long produced_total = 0;
  double device_queue = 0;
  long long written = 0;
  double played = 0;
  SimResult r;
  std::vector<std::int16_t> frame;

  const int loops = static_cast<int>(seconds * display_hz);
  for (int i = 0; i < loops; ++i) {
    // The device plays for one loop period.
    const double play = std::min(device_queue, kRate * loop_dt);
    if (device_queue < kRate * loop_dt && i > display_hz * 5) {
      ++r.underruns_after_warmup;
    }
    device_queue -= play;
    played += kRate * loop_dt;

    time_debt += loop_dt;
    bool ran = false;
    while (time_debt >= frame_dt) {
      time_debt -= frame_dt;
      produced_exact += kRate * frame_dt * core_drift;
      const auto n = static_cast<long long>(produced_exact) - produced_total;
      produced_total += n;
      frame.assign(static_cast<std::size_t>(n) * 2, 1000);
      drc.push_frame(frame);
      ran = true;
    }
    if (ran) {
      const int ideal = std::max(0, kDeviceBuffer - static_cast<int>(device_queue));
      const auto out = drc.pull(ideal);
      device_queue += static_cast<double>(out.size() / 2);
      written += static_cast<long long>(out.size() / 2);
    }
    if (i > display_hz * 5) {
      r.max_queued = std::max(r.max_queued, static_cast<int>(device_queue));
      r.max_buffered = std::max(r.max_buffered, drc.buffered());
    }
  }
  r.output_ratio = static_cast<double>(written) / played;
  return r;
}

} // namespace

TEST_CASE("Rate control keeps a drifting core fed without underruns", "[host][audio]") {
  const double display = GENERATE(50.0, 60.0, 144.0);
  const double drift = GENERATE(0.995, 1.0, 1.005);
  INFO("display " << display << " Hz, core audio clock x" << drift);

  const auto r = simulate(display, drift, 600);  // ten minutes

  CHECK(r.underruns_after_warmup == 0);
  CHECK(r.max_queued <= kDeviceBuffer);
  // Little audio waits here beyond what the device holds (the hard limit is 50 ms).
  CHECK(r.max_buffered < kRate * 50 / 1000);
  // Whatever the core's clock does, the device gets exactly real time.
  CHECK(std::abs(r.output_ratio - 1.0) < 0.002);
}

TEST_CASE("Rate control fills with silence after a quiet core", "[host][audio]") {
  AudioRateController drc(kRate);
  drc.set_max_deficit(kDeviceBuffer);
  drc.set_advertised_samples_per_frame(960);
  for (int i = 0; i < 3; ++i) {
    drc.push_frame({});  // the first empty frame is tolerated, later ones become silence
  }
  CHECK(drc.buffered() == 2 * 960);
  const auto out = drc.pull(1000);
  CHECK(out.size() == 2 * 1000);
}

TEST_CASE("Rate control discard drops buffered audio", "[host][audio]") {
  AudioRateController drc(kRate);
  drc.set_max_deficit(kDeviceBuffer);
  drc.set_advertised_samples_per_frame(960);
  const std::vector<std::int16_t> frame(960 * 2, 5);
  drc.push_frame(frame);
  CHECK(drc.buffered() == 960);
  drc.discard();
  CHECK(drc.buffered() == 0);
}
