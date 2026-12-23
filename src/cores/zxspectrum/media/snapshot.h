// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"

namespace vitrine::cores::zx {

using devices::zx::is_szx;
using devices::zx::read_sna;
using devices::zx::read_szx;
using devices::zx::read_z80;
using devices::zx::Snapshot;
using devices::zx::SnapshotError;
using devices::zx::write_szx;
using devices::zx::write_z80;

} // namespace vitrine::cores::zx
