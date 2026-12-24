// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"

#include <cstdint>

namespace vitrine::cores::poly1 {

// What the controller of a Proteus (8-inch drives) or of a development Poly (5.25-inch ones) needs to know.
[[nodiscard]] FluxStationSetup disk_setup(std::int64_t clock_hz, bool eight_inch);
// The controller, an FD1771 with the inverters that undo its inverted data lines, and its drives turning.
void start_disks(FluxStation& disks, bool eight_inch);

} // namespace vitrine::cores::poly1
