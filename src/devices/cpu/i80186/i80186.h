// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"

namespace vitrine::devices {

// Intel's 80186 and 80188: the CPU alone, without the timers, DMA and interrupt controller on the same chip.
template <class Link>
using I80186 = X86Core<Link, X86Model::k80186>;
template <class Link>
using I80188 = X86Core<Link, X86Model::k80188>;

} // namespace vitrine::devices
