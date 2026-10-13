// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/media/snapshot.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::zx {

// The snapshot route of the tape-to-+3-disk tool (docs/tape-disk-panels-and-tape-to-disk.md): a
// running game, captured as a snapshot, put on a +3 disk that restores it. For tapes whose loaders
// are their own (Speedlock, Alkatraz, headerless and turbo blocks).
//
// The disk: DISK (BASIC) shows the captured screen and loads S1, the first stage, at 24576. S1 pages
// in +3DOS and reads each 16K bank of the game from its own file straight into that bank - all but
// banks 5 and 7, which hold S1 itself and +3DOS's workspace: those go into the spare banks 6 and 3.
// S1 then switches to the +3's all-RAM paging (banks 4, 5, 6, 7) and jumps to S2, which it read
// into bank 4 and which now sits at address 0. S2 copies banks 5 and 7 into place, refills the spare
// banks, restores the sound chip, the border and the registers, and jumps to a 23-byte stub written
// into the game's own bank 5 (just below its stack where it can, where those bytes are disposable),
// which sets the game's paging, loads SP and AF and returns into the game.
//
// So the game must leave banks 3, 4 and 6 unused (each one value throughout): every 48K game does;
// many 128K games do. A 48K game runs in the +3's 48K mode (ROM 3, paging locked).

struct SnapshotDiskPlan {
  bool possible = false;
  std::vector<std::string> notes;  // what was found, and why it can't be done if it can't
  bool is_128 = false;
  int stub_address = 0;            // where the stub went
  std::vector<std::string> files;  // the disk's files, in the order they load
  std::string listing;             // DISK's one line
};

[[nodiscard]] SnapshotDiskPlan plan_snapshot_disk(const Snapshot& snapshot);
// The disk, as an extended .dsk. Throws std::runtime_error if the plan says it isn't possible.
[[nodiscard]] std::vector<std::uint8_t> make_snapshot_disk(const Snapshot& snapshot);
// Any of .z80, .sna or .szx (by content, then by `name`'s extension).
[[nodiscard]] Snapshot read_any_snapshot(const std::vector<std::uint8_t>& data, const std::string& name);

} // namespace vitrine::cores::zx
