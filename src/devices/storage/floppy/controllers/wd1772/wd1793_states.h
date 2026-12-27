// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// A machine's save states from before its controller was a Wd1772 set to be a WD1793: they hold a Wd1793.

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

namespace vitrine::devices {

// `current` is whether the state being written or read has a Wd1772. A command under way in an earlier one is lost;
// the caller selects the drive again.
inline void sync_1793_state(Wd1772& fdc, emu::StateArchive& ar, bool current) {
  if (current) {
    fdc.sync_state(ar);
    return;
  }
  Wd1793 earlier;
  earlier.sync_state(ar);
  fdc.reset();
  fdc.write(1, earlier.read_track());
  fdc.write(2, earlier.read_sector());
}

} // namespace vitrine::devices
