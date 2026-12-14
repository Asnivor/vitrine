// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// EACA's Colour Genie EG2000 (the European and New Zealand models), with cassette, the AY-3-8910 and
// the optional EG2013 disk controller.
[[nodiscard]] const emu::CoreFactory& cgenie_factory();

} // namespace vitrine::cores
