// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/music/sid/sid_file.h"

namespace vitrine::cores::sid {

using devices::sid::SidFile;
using devices::sid::looks_like_sid;
using devices::sid::parse_sid;
using devices::sid::write_psid;

} // namespace vitrine::cores::sid
