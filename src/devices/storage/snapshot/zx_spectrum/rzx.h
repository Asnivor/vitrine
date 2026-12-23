// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::zx {

// An input recording (.rzx, revision 0.13: https://worldofspectrum.net/RZXformat.html). A snapshot,
// then for each frame (interrupt to interrupt) the number of opcode fetches before its interrupt
// and every value the CPU read from a port. Played back, the port reads return the recorded values
// and the interrupt comes after the recorded fetches, whatever the emulator's own timing. A file may
// hold several segments, each a snapshot and the frames that follow it.
struct RzxFrame {
  std::uint16_t fetches = 0;    // opcode fetches (R's steps, the interrupt's excluded) before the interrupt
  std::uint32_t in_offset = 0;  // its port values in Rzx::inputs; a repeated frame shares the last one's
  std::uint16_t in_count = 0;
};

struct RzxSegment {
  std::string snapshot_ext;            // "z80", "sna" or "szx"; empty: carries on from the last segment
  std::vector<std::uint8_t> snapshot;  // the snapshot file
  std::uint32_t tstates = 0;           // the T-state counter at the start, as the file gives it
  std::vector<RzxFrame> frames;
};

struct Rzx {
  std::string creator;  // the emulator that made it
  std::uint16_t creator_major = 0, creator_minor = 0;
  std::vector<RzxSegment> segments;
  std::vector<std::uint8_t> inputs;  // every frame's port values, end to end

  [[nodiscard]] std::size_t frame_count() const;
};

class RzxError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] bool is_rzx(std::span<const std::uint8_t> data);
// Throws RzxError. Security (signature) blocks are skipped unchecked; a protected (encrypted) input
// block, or a snapshot kept in another file, can't be played.
[[nodiscard]] Rzx read_rzx(std::span<const std::uint8_t> data);
// The segment's snapshot decoded (throws SnapshotError).
[[nodiscard]] Snapshot read_rzx_snapshot(const RzxSegment& segment);
// A file of the recording: a creator block, then each segment's snapshot and input block, all
// compressed. A frame whose port values are the last frame's is written as a repeat.
[[nodiscard]] std::vector<std::uint8_t> write_rzx(const Rzx& rzx);

} // namespace vitrine::devices::zx
