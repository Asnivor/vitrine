// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/common/scope_exit.hh, changed for Vitrine (README.md)

#pragma once

namespace nba {

template<typename Functor>
struct ScopeExit {
  ScopeExit(Functor&& fn) : fn{fn} {}

  ScopeExit(ScopeExit&& other) = delete;
  ScopeExit(ScopeExit const& other) = delete;

 ~ScopeExit() { fn.operator()(); }

  Functor fn;
};

} // namespace nba
