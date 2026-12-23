// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::sid {

// A SID tune file (PSID or RSID, versions 1-4, as HVSC's SID_file_format documents it): the music's code and data
// for the C64, where it loads, its INIT and PLAY routines, its songs and how fast each is played (the screen's
// rate or a CIA timer's), the machine and SID it was written for, and its name, author and release.
struct SidFile {
  bool rsid = false;  // a "real" C64 tune: it needs the machine's environment and sets its own interrupts
  int version = 1;
  std::uint16_t load = 0, init = 0, play = 0;  // play 0: the tune installs its own interrupt
  int songs = 1, start_song = 1;               // 1-based
  std::uint32_t speed = 0;                     // bit n: song n + 1 (to 32) played by the CIA timer, else the screen's rate
  std::string name, author, released;
  // version 2+: the clock (0 unknown, 1 PAL, 2 NTSC, 3 either) and the SID (0 unknown, 1 6581, 2 8580, 3 either)
  int clock = 0, model = 0;
  std::uint8_t free_page = 0, free_pages = 0;  // a page range the tune leaves free for a driver (0: unknown)
  // version 3+: a second SID's address (2SID), version 4: a third's (3SID); 0: none. Their chips as `model` gives it
  // (0: the same as the first's)
  std::array<std::uint16_t, 2> extra_sid{};
  std::array<int, 2> extra_model{};
  std::vector<std::uint8_t> data;              // the code and data, to put at `load`

  [[nodiscard]] bool cia_speed(int song) const { return song <= 32 ? ((speed >> (song - 1)) & 1) != 0 : (speed & 0x80000000u) != 0; }
  [[nodiscard]] bool ntsc() const { return clock == 2; }
  [[nodiscard]] bool mos8580() const { return model == 2; }
  [[nodiscard]] int sids() const { return 1 + (extra_sid[0] != 0 ? 1 : 0) + (extra_sid[1] != 0 ? 1 : 0); }
};

[[nodiscard]] bool looks_like_sid(std::span<const std::uint8_t> image);
// The tune; nullopt (with a reason in `error`) if it isn't a SID file it can play.
[[nodiscard]] std::optional<SidFile> parse_sid(std::span<const std::uint8_t> image, std::string* error = nullptr);
// A PSID version 2 file of the tune (the load address in the header; texts cut to 31 characters).
[[nodiscard]] std::vector<std::uint8_t> write_psid(const SidFile& tune);

} // namespace vitrine::devices::sid
