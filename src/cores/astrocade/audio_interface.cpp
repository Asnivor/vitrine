// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// How the bits reach the machine follows MAME's src/devices/bus/astrocde/cassette.cpp (BSD-3-Clause, Ryan Holtz).

#include "cores/astrocade/audio_interface.h"

namespace vitrine::cores::astrocade {
namespace {

constexpr int kDividingHz = 1600; // a cycle shorter than this one's is of the high tone
constexpr int kMarkCycles = 8;
constexpr int kSpaceCycles = 4;

} // namespace

void AudioInterface::reset() {
  level_ = false;
  bit_ = false;
  mark_ = false;
  cycles_ = 0;
  rose_at_ = 0;
}

bool AudioInterface::signal(bool level, std::int64_t clock) {
  const bool rises = level && !level_;
  level_ = level;
  if (!rises) {
    return false;
  }
  const bool mark = clock - rose_at_ < clock_hz_ / kDividingHz;
  rose_at_ = clock;
  if (mark != mark_) { // another bit has begun, whatever is left of the last one
    mark_ = mark;
    cycles_ = 0;
  }
  ++cycles_;
  if (cycles_ < (mark_ ? kMarkCycles : kSpaceCycles)) {
    return false;
  }
  cycles_ = 0;
  bit_ = mark_;
  return true;
}

void AudioInterface::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_audio_interface", 1, [&] {
    archive.sync("level", level_);
    archive.sync("bit", bit_);
    archive.sync("mark", mark_);
    archive.sync("cycles", cycles_);
    archive.sync("rose_at", rose_at_);
  });
}

} // namespace vitrine::cores::astrocade
