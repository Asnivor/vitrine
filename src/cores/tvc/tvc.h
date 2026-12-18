// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::emu {
class CoreFactory;
}

namespace vitrine::cores {

// The Videoton TV-Computer core (TVC 64, TVC 64+ and its Russian clone).
[[nodiscard]] const emu::CoreFactory& tvc_factory();

} // namespace vitrine::cores
