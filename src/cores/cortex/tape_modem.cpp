// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cortex/tape_modem.h"

namespace vitrine::cores::cortex {

// Two JK flip-flops on one clock. The first halves it. The second follows the first for a one; for a zero it changes
// only when the first is high, which halves the tone again.
void TapeModem::oscillate(bool mark) {
  const bool tone = tone_;
  tone_ = !tone;
  if (mark) {
    record_ = tone;
  } else if (tone) {
    record_ = !record_;
  }
}

bool TapeModem::playback(bool level, std::int64_t now) {
  if (timing_ && now >= sample_at_) {
    timing_ = false;
    line_ = !level;
  }
  if (level && !level_ && !timing_) {
    timing_ = true;
    sample_at_ = now + monostable_;
  }
  level_ = level;
  return line_;
}

void TapeModem::sync_state(emu::StateArchive& archive) {
  archive.section("tape_modem", 1, [&] {
    archive.sync("tone", tone_);
    archive.sync("record", record_);
    archive.sync("level", level_);
    archive.sync("timing", timing_);
    archive.sync("sample_at", sample_at_);
    archive.sync("line", line_);
  });
}

} // namespace vitrine::cores::cortex
