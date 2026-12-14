// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::cores::mc10 {

// The two machines built from the same board: Tandy's MC-10 (NTSC, QWERTY) and Matra & Hachette's Alice
// (the French MC-10: its ROM, AZERTY keyboard and 50 Hz PAL/SECAM video timing).
enum class Model : int { Mc10, Alice };

} // namespace vitrine::cores::mc10
