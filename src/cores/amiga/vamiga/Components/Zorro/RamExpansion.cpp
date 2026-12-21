// SPDX-License-Identifier: MPL-2.0
// Derived from: vAmiga Core/Components/Zorro/RamExpansion.cpp @ 6691bdd (github.com/dirkwhoffmann/vAmiga)
// -----------------------------------------------------------------------------
// This file is part of vAmiga
//
// Copyright (C) Dirk W. Hoffmann. www.dirkwhoffmann.de
// Licensed under the Mozilla Public License v2
//
// See https://mozilla.org/MPL/2.0 for license information
// -----------------------------------------------------------------------------

#include "vaconfig.h"
#include "RamExpansion.h"
#include "Memory.h"

namespace vamiga {

void
RamExpansion::_dump(Category category, std::ostream &os) const
{
    ZorroBoard::_dump(category, os);
}

void
RamExpansion::_didReset(bool hard)
{
    // Enter autoconfig state, if FastRam should be emulated (Vitrine: on a soft reset too (the RESET instruction and the keyboard's reset pull the reset line, and every autoconfig board unconfigures: a reboot, as LoadModule's, finds it again))
    state = mem.fastRamSize() ? BoardState::AUTOCONF : BoardState::SHUTUP;
}

bool
RamExpansion::pluggedIn() const
{
    return mem.fastRamSize() != 0;
}

isize
RamExpansion::pages() const
{
    return mem.fastRamSize() / KB(64);
}

void
RamExpansion::updateMemSrcTables()
{
    isize numPages = mem.getConfig().fastSize / 0x10000;
    isize firstPage = baseAddr / 0x10000;

    // Only proceed if the board has been configured
    if (firstPage == 0) return;

    for (isize i = firstPage; i < firstPage + numPages; i++) {

        mem.cpuMemSrc[i] = MemSrc::FAST;
    }
}

}
