// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/beam.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

namespace vitrine::host {

TEST_CASE("A tube's light over a frame is the picture's, however many refreshes it takes", "[beam]") {
  for (const double refreshes : {2.0, 2.4, 2.88, 4.0, 7.2}) {
    for (const double level : {0.0, 0.03, 0.4, 1.0}) {
      for (const double gain : {1.0, 0.5}) {
        for (const double row : {0.0, 0.31, 0.99}) {
          // a still picture, over many frames
          const double levels[3] = {level, level, level};
          const double step = 1.0 / refreshes;
          double light = 0, brightest = 0;
          double at = 0;
          const int count = static_cast<int>(refreshes * 200);
          for (int i = 0; i < count; ++i) {
            const double from = at - std::floor(at);
            const double shown = beam_light(levels, gain, row, from - 0.5, from - 0.5 + step);
            light += shown;
            brightest = std::max(brightest, shown);
            at += step;
          }
          INFO(refreshes << " " << level << " " << gain << " " << row);
          CHECK(light / count == Catch::Approx(level * gain).margin(0.005));
          CHECK(brightest <= 1.0 + 1e-9); // the display can show it
        }
      }
    }
  }
}

TEST_CASE("A dim moving point is lit in one refresh of its frame, and none after", "[beam]") {
  const double point[3] = {0.1, 0, 0}; // new in this frame
  CHECK(beam_light(point, 1, 0.0, 0.0, 0.25) == Catch::Approx(0.4));
  CHECK(beam_light(point, 1, 0.0, 0.25, 0.5) == 0);
  // halfway down, the beam is there in the second quarter
  CHECK(beam_light(point, 1, 0.3, 0.0, 0.25) == 0);
  CHECK(beam_light(point, 1, 0.3, 0.25, 0.5) == Catch::Approx(0.4));
}

TEST_CASE("The beam's clock joins its refreshes up and settles half a frame behind", "[beam]") {
  BeamClock clock;
  const double machine = 50.08, display = 144.0;
  double newest = 0, last_to = 0;
  int frames = 0;
  bool first = true;
  for (int i = 1; i < 4000; ++i) {
    const double now = i / display;
    int came = 0;
    while (newest + 1 / machine <= now) {
      newest += 1 / machine;
      clock.frame();
      ++came;
      ++frames;
    }
    const auto w = clock.refresh(machine / display, (now - newest) * machine);
    if (!first) {
      CHECK(w.from == Catch::Approx(last_to - came).margin(1e-9));
    }
    CHECK(w.to - w.from == Catch::Approx(machine / display).epsilon(0.011));
    CHECK(w.from >= -1.0); // the frames it needs are the last three
    CHECK(w.to <= 1.0);
    last_to = w.to;
    first = false;
  }
  CHECK(frames > 1300);
}

} // namespace vitrine::host
