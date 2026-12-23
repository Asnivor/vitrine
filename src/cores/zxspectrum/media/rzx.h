// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/media/snapshot.h"
#include "devices/storage/snapshot/zx_spectrum/rzx.h"

namespace vitrine::cores::zx {

using devices::zx::is_rzx;
using devices::zx::read_rzx;
using devices::zx::read_rzx_snapshot;
using devices::zx::Rzx;
using devices::zx::RzxError;
using devices::zx::RzxFrame;
using devices::zx::RzxSegment;
using devices::zx::write_rzx;

} // namespace vitrine::cores::zx
