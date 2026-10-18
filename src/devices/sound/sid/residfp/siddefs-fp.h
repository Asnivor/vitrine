// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Derived from: libresidfp src/siddefs-fp.h.in @ c179138 (github.com/libsidplayfp/libresidfp), with its configure
//   results filled in for Vitrine (C++20, inlining on, no branch hints)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

/*
 * This file is part of libsidplayfp, a SID player engine.
 *
 * Copyright 2011-2026 Leandro Nini <drfiemost@users.sourceforge.net>
 * Copyright 2007-2010 Antti Lankila
 * Copyright 1999 Dag Lem <resid@nimrod.no>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#ifndef SIDDEFS_FP_H
#define SIDDEFS_FP_H

#define HAVE_CXX11
#define HAVE_CXX14
#define HAVE_CXX17
#define HAVE_CXX20

#define LIKELY [[likely]]
#define UNLIKELY [[unlikely]]
#define MAYBE_UNUSED [[maybe_unused]]
#define MAKE_UNIQUE(type, ...) std::make_unique<type>(__VA_ARGS__)

#define likely(x) (x)
#define unlikely(x) (x)

#define RESIDFP_INLINING 1
#define RESIDFP_INLINE inline

#endif // SIDDEFS_FP_H
