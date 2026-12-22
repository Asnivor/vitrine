// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/core/x86_core.h"

namespace vitrine::devices {

// Intel's 80286.
template <class Link>
using I80286 = X86Core<Link, X86Model::k80286>;

} // namespace vitrine::devices
