// SPDX-License-Identifier: MPL-2.0
// Derived from: vAmiga Core/Components/Motherboard/FatGary/FatGary.cpp @ 6691bdd (github.com/dirkwhoffmann/vAmiga)
// -----------------------------------------------------------------------------
// This file is part of vAmiga
//
// Copyright (C) Dirk W. Hoffmann. www.dirkwhoffmann.de
// Licensed under the Mozilla Public License v2
//
// See https://mozilla.org/MPL/2.0 for license information
// -----------------------------------------------------------------------------

#include "vaconfig.h"
#include "FatGary.h"
#include "Amiga.h"
#include "utl/io.h"

namespace vamiga {

void
FatGary::_dump(Category category, std::ostream &os) const
{
    using namespace utl;

    if (category == Category::State || category == Category::Registers) {

        os << tab("TIMEOUT");
        os << bol(timeout) << std::endl;
        os << tab("TOENB");
        os << bol(toenb) << std::endl;
        os << tab("COLDBOOT");
        os << bol(coldboot) << std::endl;
    }
}

void
FatGary::_didReset(bool hard)
{
    // The cold boot flag is set on power-up
    if (hard) coldboot = true;
}

bool
FatGary::isPresent() const
{
    return motherboard.hasFatGary();
}

u8
FatGary::spypeek8(u32 addr) const
{
    bool flag = false;

    // Vitrine: the A3000's registers at 0xDE1000 are its ID (eight reads of 0xDE1002, all zeros) and no others
    if (cpu.vitrineHz && (addr & 0x1000)) return 0x7F;

    switch (addr & 3) {

        case 0: flag = timeout; break;
        case 1: flag = toenb; break;
        case 2: flag = coldboot; break;

        default:
            break;
    }

    return (flag ? 0x80 : 0x00) | 0x7F;
}

void
FatGary::poke8(u32 addr, u8 value)
{
    logmsg(LOG_GRY, "poke8(%x, %02x)\n", addr, value);

    // Vitrine: see spypeek8(); and COLDSTART, once cleared, stays so until the next power-on
    if (cpu.vitrineHz && ((addr & 0x1000) || ((addr & 3) == 2 && !coldboot))) return;

    switch (addr & 3) {

        case 0: timeout = value & 0x80; break;
        case 1: toenb = value & 0x80; break;
        case 2: coldboot = value & 0x80; break;

        default:
            break;
    }
}

}
