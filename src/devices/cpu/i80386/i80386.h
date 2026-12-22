// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"

namespace vitrine::devices {

// Intel's 80386SX and DX, and the 80486's instructions and system registers over the same engine.
template <class Link>
using I80386Sx = X86Core<Link, X86Model::k80386Sx>;
template <class Link>
using I80386Dx = X86Core<Link, X86Model::k80386Dx>;
template <class Link>
using I80486 = X86Core<Link, X86Model::k80486>;

} // namespace vitrine::devices
