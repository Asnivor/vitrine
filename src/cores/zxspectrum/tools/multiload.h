// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/media/snapshot.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::zx {

// Multi-load games that load through the ROM, on +3 disks (docs/tape-disk-panels-and-tape-to-disk.md,
// step 4d). The game is captured after its first load (the snapshot route restores it); every
// `CALL &0556` (the ROM's LD-BYTES) in its memory is pointed at a routine that does what LD-BYTES
// does, from a "virtual tape" on the disk: the tape's blocks in order, each sector-aligned and
// prefixed with its length, read one block per call as the tape would give them (wrapping round
// at the end, as a rewind). The game's own search ("read headers until one is named...") runs
// unchanged.
//
// The routine drives the uPD765 itself, since the game may use bank 7, where +3DOS keeps its
// workspace; its byte loop runs from uncontended memory (bank 2, copied there for the call when the
// routine itself is in bank 5). On 3" disks the tape runs on across sides (side 1 also holds the
// game): the routine checks a label sector on each side and, while the wrong side is in, flashes
// the border in the side's colour (1 blue, 2 red, 3 magenta, 4 green...). On the 3.5" drive
// (the +3's "plus3_drive" option) one double-sided 80-track disk holds it all.

struct MultiloadOptions {
  bool three_and_a_half = false;  // one disk for a 3.5" drive A, else 3" sides
  int tape_block = 0;             // the tape's position when the game was captured (its block list)
  // The tape's other sides (side B...), after the one given: the virtual tape runs on through them,
  // as the player turning the tape over would. `tape_side` is the side that was in when the game
  // was captured (0: the one given), which `tape_block` counts in.
  std::vector<std::vector<std::uint8_t>> more_sides;
  int tape_side = 0;
  std::vector<std::uint8_t> loading_screen;  // as SnapshotDiskExtras::loading_screen
};

struct MultiloadPlan {
  bool possible = false;
  std::vector<std::string> notes;  // what was found, and why it can't be done if it can't
  int call_sites = 0;              // CALL &0556s found (and patched)
  int other_rom_calls = 0;         // calls into the ROM's tape routines elsewhere (a reason to refuse)
  int blocks = 0;                  // ROM blocks on the tape
  int disks = 0;                   // disk images (3" sides, or 1)
  int routine_address = 0;
};

[[nodiscard]] MultiloadPlan plan_multiload(const Snapshot& snapshot, std::span<const std::uint8_t> tape,
                                           const MultiloadOptions& options);
// The disks, side 1 (bootable) first. Throws std::runtime_error if the plan says it can't be done.
[[nodiscard]] std::vector<std::vector<std::uint8_t>> make_multiload_disks(const Snapshot& snapshot,
                                                                          std::span<const std::uint8_t> tape,
                                                                          const MultiloadOptions& options);

} // namespace vitrine::cores::zx
