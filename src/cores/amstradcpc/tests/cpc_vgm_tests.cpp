// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CPC's PSG recorded as a VGM log: BASIC's SOUND, its writes at their moments, on the PSG's 1 MHz.

#include "cores/amstradcpc/tests/cpc_test_support.h"
#include "cores/jukebox/vgm.h"
#include "jukebox/rip/vgm_recorder.h"

#include <memory>

using namespace cpc_test;

TEST_CASE("CPC VGM: SOUND's PSG writes are logged at their moments", "[amstradcpc][vgm]") {
  auto s = boot();
  run(*s, 250);
  type(*s, "sound 1,200,200,15", false);
  jukebox::VgmRecorder rec(*s);
  const auto enter = input_of(*s, {"Key RETURN"});
  const auto idle = s->make_input();
  for (int i = 0; i < 160; ++i) {
    s->run_frame(i < 4 ? enter : idle);
    rec.frame_done();
  }
  const auto bytes = rec.whole({});
  const auto log = cores::vgm::parse(bytes);
  REQUIRE(log.has_value());
  CHECK(log->ay_clock == 1'000'000);
  CHECK(log->saa_clock == 0);
  // 160 frames of about 79,872 T-states at 4 MHz
  CHECK(log->total_samples > 160 * 79'000ull * 44'100 / 4'000'000);
  CHECK(log->total_samples < 160 * 81'000ull * 44'100 / 4'000'000);

  cores::vgm::Player p(std::make_shared<const cores::vgm::File>(*log));
  std::vector<cores::vgm::Write> w;
  std::uint64_t at = 0;
  bool tone = false, loud = false, quiet_after = false;
  for (int span = 0; span < 200 && !p.ended(); ++span) {
    p.next(882, w);
    for (const auto& x : w) {
      if (at + x.at == 0) {
        continue;  // the registers as recording began
      }
      tone |= x.reg == 0 && x.value == 200;
      loud |= x.reg == 8 && x.value == 15;
      quiet_after |= loud && x.reg == 8 && x.value == 0;
    }
    at += 882;
  }
  CHECK(tone);         // channel A's period: 200
  CHECK(loud);         // at volume 15
  CHECK(quiet_after);  // and two seconds later, silent again
}
