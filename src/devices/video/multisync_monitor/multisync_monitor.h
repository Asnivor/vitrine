// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The scanning ranges a monitor takes: one band of line rates (a multisync), or two (a dual-scan monitor such as
// Commodore's 1942), a band of field rates, and how long it takes to lock again after the signal changes mode.
// Rates are in hundredths of a hertz.
struct MonitorScan {
  struct Band {
    std::int64_t min_centihz = 0, max_centihz = 0;
    [[nodiscard]] bool holds(std::int64_t centihz) const { return centihz >= min_centihz && centihz <= max_centihz; }
  };
  std::array<Band, 2> line{};
  int line_bands = 1;
  Band field{};
  int relock_ms = 0;

  [[nodiscard]] bool takes(std::int64_t line_centihz, std::int64_t field_centihz) const;

  // A broadcast-standard monitor or TV: 15 to 16.5 kHz, 45 to 65 Hz (an Acorn AKF11/17, a Commodore 1084S).
  static MonitorScan standard();
  // Commodore's 1942 (Samsung): two bands, 15.6-15.8 kHz and 27.3-31.5 kHz; 47-75 Hz.
  static MonitorScan c1942();
  // Commodore's 1950 (AOC CM314): 15-35 kHz, 50-80 Hz.
  static MonitorScan c1950();
  // Commodore's 1960: 15-38 kHz, 50-87 Hz (its service manual; its 15.75 kHz floor would refuse PAL).
  static MonitorScan c1960();
  // Acorn's AKF18 multiscan: 15-38 kHz, 47-90 Hz (its manual).
  static MonitorScan akf18();
  // A VGA monitor: 31-32 kHz (VGA's 31.47 kHz), 50-75 Hz.
  static MonitorScan vga();
  // The Sharp X1 turbo's dual-scan display: 15.7 kHz and 24.8 kHz bands (15-16.5, 24-25.5), 55-65 Hz.
  static MonitorScan x1_dual();
};

// A monitor's timebase, a frame at a time: whether the signal's rates are within its ranges, and the blank while
// it locks again after the signal changes mode. For machines whose picture is drawn a frame at a time (the
// Archimedes' VIDC); a machine feeding CrtMonitor a pixel at a time has its own beam. Everything is integer, and
// the state is part of the machine's (it decides what the picture shows).
class MultisyncTimebase {
public:
  explicit MultisyncTimebase(const MonitorScan& scan) : scan_(scan) {}

  // Once a frame: the signal's line and field rates (hundredths of a hertz) and the frame's length (ns).
  void frame(std::int64_t line_centihz, std::int64_t field_centihz, std::int64_t frame_ns);

  // The picture shows: the signal is in range and the monitor has locked to it.
  [[nodiscard]] bool showing() const { return in_range_ && relock_ns_ == 0; }
  [[nodiscard]] bool in_range() const { return in_range_; }
  [[nodiscard]] bool relocking() const { return relock_ns_ > 0; }
  [[nodiscard]] std::int64_t line_centihz() const { return line_centihz_; }
  [[nodiscard]] std::int64_t field_centihz() const { return field_centihz_; }

  // A different monitor (a cosmetic setting): it starts locked to whatever comes next.
  void set_scan(const MonitorScan& scan);
  void reset();
  void sync_state(emu::StateArchive& archive);

private:
  MonitorScan scan_;
  std::int64_t line_centihz_ = 0, field_centihz_ = 0; // the mode it last locked to (0: none yet)
  std::int64_t relock_ns_ = 0;
  bool in_range_ = true;
};

} // namespace vitrine::devices
