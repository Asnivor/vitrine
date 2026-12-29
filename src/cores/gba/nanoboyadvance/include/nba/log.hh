// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// (Vitrine) In place of the atom library's logger.

#pragma once

#include <stdexcept>

#define ATOM_TRACE(...) ((void)0)
#define ATOM_DEBUG(...) ((void)0)
#define ATOM_INFO(...) ((void)0)
#define ATOM_WARN(...) ((void)0)
#define ATOM_ERROR(...) ((void)0)
#define ATOM_PANIC(message, ...) throw std::logic_error("Game Boy Advance: " message);
