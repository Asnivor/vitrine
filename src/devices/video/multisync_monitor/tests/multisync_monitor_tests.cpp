// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::MonitorScan;
using vitrine::devices::MultisyncTimebase;

namespace {

constexpr std::int64_t kPalLine = 1'562'500, kPalField = 5'000;   // 15.625 kHz, 50 Hz
constexpr std::int64_t kVgaLine = 3'146'900, kVgaField = 6'000;   // 31.469 kHz, 60 Hz
constexpr std::int64_t kSvgaLine = 3'790'000, kSvgaField = 6'000; // 37.9 kHz
constexpr std::int64_t kFrameNs = 20'000'000;

void frames(MultisyncTimebase& t, std::int64_t line, std::int64_t field, int count) {
  for (int i = 0; i < count; ++i) {
    t.frame(line, field, kFrameNs);
  }
}

} // namespace

TEST_CASE("Multisync: the first mode shows at once; a new one blanks while the monitor locks again", "[multisync]") {
  MultisyncTimebase t(MonitorScan::c1960());
  frames(t, kPalLine, kPalField, 1);
  CHECK(t.showing());
  frames(t, kPalLine + 500, kPalField, 10); // a mode's own rate drifting a little is no new mode
  CHECK(t.showing());
  frames(t, kVgaLine, kVgaField, 1);
  CHECK(t.in_range());
  CHECK_FALSE(t.showing());
  frames(t, kVgaLine, kVgaField, 24); // 500 ms: 25 frames of 20 ms
  CHECK_FALSE(t.showing());
  frames(t, kVgaLine, kVgaField, 1);
  CHECK(t.showing());
}

TEST_CASE("Multisync: a mode outside the monitor's ranges shows nothing", "[multisync]") {
  MultisyncTimebase standard(MonitorScan::standard());
  frames(standard, kPalLine, kPalField, 1);
  CHECK(standard.showing());
  frames(standard, kVgaLine, kVgaField, 100);
  CHECK_FALSE(standard.in_range());
  CHECK_FALSE(standard.showing());
  // back to 15 kHz: a standard monitor has no relock time of its own
  frames(standard, kPalLine, kPalField, 1);
  CHECK(standard.showing());

  // the 1942's two bands take PAL and VGA, not a 37.9 kHz mode; the 1960 takes all three
  CHECK(MonitorScan::c1942().takes(kPalLine, kPalField));
  CHECK(MonitorScan::c1942().takes(kVgaLine, kVgaField));
  CHECK_FALSE(MonitorScan::c1942().takes(kSvgaLine, kSvgaField));
  CHECK_FALSE(MonitorScan::c1942().takes(2'400'000, 5'500)); // a 24 kHz mode falls between its bands
  CHECK(MonitorScan::c1960().takes(kSvgaLine, kSvgaField));
  // a PAL Amiga's own field rate, a little under the 50 Hz that the 1950's and 1960's listings start at
  CHECK(MonitorScan::c1950().takes(1'562'508, 4'992));
  CHECK(MonitorScan::c1950().takes(3'125'016, 4'992));
  CHECK(MonitorScan::c1960().takes(1'562'508, 4'992));
  // DblPAL: 27.28 kHz (130 DMA cycles at PAL's 3.546895 MHz), 47.5 Hz: the 1942's mode, not the 1960's
  CHECK(MonitorScan::c1942().takes(2'728'380, 4'753));
  CHECK_FALSE(MonitorScan::c1960().takes(2'728'380, 4'753));
  CHECK_FALSE(MonitorScan::vga().takes(kPalLine, kPalField));
}

TEST_CASE("Multisync: the timebase is in the state", "[multisync]") {
  MultisyncTimebase a(MonitorScan::akf18());
  frames(a, kPalLine, kPalField, 1);
  frames(a, kVgaLine, kVgaField, 3);
  std::vector<std::byte> bytes;
  auto save = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(save);
  MultisyncTimebase b(MonitorScan::akf18());
  auto load = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(load);
  for (int i = 0; i < 30; ++i) {
    a.frame(kVgaLine, kVgaField, kFrameNs);
    b.frame(kVgaLine, kVgaField, kFrameNs);
    CHECK(a.showing() == b.showing());
  }
}
