// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A disk written in another format. Nothing is lost quietly: what was written is read back and compared with the disk it
// came from, and every difference is reported.

namespace vitrine::media {

// A format a disk can be written in.
struct Target {
  std::string_view id;        // "hfe", as Format's where there is one
  std::string_view extension; // "hfe"
  std::string_view name;      // "HFE"
  std::string_view note;      // what it is for or leaves out
};

[[nodiscard]] std::span<const Target> targets();
// By its id or its extension; null if disks aren't written in it.
[[nodiscard]] const Target* find_target(std::string_view name);

// Those that suit the disk: a Commodore 1541's recording fits none of the others, and theirs none of its.
[[nodiscard]] std::vector<const Target*> targets_for(const Medium& medium);

struct Conversion {
  std::vector<std::uint8_t> image; // empty if the format can't hold this disk at all
  std::vector<std::string> losses; // what it leaves out, for the user; empty: everything is there
};

// Throws std::runtime_error, with a message for
// the user, if the disk isn't of a kind this format is for.
[[nodiscard]] Conversion convert(const Medium& medium, const Target& target);

} // namespace vitrine::media
