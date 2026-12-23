// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::devices::ay {

// One frame (50 Hz) of a tracker module: the AY's registers, or the SAA 1099's for an SAA module.
struct TrackerFrame {
  std::array<std::uint8_t, 14> registers{};  // R0-R13
  bool write_envelope_shape = false;          // R13 is written (which restarts the envelope)
  std::array<std::uint8_t, 32> saa_registers{};
  std::uint32_t saa_written = 0;  // bit n: SAA register n is written this frame
  // a TurboSound module's second AY: its registers, as the first's
  bool second = false;
  std::array<std::uint8_t, 14> registers2{};
  bool write_envelope_shape2 = false;
};

// A module's replay: a frame at a time. Its state is its own, saved with sync_state for the machine's
// savestates; the module it plays is fixed when it is made. Called once a frame, never per cycle.
class TrackerPlayer {
public:
  virtual ~TrackerPlayer() = default;
  virtual TrackerFrame next_frame() = 0;
  // How many times the song has come back to its loop point.
  [[nodiscard]] virtual int loops() const = 0;
  virtual void sync_state(emu::StateArchive& ar) = 0;
};

// A tracker module, read: what it says of itself, and a player for it.
class TrackerModule {
public:
  virtual ~TrackerModule() = default;
  [[nodiscard]] virtual std::unique_ptr<TrackerPlayer> player() const = 0;

  std::string title, author;
  std::string program;  // the tracker: "ProTracker 3.5", "Sound Tracker"...
  bool saa = false;     // it plays the SAA 1099 (E-Tracker), not the AY
  bool turbosound = false;  // two modules for two AYs (TurboSound)
};

// The tracker module formats played: ProTracker 3 (.pt3, and Vortex Tracker II), ProTracker 2
// (.pt2) and compiled Sound Tracker (.stc) for the AY; E-Tracker for the SAA 1099. PT3 and E-Tracker
// are known by their headers; PT2 and STC have none, so the extension says which, and the module must
// then read consistently. E-Tracker modules go by several names (.etc, .m, .sng, .cop): any of them
// is read by its signature. A TurboSound file is two modules for two AYs, each in full, then a 16-byte footer:
// the first's type ("PT3!") and size, the second's, and "02TS" (ZXTune's turbosound.cpp, read for the layout).
[[nodiscard]] bool is_tracker_extension(std::string_view lower_extension);
// nullopt-like nullptr with `error` if the bytes aren't a module of that kind.
[[nodiscard]] std::shared_ptr<const TrackerModule> parse_tracker_module(std::span<const std::uint8_t> bytes,
                                                                        std::string_view lower_extension,
                                                                        std::string* error = nullptr);
// How many frames the module plays before it first comes back to its loop point, up to `limit` (0
// if it doesn't by then).
[[nodiscard]] std::uint32_t tracker_length(const TrackerModule& module, std::uint32_t limit = 50 * 60 * 30);

} // namespace vitrine::devices::ay
