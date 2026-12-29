// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

#include <span>

namespace vitrine::cores::amis2000 {

[[nodiscard]] std::span<const handhelds::Game* const> games();

} // namespace vitrine::cores::amis2000
