// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/model.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pc98 {

struct RomSet {
  std::vector<std::uint8_t> bios;       // 96 KB, at E8000
  std::vector<std::uint8_t> itf;        // 32 KB, over F8000 until it hands over; empty if the machine has none
  std::vector<std::uint8_t> characters; // 8 KB: 8x16 and 8x8
  std::vector<std::uint8_t> kanji;      // 288 KB, in the order of the VM's sockets
  std::vector<std::uint8_t> sound;      // 16 KB, at CC000; or empty
  std::vector<std::uint8_t> rhythm;     // 8 KB, the YM2608's own drums; or empty
  std::vector<std::uint8_t> disk;       // the hard disks' BIOS, at `disk_at`; or empty
  std::uint32_t disk_at = 0;
  // What port 43F shows over F8000 instead, 32 KB each: the later machines' start-up tests and switch setting.
  std::array<std::vector<std::uint8_t>, 8> overlays;
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(const Machine& machine, SoundKind sound, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::pc98
