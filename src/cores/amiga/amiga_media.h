// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Media conversions for the Amiga core: images vAmiga doesn't read itself, turned into ones it does.

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "emu/services.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::amiga {

// vAmiga reads raw MFM tracks from the extended ADF ("UAE-1ADF"): a 12-byte header, a 12-byte entry per track (type 1
// is raw MFM; then the bytes stored and the bits used, big-endian) and the tracks' bits, first bit in the top of each
// byte. An IPF is decoded by Vitrine's own reader (formats/ipf) and its tracks' cells, one per MFM bit, written out
// that way. Weak cells are read as stored: the extended ADF has no place for them.
[[nodiscard]] std::vector<std::uint8_t> eadf_from_flux(const devices::FluxDisk& disk);

using devices::optical::cd_bundle_from_files;
using devices::optical::cd_from_image;

} // namespace vitrine::cores::amiga
