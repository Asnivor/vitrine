// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/check/faults.h"
#include "media/medium/medium.h"

#include <cstdint>
#include <string>
#include <vector>

// Whether the files on an image are kept as they should be, and what can be done about it when they aren't.
namespace vitrine::media {

struct VolumeCheck {
  std::string name;     // the volume's: "Side 1", or its label
  std::string system;   // "FAT12"; empty: none that Vitrine knows
  bool looked = false;  // its structure was looked at too; else its files were only read
  std::uint64_t files = 0, folders = 0;
  std::vector<Fault> faults;
};

struct CheckReport {
  std::vector<VolumeCheck> volumes;

  // Nothing wrong but trifles.
  [[nodiscard]] bool sound() const;
  // Whether a repair would do anything.
  [[nodiscard]] bool can_repair() const;
};

// Reads every file and follows every list and map. It changes nothing, and never throws for what is on the disk.
[[nodiscard]] CheckReport check_medium(const Medium& medium);

struct Repaired {
  std::vector<std::uint8_t> image; // a new one, in the format of the old
  CheckReport left;                // what is still wrong with it
};
// A repaired copy. Files that had nothing wrong are the same in it, byte for byte: that is made sure of. Throws
// std::runtime_error, with a reason for the user, if the image can't be changed.
[[nodiscard]] Repaired repair_medium(const Medium& medium);

// The report in lines for a file or a terminal.
[[nodiscard]] std::vector<std::string> report_lines(const CheckReport& report);

} // namespace vitrine::media
