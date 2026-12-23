// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::int64_t kHz = 100; // hundredths of a hertz

// A new mode: either rate moved by more than 1% (a mode's own rates drift by far less).
bool moved(std::int64_t now, std::int64_t before) {
  return before == 0 || (now - before) * 100 > before || (before - now) * 100 > before;
}

MonitorScan one_band(std::int64_t line_min_hz, std::int64_t line_max_hz, std::int64_t field_min_hz,
                     std::int64_t field_max_hz, int relock_ms) {
  MonitorScan scan;
  scan.line[0] = {line_min_hz * kHz, line_max_hz * kHz};
  scan.field = {field_min_hz * kHz, field_max_hz * kHz};
  scan.relock_ms = relock_ms;
  return scan;
}

} // namespace

bool MonitorScan::takes(std::int64_t line_centihz, std::int64_t field_centihz) const {
  bool line_ok = false;
  for (int band = 0; band < line_bands; ++band) {
    line_ok = line_ok || line[static_cast<std::size_t>(band)].holds(line_centihz);
  }
  return line_ok && field.holds(field_centihz);
}

// The relock times are estimates: a multisync retunes its line oscillator and the picture comes back in about half
// a second; a dual-scan monitor switches its deflection over with a relay, taking a little longer.
MonitorScan MonitorScan::standard() { return one_band(15'000, 16'500, 45, 65, 0); }

MonitorScan MonitorScan::c1942() {
  MonitorScan scan = one_band(15'600, 15'800, 47, 75, 800);
  // its upper band, given as 27.3-31.5 kHz, takes DblPAL's 27.28 kHz (on a PAL machine's clock), the mode the 1942 was
  // sold for: its edge is taken as 27 kHz
  scan.line[1] = {27'000 * kHz, 31'500 * kHz};
  scan.line_bands = 2;
  return scan;
}

// Both give 50 Hz as their lowest field rate, which is a PAL Amiga's nominal one: it runs at 49.92 Hz (3.546895 MHz /
// 227 / 313), so the edge is taken as 49 Hz.
MonitorScan MonitorScan::c1950() { return one_band(15'000, 35'000, 49, 80, 500); }
// The 1960's service manual gives 15.75 kHz as its lowest line rate, but it was sold for PAL A4000s and shows their
// 15.625 kHz modes; other listings give 15 kHz.
MonitorScan MonitorScan::c1960() { return one_band(15'000, 38'000, 49, 87, 500); }
MonitorScan MonitorScan::akf18() { return one_band(15'000, 38'000, 47, 90, 500); }
MonitorScan MonitorScan::x1_dual() {
  MonitorScan scan = one_band(15'000, 16'500, 55, 65, 800);
  scan.line[1] = {24'000 * kHz, 25'500 * kHz};
  scan.line_bands = 2;
  return scan;
}

MonitorScan MonitorScan::vga() { return one_band(31'000, 32'000, 50, 75, 500); }

void MultisyncTimebase::frame(std::int64_t line_centihz, std::int64_t field_centihz, std::int64_t frame_ns) {
  if (moved(line_centihz, line_centihz_) || moved(field_centihz, field_centihz_)) {
    // the first signal after power-on is taken as the monitor warms up; a later change is a mode change
    const bool first = line_centihz_ == 0;
    line_centihz_ = line_centihz;
    field_centihz_ = field_centihz;
    in_range_ = scan_.takes(line_centihz, field_centihz);
    relock_ns_ = first ? 0 : static_cast<std::int64_t>(scan_.relock_ms) * 1'000'000;
    return;
  }
  relock_ns_ = std::max<std::int64_t>(0, relock_ns_ - frame_ns);
}

void MultisyncTimebase::set_scan(const MonitorScan& scan) {
  scan_ = scan;
  in_range_ = line_centihz_ == 0 || scan_.takes(line_centihz_, field_centihz_);
  relock_ns_ = 0;
}

void MultisyncTimebase::reset() {
  line_centihz_ = field_centihz_ = 0;
  relock_ns_ = 0;
  in_range_ = true;
}

void MultisyncTimebase::sync_state(emu::StateArchive& archive) {
  archive.section("multisync_timebase", 1, [&] {
    archive.sync("line_centihz", line_centihz_);
    archive.sync("field_centihz", field_centihz_);
    archive.sync("relock_ns", relock_ns_);
    archive.sync("in_range", in_range_);
  });
}

} // namespace vitrine::devices
