// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/music/vgm/vgm.h"

namespace vitrine::cores::vgm {

using devices::vgm::Build;
using devices::vgm::Chip;
using devices::vgm::File;
using devices::vgm::Player;
using devices::vgm::Tag;
using devices::vgm::Write;
using devices::vgm::build;
using devices::vgm::kSampleRate;
using devices::vgm::looks_like_vgm;
using devices::vgm::parse;
using devices::vgm::put_wait;
using devices::vgm::put_write;

} // namespace vitrine::cores::vgm
