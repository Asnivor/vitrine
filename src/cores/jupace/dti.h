// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/dti/dti.h"

namespace vitrine::cores::jupace {

using devices::blank_dti;
using devices::dti_block_data;
using devices::dti_catalogue;
using devices::DtiCatalogue;
using devices::DtiFile;
using devices::DtiImage;
using devices::DtiTrack;
using devices::is_dti;
using devices::read_dti;
using devices::write_dti;

} // namespace vitrine::cores::jupace
