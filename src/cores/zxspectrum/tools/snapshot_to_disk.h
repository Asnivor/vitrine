// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/media/snapshot.h"
#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::zx {
// Where a snapshot's stack really is: SP &0000 means the top of memory (a push writes &FFFF and
// &FFFE first), as many games set it, so it is 0x10000 here, not 0.
[[nodiscard]] constexpr int stack_top(std::uint16_t sp) { return sp == 0 ? 0x10000 : sp; }
} // namespace vitrine::cores::zx

namespace vitrine::cores::zx {

// The snapshot route of the tape-to-+3-disk tool (docs/tape-disk-panels-and-tape-to-disk.md): a
// running game, captured as a snapshot, put on a +3 disk that restores it. For tapes whose loaders
// are their own (Speedlock, Alkatraz, headerless and turbo blocks).
//
// The disk: each 16K bank the game uses as a headerless file (so it starts on a sector), then DISK
// (BASIC), SCREEN and S1. DISK shows the captured screen and runs S1, which fills the banks that are
// one value throughout, copies L into two sectors of bank 2 and jumps to it. L drives the uPD765
// itself (polled from uncontended bank 2, quick enough for the drive) and reads every bank into
// place, paging each in at &C000, all but its own two sectors. It restores the AY, the border and
// the registers that need no memory, puts T into a run of one value in an uncontended bank (2 at
// &8000, or 0, 1 or 3 at &C000), and jumps to it. T reads L's two sectors back, sets &1FFD, and
// jumps to fifteen bytes just below the game's SP (free memory by the Z80's own rules), which wipe
// T back to its one value, set &7FFD, pop BC, DE, HL and AF, and return into the game.
//
// So any 48K or 128K game can be restored, as long as banks 0 to 3 have a run of one value long
// enough for T (about 100 bytes). A 48K game runs in the +3's 48K mode (ROM 3, paging locked).

struct SnapshotDiskPlan {
  bool possible = false;
  std::vector<std::string> notes;  // what was found, and why it can't be done if it can't
  bool is_128 = false;
  int stub_address = 0;            // where T went
  std::vector<std::string> files;  // the disk's files, in the order they load
  std::string listing;             // DISK's one line
};

[[nodiscard]] SnapshotDiskPlan plan_snapshot_disk(const Snapshot& snapshot);
// The disk, as an extended .dsk. Throws std::runtime_error if the plan says it isn't possible.
[[nodiscard]] std::vector<std::uint8_t> make_snapshot_disk(const Snapshot& snapshot);

// More on the same disk, for multi-load conversions (tools/multiload): files right after the bank
// files (so where they go is known before the disk is made: see snapshot_disk_first_free), and a
// bigger disk with raw areas for a 3.5" drive.
struct SnapshotDiskExtras {
  // The disk's SCREEN, shown while it loads: the tape's loading screen (6912 bytes), where it is
  // known; empty: the screen in the snapshot.
  std::vector<std::uint8_t> loading_screen;
  std::vector<devices::plus3dos::File> files;
  devices::plus3dos::Geometry geometry;
  std::vector<devices::plus3dos::RawArea> raw;
};
[[nodiscard]] std::vector<std::uint8_t> make_snapshot_disk(const Snapshot& snapshot, const SnapshotDiskExtras& extras);
// The first logical sector (+3DOS data area) after the snapshot's bank files: where the first of
// SnapshotDiskExtras::files goes.
[[nodiscard]] int snapshot_disk_first_free(const Snapshot& snapshot);
// The 512-byte sectors the rest of the snapshot's disk takes (DISK, SCREEN and S1, at most).
inline constexpr int kSnapshotDiskOverhead = 24;
// Any of .z80, .sna or .szx (by content, then by `name`'s extension).
[[nodiscard]] Snapshot read_any_snapshot(const std::vector<std::uint8_t>& data, const std::string& name);

} // namespace vitrine::cores::zx
