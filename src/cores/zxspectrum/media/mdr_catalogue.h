// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/hardware/interface1.h"
#include "emu/services.h"

#include <string>

namespace vitrine::cores::zx {

// What a Microdrive cartridge holds, as CAT 1 would list it (the disk panel and vitrine-cli disk-info): its name,
// its files (each with the Interface 1's header: BASIC and its line, CODE and its address and length, the arrays,
// and PRINT files), and its free space. Read from the blocks whose header checksum is right; a block with an empty
// record is free, unless FORMAT marked it bad (EOF set, no bytes); a record whose descriptor or data checksum is
// wrong is passed over, as CAT passes over it.
[[nodiscard]] emu::DiskInfo::Report mdr_report(const MicrodriveCartridge& cartridge, std::string name);

// The Interface 1's checksum: the bytes added with the carry brought round, &FF counted as 0.
[[nodiscard]] std::uint8_t mdr_checksum(const MicrodriveCartridge& cartridge, int from, int count);

} // namespace vitrine::cores::zx
